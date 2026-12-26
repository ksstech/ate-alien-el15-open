// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_main.c — Complete AT32F403AVGT7 bare-metal firmware (zero heap, 124 KiB ZW Flash)
#include "at32_regs.h"
#include "el15_adc_drv.h"
#include "el15_atk_proto.h"
#include "el15_bsp_clk.h"
#include "el15_bsp_io.h"
#include "el15_cal.h"
#include "el15_config.h"
#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_flash_nzw.h"
#include "el15_gfx_strip.h"
#include "el15_hist.h"
#include "el15_lcd_xmc.h"
#include "el15_ota.h"
#include "el15_profile.h"
#include "el15_rx_ring.h"
#include "el15_scpi.h"
#include "el15_storage.h"
#include "el15_ui.h"
#include "el15_usbd_cdc.h"

#include <string.h>

static volatile uint32_t g_u32Ms = 0U;
static el15_ctrl_t       g_sCtrl;
static el15_prof_store_t g_sProf;
static el15_disp_pwr_t   g_sDisp;
// Shared 124 KiB SRAM pool: live+frozen plot history during operation, contiguous OTA RAM image on commit
static union {
    struct {
        el15_hist_t sLive;   // 60 KiB live 2-tier 5/15/30/60/300 s ring
        el15_hist_t sFreeze; // 60 KiB frozen snapshot for GRAPHS Pause/Inspect
    } sHist;
    uint32_t au32OtaWords[el15OTA_MAX_BYTES / 4UL]; // 124 KiB 4-byte aligned OTA commit buffer
} g_uHistOta;
#define g_sHist       (g_uHistOta.sHist.sLive)
#define g_sHistFreeze (g_uHistOta.sHist.sFreeze)
static el15_plot_ctrl_t  g_sPlot;
static el15_adc_drv_t    g_sAdc;
static el15_cal_t        g_sCal;
static el15_storage_t    g_sStorage;
static el15_ota_t        g_sOta;
static el15_atk_proto_t  g_sAtk;
static el15_ui_state_t   g_sUi = { el15SCR_MAIN, 0U, &g_sPlot, 0U, {0}, NULL };
static uint32_t          g_u32ToastUntil_ms = 0U;
static el15_hw_diag_t    g_sHwDiag = { 0U, 0U, 0U, -1, 0U, 0, 0, 0U };
static uint16_t          g_au16Strip[el15LCD_W * el15STRIP_H]; // 10 KiB Option A strip buffer

static uint8_t           g_au8UsbRx[1024];
static uint8_t           g_au8BtRx[1024];
static el15_rx_ring_t    g_sUsbRing;
static el15_rx_ring_t    g_sBtRing;
static scpi_asm_t        g_sUsbAsm;
static scpi_asm_t        g_sBtAsm;

void SysTick_Handler(void) { g_u32Ms++; }

static void vHwGateOff(void)
{
    vEl15BspGateForceOff();
    g_sCtrl.load_on = false;
}

static void vHwWdtInit(void)
{
    WDT_CMD = WDT_CMD_ENABLE;
    WDT_CMD = WDT_CMD_UNLOCK;
    WDT_DIV = 4U;
    WDT_RLD = 625U;
    WDT_CMD = WDT_CMD_RELOAD;
}

static int xBtWrite(const void *p, int n, void *ud)
{
    (void)ud;
    if (!p || n <= 0) return 0;
    vEl15BspBtWrite((const uint8_t *)p, (uint32_t)n);
    return n;
}

static int xUsbWrite(const void *p, int n, void *ud)
{
    (void)ud;
    if (!p || n <= 0) return 0;
    const uint8_t *pu8 = (const uint8_t *)p;
    int iSent = 0;
    while (iSent < n) {
        uint32_t u32W = u32El15UsbdCdcWrite(pu8 + iSent, (uint32_t)(n - iSent));
        if (u32W == 0U) {
            vEl15UsbdCdcPoll();
            if (!bEl15UsbdCdcReady()) break;
        }
        iSent += (int)u32W;
    }
    return iSent;
}

static int xNzwRd(uint32_t b, uint32_t o, void *p, uint32_t l, void *c) { (void)c; return xEl15FlashNzwRead(b, o, p, l); }
static int xNzwWr(uint32_t b, uint32_t o, const void *p, uint32_t l, void *c) { (void)c; return xEl15FlashNzwProg(b, o, p, l); }
static int xNzwEr(uint32_t b, void *c) { (void)c; return xEl15FlashNzwErase(b); }

static void vFlushLcdStrip(int16_t i16Y, int16_t i16H, const uint16_t *pu16Px, void *pvUd)
{
    (void)pvUd;
    vEl15LcdXmcSetWin(0U, (uint16_t)i16Y, (uint16_t)(el15LCD_W - 1U), (uint16_t)(i16Y + i16H - 1));
    vEl15LcdXmcBlitRgb565(pu16Px, (uint32_t)el15LCD_W * (uint32_t)i16H);
}

static void vPollChannel(el15_rx_ring_t *psRing, scpi_asm_t *psAsm, scpi_t *psCtx,
                         el15_atk_proto_t *psAtk, uint32_t u32Now_ms)
{
    uint8_t u8Byte = 0U;
    for (;;) {
        el15_rx_pop_t eEv = el15_rx_ring_pop(psRing, &u8Byte);
        if (eEv == EL15_RX_POP_EMPTY) break;
        if (eEv == EL15_RX_POP_RESET) { vScpiAsmInit(psAsm); continue; }
        if (eEv == EL15_RX_POP_OVERFLOW) {
            vScpiAsmInit(psAsm);
            vScpiError(psCtx, -363, NULL);
            continue;
        }
        // Compile-gated atk-xtool binary demux (0xAF frames) on BT channel; ASCII passes to SCPI
        if (psAtk && bEl15AtkFeedByte(psAtk, u8Byte, u32Now_ms)) {
            continue;
        }
        int iRv = xScpiAsmFeed(psAsm, u8Byte);
        if (iRv == scpiASM_LINE) vScpiExec(psCtx, psAsm->acBuf);
        else if (iRv == scpiASM_REJECT) vScpiError(psCtx, psAsm->Err, NULL);
    }
}

// Freestanding ln(x) for positive x (used for verified v2_seg1 NTC Beta equation)
static float fFastLn(float x)
{
    if (x <= 0.0f) return -10.0f;
    int32_t iExp = 0;
    while (x >= 2.0f) { x *= 0.5f; iExp++; }
    while (x < 0.5f)  { x *= 2.0f; iExp--; }
    float y = (x - 1.0f) / (x + 1.0f);
    float y2 = y * y;
    float s = y * (2.0f + y2 * (0.6666667f + y2 * (0.4f + y2 * 0.2857143f)));
    return s + (float)iExp * 0.69314718f;
}

// Verified NTC formula from v2_seg1.bin:0x08007458..0x080074FC (10k B=3950, 3.3V pullup, 2.5V VREF+)
static double dNtcTempFromAdc2(uint16_t u16AvgRaw)
{
    float fV = (float)u16AvgRaw * (2.500f / 4095.0f);
    if (fV <= 0.05f || fV >= 3.25f) return 25.0;
    float fRatio = fV / (3.300f - fV);
    return (double)(3950.0f / (fFastLn(fRatio) + 13.2484f) - 273.15f);
}

enum {
    EDIT_OVP = 0, EDIT_OCP, EDIT_OPP, EDIT_OTP, EDIT_UVP,
    EDIT_SET_CC, EDIT_SET_CV, EDIT_SET_CR, EDIT_SET_CP,
    EDIT_BATT_I, EDIT_BATT_CUT
};

static void vShowToast(const char *pcMsg, uint32_t u32Now_ms)
{
    g_sUi.pcToast      = pcMsg;
    g_u32ToastUntil_ms = u32Now_ms + 2000U;
}

static void vOpenNumEdit(uint8_t u8Target, const char *pcTitle, const char *pcUnit,
                         double dCur, double dMin, double dMax, uint8_t u8Total, uint8_t u8Frac)
{
    double dScale = 1.0;
    for (uint8_t i = 0U; i < u8Frac; i++) dScale *= 10.0;
    el15_num_edit_t *e = &g_sUi.sEdit;
    e->bActive     = true;
    e->pcTitle     = pcTitle;
    e->pcUnit      = pcUnit;
    e->i32Val      = (int32_t)(dCur * dScale + 0.5);
    e->i32Min      = (int32_t)(dMin * dScale + 0.5);
    e->i32Max      = (int32_t)(dMax * dScale + 0.5);
    e->u8TotalDigs = u8Total;
    e->u8FracDigs  = u8Frac;
    e->u8CursorPos = (u8Frac > 0U) ? u8Frac : 0U; // Start cursor on ones digit
    e->u8TargetId  = u8Target;
}

static void vCommitNumEdit(uint32_t u32Now_ms)
{
    el15_num_edit_t *e = &g_sUi.sEdit;
    double dScale = 1.0;
    for (uint8_t i = 0U; i < e->u8FracDigs; i++) dScale *= 10.0;
    double dVal = (double)e->i32Val / dScale;
    switch (e->u8TargetId) {
    case EDIT_OVP:      g_sCtrl.safety.cfg.ovp_v = dVal; break;
    case EDIT_OCP:      g_sCtrl.safety.cfg.ocp_a = dVal; break;
    case EDIT_OPP:      g_sCtrl.safety.cfg.opp_w = dVal; break;
    case EDIT_OTP:      g_sCtrl.safety.cfg.otp_c = dVal; break;
    case EDIT_UVP:      g_sCtrl.safety.cfg.uvp_v = dVal; g_sCtrl.safety.cfg.uvp_enabled = (dVal > 0.0); break;
    case EDIT_SET_CC:   g_sCtrl.curr_a = dVal; break;
    case EDIT_SET_CV:   g_sCtrl.volt_v = dVal; break;
    case EDIT_SET_CR:   g_sCtrl.res_ohm = dVal; break;
    case EDIT_SET_CP:   g_sCtrl.pow_w = dVal; break;
    case EDIT_BATT_I:   g_sCtrl.batt_a = dVal; break;
    case EDIT_BATT_CUT: g_sCtrl.batt_cutoff_v = dVal; break;
    }
    e->bActive = false;
    vShowToast("Value saved", u32Now_ms);
}

static void vHandleNumEditKey(uint8_t u8Key, uint32_t u32Now_ms)
{
    el15_num_edit_t *e = &g_sUi.sEdit;
    if (u8Key == (uint8_t)el15KEY_LEFT) {
        if (e->u8CursorPos + 1U < e->u8TotalDigs) e->u8CursorPos++;
    } else if (u8Key == (uint8_t)el15KEY_RIGHT) {
        if (e->u8CursorPos > 0U) e->u8CursorPos--;
    } else if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_DOWN) {
        int32_t i32Step = 1;
        for (uint8_t i = 0U; i < e->u8CursorPos; i++) i32Step *= 10;
        int32_t i32Next = (u8Key == (uint8_t)el15KEY_UP) ? (e->i32Val + i32Step) : (e->i32Val - i32Step);
        if (i32Next > e->i32Max) i32Next = e->i32Max;
        if (i32Next < e->i32Min) i32Next = e->i32Min;
        e->i32Val = i32Next;
    } else if (u8Key == (uint8_t)el15KEY_OK) {
        vCommitNumEdit(u32Now_ms);
    } else if (u8Key == (uint8_t)el15KEY_BACK || u8Key == (uint8_t)el15KEY_HOME) {
        e->bActive = false;
        vShowToast("Edit cancelled", u32Now_ms);
    }
}

static void vHandleKeyPress(uint8_t u8Key, uint32_t u32Now_ms)
{
    g_sHwDiag.i8LastKey   = (int8_t)u8Key;
    g_sUi.u8LastKeyPlus1  = (uint8_t)(u8Key + 1U);
    (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_KEY, u32Now_ms);

    if (el15_safety_is_tripped(&g_sCtrl.safety)) {
        if (u8Key == (uint8_t)el15KEY_OK || u8Key == (uint8_t)el15KEY_BACK) {
            el15_safety_clear(&g_sCtrl.safety);
        }
        return;
    }

    if (u8Key == (uint8_t)el15KEY_POWER) {
        // P1 safety: gate stays forced OFF until active DAC control & protection trips are verified
        vHwGateOff();
        vShowToast("LOAD LOCKED (DAC CAL PENDING)", u32Now_ms);
        return;
    }

    if (g_sUi.sEdit.bActive) {
        vHandleNumEditKey(u8Key, u32Now_ms);
        return;
    }

    // Verified 9-key map: K0=GEAR, K1=UP, K2=HOME, K3=LEFT, K4=OK, K5=RIGHT, K6=BACK, K7=DOWN, K8=POWER
    if (u8Key == (uint8_t)el15KEY_GEAR) {
        g_sUi.eScreen      = (g_sUi.eScreen == el15SCR_MENU) ? el15SCR_MAIN : el15SCR_MENU;
        g_sUi.u8ModeCursor = 0U;
        return;
    }
    if (u8Key == (uint8_t)el15KEY_HOME) {
        g_sUi.eScreen      = (g_sUi.eScreen == el15SCR_MAIN) ? el15SCR_MENU : el15SCR_MAIN;
        g_sUi.u8ModeCursor = 0U;
        return;
    }

    if (g_sUi.eScreen == el15SCR_MENU) {
        uint8_t u8C = g_sUi.u8ModeCursor % 8U;
        if (u8Key == (uint8_t)el15KEY_LEFT)       g_sUi.u8ModeCursor = (uint8_t)((u8C + 7U) % 8U);
        else if (u8Key == (uint8_t)el15KEY_RIGHT) g_sUi.u8ModeCursor = (uint8_t)((u8C + 1U) % 8U);
        else if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_DOWN) {
            g_sUi.u8ModeCursor = (uint8_t)((u8C + 4U) % 8U);
        } else if (u8Key == (uint8_t)el15KEY_OK) {
            g_sUi.u8ModeCursor = 0U;
            switch (u8C) {
            case 0U: g_sUi.eScreen = el15SCR_MODE; break;
            case 1U: g_sUi.eScreen = el15SCR_PROT; break;
            case 2U: g_sUi.eScreen = el15SCR_BATT; break;
            case 3U: g_sUi.eScreen = el15SCR_PLOT; break;
            case 4U: g_sCtrl.remote_sense = !g_sCtrl.remote_sense; g_sUi.u8ModeCursor = 4U; break;
            case 5U: g_sUi.eScreen = el15SCR_COMM; break;
            case 6U: g_sUi.eScreen = el15SCR_DCR;  break;
            case 7U: g_sUi.eScreen = el15SCR_DIAG; break;
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            g_sUi.eScreen = el15SCR_MAIN;
        }
        return;
    }

    if (g_sUi.eScreen == el15SCR_MODE) {
        uint8_t u8C = g_sUi.u8ModeCursor % 6U;
        if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_LEFT) {
            g_sUi.u8ModeCursor = (uint8_t)((u8C + 5U) % 6U);
        } else if (u8Key == (uint8_t)el15KEY_DOWN || u8Key == (uint8_t)el15KEY_RIGHT) {
            g_sUi.u8ModeCursor = (uint8_t)((u8C + 1U) % 6U);
        } else if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8C < 4U) {
                el15_ctrl_set_func(&g_sCtrl, (el15_func_e)u8C);
                g_sUi.eScreen = el15SCR_LOAD;
            } else if (u8C == 4U) {
                el15_ctrl_set_opmode(&g_sCtrl, EL15_OPMODE_BATT);
                g_sUi.eScreen = el15SCR_BATT;
            } else {
                el15_ctrl_set_opmode(&g_sCtrl, EL15_OPMODE_DCR);
                g_sUi.eScreen = el15SCR_DCR;
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            g_sUi.eScreen = el15SCR_MENU;
            g_sUi.u8ModeCursor = 0U;
        }
        return;
    }

    if (g_sUi.eScreen == el15SCR_PROT) {
        uint8_t u8C = g_sUi.u8ModeCursor % 6U;
        if (u8Key == (uint8_t)el15KEY_UP)        g_sUi.u8ModeCursor = (uint8_t)((u8C + 5U) % 6U);
        else if (u8Key == (uint8_t)el15KEY_DOWN) g_sUi.u8ModeCursor = (uint8_t)((u8C + 1U) % 6U);
        else if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8C == 0U)      vOpenNumEdit(EDIT_OVP, "Edit OVP", "V",  g_sCtrl.safety.cfg.ovp_v, 0.5, 62.0,  4U, 2U);
            else if (u8C == 1U) vOpenNumEdit(EDIT_OCP, "Edit OCP", "A",  g_sCtrl.safety.cfg.ocp_a, 0.1, 12.5,  4U, 2U);
            else if (u8C == 2U) vOpenNumEdit(EDIT_OPP, "Edit OPP", "W",  g_sCtrl.safety.cfg.opp_w, 0.5, 153.0, 4U, 1U);
            else if (u8C == 3U) vOpenNumEdit(EDIT_OTP, "Edit OTP", "°C", g_sCtrl.safety.cfg.otp_c, 50.0, 90.0, 2U, 0U);
            else if (u8C == 4U) vOpenNumEdit(EDIT_UVP, "Edit UVP", "V",  g_sCtrl.safety.cfg.uvp_v, 0.0, 60.0,  4U, 2U);
            else {
                el15_safety_clear(&g_sCtrl.safety);
                vShowToast("Faults cleared", u32Now_ms);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            g_sUi.eScreen = el15SCR_MENU;
            g_sUi.u8ModeCursor = 1U;
        }
        return;
    }

    if (g_sUi.eScreen == el15SCR_COMM) {
        uint8_t u8C = g_sUi.u8ModeCursor % 6U;
        if (u8Key == (uint8_t)el15KEY_UP)        g_sUi.u8ModeCursor = (uint8_t)((u8C + 5U) % 6U);
        else if (u8Key == (uint8_t)el15KEY_DOWN) g_sUi.u8ModeCursor = (uint8_t)((u8C + 1U) % 6U);
        else if (u8Key == (uint8_t)el15KEY_OK || u8Key == (uint8_t)el15KEY_LEFT || u8Key == (uint8_t)el15KEY_RIGHT) {
            if (u8C == 1U) g_sCtrl.bt_enabled = !g_sCtrl.bt_enabled;
            else if (u8C == 5U) g_sCtrl.remote_sense = !g_sCtrl.remote_sense;
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            g_sUi.eScreen = el15SCR_MENU;
            g_sUi.u8ModeCursor = 5U;
        }
        return;
    }

    if (g_sUi.eScreen == el15SCR_DIAG) {
        if (u8Key == (uint8_t)el15KEY_OK) {
            g_sCtrl.diag_unlocked = !g_sCtrl.diag_unlocked;
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            g_sUi.eScreen = el15SCR_MENU;
            g_sUi.u8ModeCursor = 7U;
        }
        return;
    }

    if (g_sUi.eScreen == el15SCR_PLOT) {
        el15_plot_key_e ePk = el15PKEY_BACK;
        uint8_t u8Step = 1U;
        if (u8Key == (uint8_t)el15KEY_UP)         { ePk = el15PKEY_UP; }
        else if (u8Key == (uint8_t)el15KEY_DOWN)  { ePk = el15PKEY_DOWN; }
        else if (u8Key == (uint8_t)el15KEY_OK)    { ePk = el15PKEY_OK; }
        else if (u8Key == (uint8_t)el15KEY_LEFT)  { ePk = el15PKEY_LEFT;  u8Step = 8U; }
        else if (u8Key == (uint8_t)el15KEY_RIGHT) { ePk = el15PKEY_RIGHT; u8Step = 8U; }
        if (eEl15PlotHandleKey(&g_sPlot, &g_sHist, ePk, u8Step) == el15PLOT_ACT_EXIT_SCREEN) {
            g_sUi.eScreen = el15SCR_MAIN;
        }
        return;
    }

    if (g_sUi.eScreen == el15SCR_MAIN) {
        if (u8Key == (uint8_t)el15KEY_LEFT) {
            g_sUi.eScreen = el15SCR_PLOT;
        } else if (u8Key == (uint8_t)el15KEY_OK || u8Key == (uint8_t)el15KEY_RIGHT || u8Key == (uint8_t)el15KEY_DOWN) {
            g_sUi.eScreen = el15SCR_MODE;
            g_sUi.u8ModeCursor = 0U;
        }
        return;
    }

    // LOAD / BATT / DCR screens
    if (u8Key == (uint8_t)el15KEY_OK) {
        if (g_sUi.eScreen == el15SCR_LOAD) {
            if (g_sCtrl.func == EL15_FUNC_CURR)      vOpenNumEdit(EDIT_SET_CC, "Edit CC Set", "A", g_sCtrl.curr_a,  0.0, EL15_CURR_MAX, 5U, 3U);
            else if (g_sCtrl.func == EL15_FUNC_VOLT) vOpenNumEdit(EDIT_SET_CV, "Edit CV Set", "V", g_sCtrl.volt_v,  EL15_VOLT_MIN, EL15_VOLT_MAX, 4U, 2U);
            else if (g_sCtrl.func == EL15_FUNC_RES)  vOpenNumEdit(EDIT_SET_CR, "Edit CR Set", "Ω", g_sCtrl.res_ohm, EL15_RES_MIN, EL15_RES_MAX, 5U, 1U);
            else                                     vOpenNumEdit(EDIT_SET_CP, "Edit CP Set", "W", g_sCtrl.pow_w,   0.0, EL15_POW_MAX, 5U, 2U);
        } else if (g_sUi.eScreen == el15SCR_BATT) {
            vOpenNumEdit(EDIT_BATT_I, "Edit Disch I", "A", g_sCtrl.batt_a, 0.05, EL15_CURR_MAX, 4U, 2U);
        } else {
            g_sUi.eScreen = el15SCR_MENU;
            g_sUi.u8ModeCursor = 0U;
        }
    } else if (g_sUi.eScreen == el15SCR_BATT && u8Key == (uint8_t)el15KEY_RIGHT) {
        vOpenNumEdit(EDIT_BATT_CUT, "Edit Cutoff V", "V", g_sCtrl.batt_cutoff_v, 0.1, 60.0, 4U, 2U);
    } else if (u8Key == (uint8_t)el15KEY_BACK) {
        g_sUi.eScreen = el15SCR_MODE;
        g_sUi.u8ModeCursor = 0U;
    } else if (u8Key == (uint8_t)el15KEY_LEFT || u8Key == (uint8_t)el15KEY_RIGHT) {
        g_sUi.eScreen = el15SCR_PLOT;
    }
}

int main(void)
{
    // P1: Force gate OFF before clocks or peripherals initialize
    vHwGateOff();
    vEl15BspClockInit240MHz();
    vEl15BspIoInit();
    vEl15LcdXmcInit();
    vEl15BspBtInit();
    vEl15BspSpi4Bind(&g_sAdc);
    (void)eEl15AdcDetectAndInit(&g_sAdc, 660U);
    vEl15UsbdCdcInit();

    g_sHwDiag.u32LcdId  = u32El15LcdXmcGetCachedId();
    g_sHwDiag.u8AdcType = (uint8_t)g_sAdc.eType;

    // Read-only load of unit's factory calibration from OEM NV sector 501 (0x080FA800)
    (void)bEl15CalLoadOemSector(&g_sCal,
                                (const uint8_t *)(uintptr_t)el15CAL_OEM_SEC501_ADDR,
                                el15CAL_OEM_SEC501_LEN);

    el15_ctrl_init(&g_sCtrl, vHwGateOff);
    vEl15ProfInit(&g_sProf);
    el15_blkdev_t sNzwDev = { xNzwRd, xNzwWr, xNzwEr, NULL, el15FLASH_SECTOR_SZ, el15FLASH_LFS_SECTORS };
    if (xEl15StorageMount(&g_sStorage, &sNzwDev, true) == 0) {
        (void)xEl15StorageLoadProfiles(&g_sStorage, &g_sProf);
    }
    vEl15OtaInit(&g_sOta, &g_sStorage);
    vEl15DispPwrInit(&g_sDisp, 0U);
    vEl15HistInit(&g_sHist);
    vEl15PlotInit(&g_sPlot, &g_sHistFreeze, el15PLOT_DEFAULT_COLS);
    vEl15AtkInit(&g_sAtk, &g_sCtrl, xBtWrite, NULL, (g_sAdc.eType == el15ADC_SC1641) ? 10U : 20U);
    el15_scpi_init(&g_sCtrl, "ALIENTEK,EL15-OPEN,HW0001," EL15_FW_VERSION);
    vEl15ScpiBindEnv(&g_sProf, &g_sDisp, &g_sHist);
    vEl15ScpiBindStorage(&g_sStorage, &g_sOta);
    vEl15ScpiBindDiag(&g_sHwDiag);

    // Strip rasterizer initial boot-standby frame
    vEl15UiRenderFrame(&g_sUi, &g_sCtrl, &g_sProf, &g_sHist, &g_sDisp, g_au16Strip, vFlushLcdStrip, NULL);

    el15_rx_ring_init(&g_sUsbRing, g_au8UsbRx, sizeof(g_au8UsbRx));
    el15_rx_ring_init(&g_sBtRing,  g_au8BtRx,  sizeof(g_au8BtRx));
    vScpiAsmInit(&g_sUsbAsm);
    vScpiAsmInit(&g_sBtAsm);

    scpi_t sUsbCtx; memset(&sUsbCtx, 0, sizeof(sUsbCtx));
    sUsbCtx.pfWrite = xUsbWrite; sUsbCtx.Chan = 0;

    scpi_t sBtCtx; memset(&sBtCtx, 0, sizeof(sBtCtx));
    sBtCtx.pfWrite = xBtWrite; sBtCtx.Chan = 1;

    // 1 kHz SysTick at HCLK = 240 MHz; clear PRIMASK (DFU bootloader jumps with IRQs disabled!)
    SYST_RVR = (el15CLK_HCLK_HZ / 1000UL) - 1UL;
    SYST_CVR = 0U;
    SYST_CSR = 7U;
    __asm__ volatile("cpsie i" ::: "memory");

    vHwWdtInit();

    uint32_t u32LastCtrl_ms  = 0U;
    uint32_t u32LastUi_ms    = 0U;
    uint16_t u16KeyRawPrev   = 0U;
    uint16_t u16KeyStable    = 0U;
    uint8_t  u8KeyStableCnt  = 0U;
    uint8_t  u8AdcMuxCh      = 0U;
    bool     bBtEnabledHw    = true;
    for (;;) {
        uint32_t u32Now_ms = g_u32Ms;
        vEl15UsbdCdcPoll();
        uint8_t au8UsbTmp[64];
        uint32_t u32Got = u32El15UsbdCdcRead(au8UsbTmp, sizeof(au8UsbTmp));
        if (u32Got > 0U) {
            el15_rx_ring_push(&g_sUsbRing, au8UsbTmp, u32Got);
        }
        uint8_t au8BtTmp[64];
        uint32_t u32BtGot = u32El15BspBtPollRead(au8BtTmp, sizeof(au8BtTmp));
        if (u32BtGot > 0U) {
            el15_rx_ring_push(&g_sBtRing, au8BtTmp, u32BtGot);
        }
        vPollChannel(&g_sUsbRing, &g_sUsbAsm, &sUsbCtx, NULL,    u32Now_ms);
        vPollChannel(&g_sBtRing,  &g_sBtAsm,  &sBtCtx,  &g_sAtk, u32Now_ms);

        // Poll 24-bit SPI4 ADC on active-low PE3 DRDY (alternate AIN1 / AIN2)
        if (g_sAdc.eType != el15ADC_NONE && bEl15BspSpi4Drdy()) {
            int32_t i32Raw = i32El15AdcRead24(&g_sAdc);
            if (u8AdcMuxCh == 0U) {
                g_sHwDiag.i32AdcCh0 = i32Raw;
                u8AdcMuxCh = 1U;
            } else {
                g_sHwDiag.i32AdcCh1 = i32Raw;
                u8AdcMuxCh = 0U;
            }
            (void)xEl15AdcSetMux(&g_sAdc, u8AdcMuxCh);
        }

        if ((u32Now_ms - u32LastCtrl_ms) >= 5U) { // 200 Hz control & history tick
            u32LastCtrl_ms = u32Now_ms;

            // Debounced 9-button scan (20 ms stability filter)
            uint16_t u16KeyRaw = u16El15BspKeysSample();
            g_sHwDiag.u16KeyMask = u16KeyRaw;
            if (u16KeyRaw == u16KeyRawPrev) {
                if (u8KeyStableCnt < 4U) {
                    u8KeyStableCnt++;
                } else if (u16KeyRaw != u16KeyStable) {
                    uint16_t u16Rise = (uint16_t)(u16KeyRaw & (uint16_t)(~u16KeyStable));
                    u16KeyStable = u16KeyRaw;
                    for (uint8_t k = 0U; k < (uint8_t)el15KEY_COUNT; k++) {
                        if (u16Rise & (uint16_t)(1U << k)) {
                            vHandleKeyPress(k, u32Now_ms);
                        }
                    }
                }
            } else {
                u16KeyRawPrev  = u16KeyRaw;
                u8KeyStableCnt = 0U;
            }

            // Apply live BT ON/OFF toggle from panel key or SYST:COMM:BLE:ENAB
            if (g_sCtrl.bt_enabled != bBtEnabledHw) {
                bBtEnabledHw = g_sCtrl.bt_enabled;
                WDT_CMD = WDT_CMD_RELOAD;
                vEl15BspBtSetEnable(bBtEnabledHw);
                WDT_CMD = WDT_CMD_RELOAD;
            }
            g_sHwDiag.u8BtPb8 = bEl15BspBtStatusPin() ? 1U : 0U;
            // 4x oversampled NTC temperature read (v2_seg1:0x08007458)
            uint32_t u32NtcSum = (uint32_t)u16El15BspAdc2Read() + (uint32_t)u16El15BspAdc2Read() +
                                 (uint32_t)u16El15BspAdc2Read() + (uint32_t)u16El15BspAdc2Read();
            g_sHwDiag.u16Adc2Raw = (uint16_t)(u32NtcSum >> 2);
            double dTemp_c = dNtcTempFromAdc2(g_sHwDiag.u16Adc2Raw);

            // Live factory-calibrated passive voltmeter & ammeter from LTD2220 (v2_seg1:0x08009C2C..0x08009CDE)
            double dV = 0.0;
            double dI = 0.0;
            if (g_sAdc.eType != el15ADC_NONE) {
                const el15_cal_curve_t *psVCurve = g_sCtrl.remote_sense ? &g_sCal.sV4Wire : &g_sCal.sV2Wire;
                int32_t i32V = (g_sHwDiag.i32AdcCh0 > 0) ? g_sHwDiag.i32AdcCh0 : 0;
                int32_t i32I = (g_sHwDiag.i32AdcCh1 > 0) ? g_sHwDiag.i32AdcCh1 : 0;
                float fV = fEl15CalEval(psVCurve, (float)i32V);
                float fI = fEl15CalEval(&g_sCal.sIBank1, (float)i32I);
                if (fV < 0.0f) fV = 0.0f;
                if (fI < 0.0f || (!g_sCtrl.load_on && fI < 0.002f)) fI = 0.0f;
                dV = (double)fV;
                dI = (double)fI;
            }
            (void)el15_ctrl_update_meas(&g_sCtrl, dV, dI, dTemp_c, 0.005, 0U);
            vEl15HistPush(&g_sHist, (int32_t)(dV * 10000.0 + 0.5), (int32_t)(dI * 10000.0 + 0.5));

            vEl15BspSetRemoteSense(g_sCtrl.remote_sense);
            el15_safety_hb_ctrl(&g_sCtrl.safety, u32Now_ms);
            el15_safety_hb_samp(&g_sCtrl.safety, u32Now_ms);
            vEl15DispPwrTick(&g_sDisp, u32Now_ms);
            if (el15_safety_is_tripped(&g_sCtrl.safety)) {
                (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_ALARM, u32Now_ms);
            }
            vEl15BspBacklightDuty_pct(u8El15DispPwrDuty_pct(&g_sDisp));
            const el15_scpi_env_t *psEnv = psEl15ScpiEnv();
            uint8_t u8FanPct = (psEnv && psEnv->i8FanPwmOverride >= 0)
                                   ? (uint8_t)psEnv->i8FanPwmOverride
                                   : (uint8_t)(g_sCtrl.meas.fan_speed * 20U);
            vEl15BspFanDuty_pct(u8FanPct);
        }

        if ((u32Now_ms - u32LastUi_ms) >= 100U) { // 10 Hz strip UI refresh when awake
            u32LastUi_ms = u32Now_ms;
            if (g_sUi.pcToast && (int32_t)(u32Now_ms - g_u32ToastUntil_ms) >= 0) {
                g_sUi.pcToast = NULL;
            }
            if (g_sDisp.eState != el15DISP_SLEEP) {
                vEl15UiRenderFrame(&g_sUi, &g_sCtrl, &g_sProf, &g_sHist, &g_sDisp,
                                   g_au16Strip, vFlushLcdStrip, NULL);
            }
        }

        if (el15_safety_can_kick_wdt(&g_sCtrl.safety, u32Now_ms)) {
            WDT_CMD = WDT_CMD_RELOAD;
        }

        if (psEl15ScpiEnv()->bOtaCommitReq && bEl15OtaCanCommit(&g_sOta, &g_sCtrl)) {
            vHwGateOff();
            vEl15BspFanDuty_pct(0U);
            // Allow USB-CDC host to finish reading any queued status before detaching
            uint32_t u32WaitStart = g_u32Ms;
            while ((g_u32Ms - u32WaitStart) < 50U) {
                vEl15UsbdCdcPoll();
                WDT_CMD = WDT_CMD_RELOAD;
            }
            uint32_t u32OtaSz = g_sOta.u32ExpectedSize;
            uint32_t u32OtaCrc = g_sOta.u32ExpectedCrc32;
            uint8_t *pu8Ram = (uint8_t *)g_uHistOta.au32OtaWords;
            lfs_file_t sF;
            struct lfs_file_config sFc;
            memset(&sFc, 0, sizeof(sFc));
            sFc.buffer = g_sStorage.au8FileBuf;
            if (u32OtaSz >= 16U && u32OtaSz <= el15OTA_MAX_BYTES &&
                lfs_file_opencfg(&g_sStorage.sLfs, &sF, "/ota/stage.bin", LFS_O_RDONLY, &sFc) == LFS_ERR_OK) {
                uint32_t u32Got = 0U;
                while (u32Got < u32OtaSz) {
                    uint32_t u32Chunk = (u32OtaSz - u32Got > 256U) ? 256U : (u32OtaSz - u32Got);
                    lfs_ssize_t xR = lfs_file_read(&g_sStorage.sLfs, &sF, pu8Ram + u32Got, u32Chunk);
                    WDT_CMD = WDT_CMD_RELOAD;
                    if (xR <= 0) break;
                    u32Got += (uint32_t)xR;
                }
                (void)lfs_file_close(&g_sStorage.sLfs, &sF);
                if (u32Got == u32OtaSz && el15_crc32(pu8Ram, u32OtaSz) == u32OtaCrc) {
                    (void)xEl15FlashOtaCommitFromRam(pu8Ram, u32OtaSz); // Does not return on success
                }
            }
            // If load/CRC failed before erase, abort cleanly and re-init history
            vEl15OtaAbort(&g_sOta);
            vEl15HistInit(&g_sHist);
            vEl15PlotInit(&g_sPlot, &g_sHistFreeze, el15PLOT_DEFAULT_COLS);
        }

        if (g_sCtrl.dfu_requested) {
            vHwGateOff();
            SCB_AIRCR = 0x05FA0004UL;
            while (1) {}
        }
    }
}
