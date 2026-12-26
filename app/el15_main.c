// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_main.c — Complete AT32F403AVGT7 bare-metal firmware (zero heap, 124 KiB ZW Flash)
#include "at32_regs.h"
#include "el15_adc_drv.h"
#include "el15_atk_proto.h"
#include "el15_bsp_clk.h"
#include "el15_bsp_io.h"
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
static el15_hist_t       g_sHist;       // 60 KiB live 2-tier 5/15/30/60/300 s ring
static el15_hist_t       g_sHistFreeze; // 60 KiB frozen snapshot for GRAPHS Pause/Inspect
static el15_plot_ctrl_t  g_sPlot;
static el15_adc_drv_t    g_sAdc;
static el15_storage_t    g_sStorage;
static el15_ota_t        g_sOta;
static el15_atk_proto_t  g_sAtk;
static el15_ui_state_t   g_sUi = { el15SCR_MAIN, 0U, &g_sPlot, 0U };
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

static void vHandleKeyPress(uint8_t u8Key, uint32_t u32Now_ms)
{
    g_sHwDiag.i8LastKey   = (int8_t)u8Key;
    g_sUi.u8LastKeyPlus1  = (uint8_t)(u8Key + 1U);
    (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_KEY, u32Now_ms);

    if (el15_safety_is_tripped(&g_sCtrl.safety)) {
        el15_safety_clear(&g_sCtrl.safety);
        return;
    }

    // Key 0 (PE15, verified DFU/Settings button from dfu_bl:0x080CA9D2) toggles BT ON/OFF
    if (u8Key == (uint8_t)el15KEY_0_PE15) {
        g_sCtrl.bt_enabled = !g_sCtrl.bt_enabled;
        return;
    }

    // Bring-up navigation across screens/menus (P1: no key energizes MOSFET gate yet)
    if (g_sUi.eScreen == el15SCR_MODE) {
        if (u8Key == (uint8_t)el15KEY_3_PE13 || u8Key == (uint8_t)el15KEY_1_PE14) {
            g_sUi.u8ModeCursor = (uint8_t)((g_sUi.u8ModeCursor + 5U) % 6U);
            return;
        }
        if (u8Key == (uint8_t)el15KEY_4_PB10 || u8Key == (uint8_t)el15KEY_2_PB11) {
            g_sUi.u8ModeCursor = (uint8_t)((g_sUi.u8ModeCursor + 1U) % 6U);
            return;
        }
        if (u8Key == (uint8_t)el15KEY_5_PB0 || u8Key == (uint8_t)el15KEY_6_PE12) {
            if (g_sUi.u8ModeCursor < 4U) {
                el15_ctrl_set_func(&g_sCtrl, (el15_func_e)g_sUi.u8ModeCursor);
                g_sUi.eScreen = el15SCR_LOAD;
            } else if (g_sUi.u8ModeCursor == 4U) {
                g_sUi.eScreen = el15SCR_BATT;
            } else {
                g_sUi.eScreen = el15SCR_PLOT;
            }
            return;
        }
        g_sUi.eScreen = el15SCR_MAIN;
        return;
    }

    if (g_sUi.eScreen == el15SCR_PLOT) {
        el15_plot_key_e ePk = el15PKEY_BACK;
        uint8_t u8Step = 1U;
        if (u8Key == (uint8_t)el15KEY_3_PE13)      { ePk = el15PKEY_UP; }
        else if (u8Key == (uint8_t)el15KEY_4_PB10) { ePk = el15PKEY_DOWN; }
        else if (u8Key == (uint8_t)el15KEY_5_PB0)  { ePk = el15PKEY_OK; }
        else if (u8Key == (uint8_t)el15KEY_1_PE14) { ePk = el15PKEY_LEFT;  u8Step = 8U; }
        else if (u8Key == (uint8_t)el15KEY_2_PB11) { ePk = el15PKEY_RIGHT; u8Step = 8U; }
        if (eEl15PlotHandleKey(&g_sPlot, &g_sHist, ePk, u8Step) == el15PLOT_ACT_EXIT_SCREEN) {
            g_sUi.eScreen = el15SCR_MAIN;
        }
        return;
    }

    if (u8Key == (uint8_t)el15KEY_1_PE14) {
        g_sUi.eScreen = (el15_screen_e)(((uint8_t)g_sUi.eScreen + 4U) % 5U);
    } else if (u8Key == (uint8_t)el15KEY_2_PB11) {
        g_sUi.eScreen = (el15_screen_e)(((uint8_t)g_sUi.eScreen + 1U) % 5U);
    } else if (u8Key == (uint8_t)el15KEY_7_PB1 || u8Key == (uint8_t)el15KEY_8_PD8) {
        g_sUi.eScreen = (g_sUi.eScreen == el15SCR_PLOT) ? el15SCR_MAIN : el15SCR_PLOT;
    } else {
        g_sUi.eScreen = (g_sUi.eScreen == el15SCR_MAIN) ? el15SCR_MODE : el15SCR_MAIN;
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
    el15_scpi_init(&g_sCtrl, "ALIENTEK,EL15-OPEN,HW0001,0.1.0");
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
                vEl15BspBtSetEnable(bBtEnabledHw);
            }
            g_sHwDiag.u8BtPb8    = bEl15BspBtStatusPin() ? 1U : 0U;
            g_sHwDiag.u16Adc2Raw = u16El15BspAdc2Read();

            vEl15BspSetRemoteSense(g_sCtrl.remote_sense);
            el15_safety_hb_ctrl(&g_sCtrl.safety, u32Now_ms);
            el15_safety_hb_samp(&g_sCtrl.safety, u32Now_ms);
            vEl15DispPwrTick(&g_sDisp, u32Now_ms);
            if (el15_safety_is_tripped(&g_sCtrl.safety)) {
                (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_ALARM, u32Now_ms);
            }
            vEl15BspBacklightDuty_pct(u8El15DispPwrDuty_pct(&g_sDisp));
            vEl15BspFanDuty_pct((uint8_t)(g_sCtrl.meas.fan_speed * 20U));
        }

        if ((u32Now_ms - u32LastUi_ms) >= 100U) { // 10 Hz strip UI refresh when awake
            u32LastUi_ms = u32Now_ms;
            if (g_sDisp.eState != el15DISP_SLEEP) {
                vEl15UiRenderFrame(&g_sUi, &g_sCtrl, &g_sProf, &g_sHist, &g_sDisp,
                                   g_au16Strip, vFlushLcdStrip, NULL);
            }
        }

        if (el15_safety_can_kick_wdt(&g_sCtrl.safety, u32Now_ms)) {
            WDT_CMD = WDT_CMD_RELOAD;
        }

        if (g_sCtrl.dfu_requested) {
            vHwGateOff();
            SCB_AIRCR = 0x05FA0004UL;
            while (1) {}
        }
    }
}
