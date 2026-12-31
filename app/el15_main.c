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
#include "el15_help.h"
#include "el15_hist.h"
#include "el15_lcd_xmc.h"
#include "el15_ota.h"
#include "el15_perf.h"
#include "el15_profile.h"
#include "el15_rx_ring.h"
#include "el15_scpi.h"
#include "el15_sess_log.h"
#include "el15_storage.h"
#include "el15_tran.h"
#include "el15_ui.h"
#include "el15_usbd_cdc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static volatile uint32_t g_u32Ms = 0U;

// 16-byte image identity header placed at offset 0x184 immediately after .isr_vector (D-01)
const el15_img_hdr_t g_sEl15ImgHdr __attribute__((section(".el15_hdr"), used)) = {
    el15OTA_IMG_MAGIC,
    el15OTA_BOARD_ID,
    el15OTA_IMG_TYPE_APP,
    el15OTA_HDR_VER,
    0U,
    0UL
};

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
static el15_sess_log_t   g_sSessLog;
static el15_tran_rt_t    g_sTranRt;
static el15_ota_t        g_sOta;
static el15_atk_proto_t  g_sAtk;
static el15_ui_state_t     g_sUi = { el15SCR_MAIN, 0U, &g_sPlot, 0U, {0}, {0}, {0}, 0U, NULL, false };
static el15_ui_frame_ctx_t g_sUiFrame;
static uint32_t          g_u32ToastUntil_ms = 0U;
static bool              g_bUiDirty         = false;
static el15_hw_diag_t    g_sHwDiag = { 0U, 0U, 0U, -1, 0U, 0, 0, 0U, 0, 1U, el15DAC_HARD_OFF, 0U };
static uint16_t          g_au16Strip[el15LCD_W * el15STRIP_H]; // 10 KiB Option A strip buffer

// Hierarchical navigation stack (strict 1-level-up Back restoring exact parent screen & focus)
typedef struct {
    el15_screen_e eScreen;
    uint8_t       u8Focus;
    uint8_t       u8SubAction;
} el15_nav_entry_t;

#define el15NAV_STACK_MAX 8U
static el15_nav_entry_t g_asNavStack[el15NAV_STACK_MAX];
static uint8_t          g_u8NavDepth      = 0U;
static el15_screen_e    g_eActiveOpScreen = el15SCR_MAIN;

static uint8_t           g_au8UsbRx[1024];
static uint8_t           g_au8BtRx[1024];
static el15_rx_ring_t    g_sUsbRing;
static el15_rx_ring_t    g_sBtRing;
static scpi_asm_t        g_sUsbAsm;
static scpi_asm_t        g_sBtAsm;
static scpi_t            g_sUsbCtx;
static scpi_t            g_sBtCtx;

void SysTick_Handler(void) { g_u32Ms++; }

static char              g_acIdn[64];
static char              g_acDynToast[40];
static uint32_t          g_u32BeepUntil_ms = 0U;
static bool              g_bBeepActive     = false;
static bool              g_bFaultPrev      = false;
static uint8_t           g_u8DcrPhase      = 0U; // 0=idle, 1=I1 pulse, 2=I2 pulse
static uint32_t          g_u32DcrPhase_ms  = 0U;
static float             g_fDcrV1Sum = 0.0f, g_fDcrI1Sum = 0.0f;
static float             g_fDcrV2Sum = 0.0f, g_fDcrI2Sum = 0.0f;
static uint16_t          g_u16DcrN1  = 0U,  g_u16DcrN2  = 0U;

static __attribute__((noinline)) void vBeepStartLvl(uint8_t u8Lvl, uint32_t u32Dur_ms)
{
    if (u8Lvl == 0U || u32Dur_ms == 0U) return;
    vEl15BspBuzzerSet(u8Lvl);
    g_u32BeepUntil_ms = g_u32Ms + u32Dur_ms;
    g_bBeepActive     = true;
}

static __attribute__((noinline)) void vBeepStart(uint32_t u32Dur_ms)
{
    vBeepStartLvl(g_sCtrl.u8BuzzerLvl, u32Dur_ms);
}

static void vBeepTick(uint32_t u32Now_ms)
{
    if (g_bBeepActive && (int32_t)(u32Now_ms - g_u32BeepUntil_ms) >= 0) {
        vEl15BspBuzzerSet(0U);
        g_bBeepActive = false;
    }
}

static bool              g_bRegActive    = false;
static bool              g_bRegCv        = false;
static bool              g_bReg4W        = false;
static bool              g_bRegBank2     = false;
static float             g_fRegTarget    = 0.0f;
static uint32_t          g_u32RegTrim_ms = 0U;
static uint8_t           g_u8RegFineCnt  = 0U;

static uint32_t u32IrqSaveDisable(void)
{
    uint32_t u32Primask;
    __asm__ volatile("mrs %0, primask\ncpsid i" : "=r"(u32Primask) :: "memory");
    return u32Primask;
}

static void vIrqRestore(uint32_t u32Primask)
{
    __asm__ volatile("msr primask, %0" :: "r"(u32Primask) : "memory");
}

static void vHwGateOff(void)
{
    // P1: Atomic IRQ-masked stop of TMR5 + transient disarm + analog gate HARD-OFF
    uint32_t u32Pm = u32IrqSaveDisable();
    vEl15BspTranTimerStop();
    vEl15TranDisarm(&g_sTranRt, &g_sCtrl);
    vEl15BspGateForceOff();
    g_sCtrl.bLoadOn      = false;
    g_sCtrl.sList.bRunning = false;
    g_sCtrl.sList.u32StepRem_ms = 0U;
    g_sCtrl.u32TimerRem_ms = 0U;
    g_bRegActive         = false;
    g_u8RegFineCnt       = 0U;
    g_u8DcrPhase         = 0U;
    g_sHwDiag.u32DacDual = el15DAC_HARD_OFF;
    vIrqRestore(u32Pm);
}

static void vTranTimerIsr(void)
{
    uint32_t u32Dac = el15DAC_HARD_OFF;
    uint16_t u16Pr  = 0U;
    bool bWr        = false;
    bool bKeep      = bEl15TranIsrTick(&g_sTranRt, &g_sCtrl, &u32Dac, &u16Pr, &bWr);
    if (bWr) {
        vEl15BspDacSetDual(u32Dac);
        g_sHwDiag.u32DacDual = u32Dac;
    }
    if (bKeep && u16Pr > 0U) {
        vEl15BspTranTimerReload(u16Pr);
    } else {
        vEl15BspTranTimerStop();
    }
}

static bool bTranArmHw(void)
{
    uint32_t u32Pm = u32IrqSaveDisable();
    vEl15BspTranTimerStop();
    uint32_t u32InitDac = el15DAC_HARD_OFF;
    uint16_t u16FirstPr = 0U;
    if (!bEl15TranArm(&g_sTranRt, &g_sCtrl, &g_sCal, &u32InitDac, &u16FirstPr)) {
        vEl15BspGateForceOff();
        g_sHwDiag.u32DacDual = el15DAC_HARD_OFF;
        g_bRegActive         = false;
        vIrqRestore(u32Pm);
        return false;
    }
    // P1: Force HARD-OFF before changing CC/CV loop mux or Bank-2 switch
    if (g_bRegActive && (g_bRegCv || (g_bRegBank2 != g_sTranRt.bBank2))) {
        vEl15BspDacSetDual(el15DAC_HARD_OFF);
    }
    vEl15BspSetCvLoop(false);
    vEl15BspSetBank2(g_sTranRt.bBank2);
    vEl15BspDacSetDual(u32InitDac);
    g_sHwDiag.u32DacDual = u32InitDac;
    g_bRegActive         = true;
    g_bRegCv             = false;
    g_bReg4W             = g_sCtrl.bRemoteSense;
    g_bRegBank2          = g_sTranRt.bBank2;
    g_u8RegFineCnt       = 0U;
    if (u16FirstPr > 0U) {
        vEl15BspTranTimerStart(u16FirstPr);
    }
    vIrqRestore(u32Pm);
    return true;
}

static bool bTranTrigCb(void *pvUd)
{
    (void)pvUd;
    if (!g_sCtrl.bLoadOn || g_sCtrl.eOpMode != EL15_OPMODE_TRAN ||
        bEl15SafetyIsTripped(&g_sCtrl.sSafety)) {
        return false;
    }
    if (!g_sTranRt.bArmed || bEl15TranConfigChanged(&g_sTranRt, &g_sCtrl)) {
        if (!bTranArmHw()) return false;
    }
    uint32_t u32Pm = u32IrqSaveDisable();
    uint32_t u32Dac = el15DAC_HARD_OFF;
    uint16_t u16Pr  = 0U;
    bool bOk = bEl15TranTrigger(&g_sTranRt, &g_sCtrl, &u32Dac, &u16Pr);
    if (bOk) {
        vEl15BspDacSetDual(u32Dac);
        g_sHwDiag.u32DacDual = u32Dac;
        if (u16Pr > 0U) vEl15BspTranTimerStart(u16Pr);
        else            vEl15BspTranTimerStop();
    }
    vIrqRestore(u32Pm);
    return bOk;
}

static __attribute__((noinline)) void vShowToast(const char *pcMsg, bool bOk);

static __attribute__((noinline)) void vActiveLoadRegulateTick(uint32_t u32Now_ms, float fV, float fI)
{
    if (!g_sCtrl.bLoadOn || bEl15SafetyIsTripped(&g_sCtrl.sSafety) ||
        bEl15CtrlHasLimitConflict(&g_sCtrl, NULL)) {
        if (g_bRegActive || g_sTranRt.bArmed || g_u8DcrPhase != 0U || g_sHwDiag.u32DacDual != el15DAC_HARD_OFF) {
            vHwGateOff();
        }
        return;
    }

    if (g_sCtrl.eOpMode == EL15_OPMODE_TRAN) {
        if (!g_sTranRt.bArmed || bEl15TranConfigChanged(&g_sTranRt, &g_sCtrl)) {
            (void)bTranArmHw();
        }
    } else {
        if (g_sTranRt.bArmed) {
            vHwGateOff();
            return;
        }
        bool bFromList = (g_sCtrl.eOpMode == EL15_OPMODE_LIST && g_sCtrl.sList.bRunning);
        el15_func_e eActFunc = bFromList ? g_sCtrl.sList.asSteps[g_sCtrl.sList.u8ActiveStep].eFunc : g_sCtrl.eFunc;
        float fActLvl = bFromList ? g_sCtrl.sList.asSteps[g_sCtrl.sList.u8ActiveStep].fLevel : 0.0f;
        bool bCv = ((g_sCtrl.eOpMode == EL15_OPMODE_FIXED || bFromList) && eActFunc == EL15_FUNC_VOLT);
        float fTarget = 0.0f;
        if (bCv) {
            fTarget = bFromList ? fActLvl : g_sCtrl.fVolt_V;
        } else if (g_sCtrl.eOpMode == EL15_OPMODE_BATT) {
        fTarget = g_sCtrl.fBatt_A;
    } else if (g_sCtrl.eOpMode == EL15_OPMODE_DCR) {
        // 2-step DCR pulse sequencer: 250 ms @ I1 + 250 ms @ I2 -> auto-OFF + mOhm result
        if (g_u8DcrPhase == 0U) {
            float fI1 = g_sCtrl.fDcrI1_A;
            float fI2 = g_sCtrl.fDcrI2_A;
            if (fV < 0.20f || fI1 < 0.05f || fI2 <= fI1 + 0.04f ||
                fI2 > g_sCtrl.sSafety.sCfg.fOcp_A || fI2 > EL15_CURR_MAX) {
                vHwGateOff();
                vShowToast("DCR: Check DUT & I1<I2", false);
                return;
            }
            g_u8DcrPhase     = 1U;
            g_u32DcrPhase_ms = u32Now_ms;
            g_fDcrV1Sum = g_fDcrI1Sum = 0.0f; g_u16DcrN1 = 0U;
            g_fDcrV2Sum = g_fDcrI2Sum = 0.0f; g_u16DcrN2 = 0U;
        }
        uint32_t u32Dt = u32Now_ms - g_u32DcrPhase_ms;
        if (g_u8DcrPhase == 1U) {
            fTarget = g_sCtrl.fDcrI1_A;
            if (u32Dt >= 200U && u32Dt < 260U) {
                g_fDcrV1Sum += fV; g_fDcrI1Sum += fI; g_u16DcrN1++;
            } else if (u32Dt >= 260U) {
                g_u8DcrPhase     = 2U;
                g_u32DcrPhase_ms = u32Now_ms;
                fTarget = g_sCtrl.fDcrI2_A;
            }
        } else {
            fTarget = g_sCtrl.fDcrI2_A;
            if (u32Dt >= 200U && u32Dt < 260U) {
                g_fDcrV2Sum += fV; g_fDcrI2Sum += fI; g_u16DcrN2++;
            } else if (u32Dt >= 260U) {
                vHwGateOff();
                if (g_u16DcrN1 > 0U && g_u16DcrN2 > 0U) {
                    float fV1 = g_fDcrV1Sum / (float)g_u16DcrN1;
                    float fI1 = g_fDcrI1Sum / (float)g_u16DcrN1;
                    float fV2 = g_fDcrV2Sum / (float)g_u16DcrN2;
                    float fI2 = g_fDcrI2Sum / (float)g_u16DcrN2;
                    float fDi = fI2 - fI1;
                    if (fDi > 0.02f) {
                        float fR = (fV1 - fV2) / fDi;
                        if (fR < 0.0f) fR = 0.0f;
                        g_sCtrl.sMeas.fDcr_Ohm = fR;
                        char acNum[20];
                        if (fR < 1.0f) xEl15FmtF(acNum, sizeof(acNum), fR * 1000.0f, 1U, " mΩ");
                        else           xEl15FmtF(acNum, sizeof(acNum), fR, 3U, " Ω");
                        snprintf(g_acDynToast, sizeof(g_acDynToast), "DCR: %s", acNum);
                        vShowToast(g_acDynToast, true);
                        vBeepStart(120U);
                    } else {
                        vShowToast("DCR: Low dI", false);
                    }
                }
                return;
            }
        }
    } else if (eActFunc == EL15_FUNC_CURR) {
        fTarget = bFromList ? fActLvl : g_sCtrl.fCurr_A;
    } else if (eActFunc == EL15_FUNC_RES) {
        float fR = bFromList ? fActLvl : g_sCtrl.fRes_Ohm;
        fTarget = (fV > 0.05f && fR >= 0.1f) ? (fV / fR) : 0.0f;
    } else {
        float fW = bFromList ? fActLvl : g_sCtrl.fPow_W;
        fTarget = (fV > 0.1f && fW > 0.0f) ? (fW / fV) : 0.0f;
    }

    if (!bCv) {
        float fMaxI = (g_sCtrl.sSafety.sCfg.fOcp_A < EL15_CURR_MAX) ? g_sCtrl.sSafety.sCfg.fOcp_A : EL15_CURR_MAX;
        if (fV > 0.1f && (g_sCtrl.sSafety.sCfg.fOpp_W / fV) < fMaxI) {
            fMaxI = g_sCtrl.sSafety.sCfg.fOpp_W / fV;
        }
        if (fTarget < 0.0f) fTarget = 0.0f;
        if (fTarget > fMaxI) fTarget = fMaxI;
    }

    float fDiff = fTarget - g_fRegTarget;
    if (fDiff < 0.0f) fDiff = -fDiff;
    bool bNeedApply = !g_bRegActive || (bCv != g_bRegCv) ||
                      (g_sCtrl.bRemoteSense != g_bReg4W) || (fDiff > 1e-4f);

    if (bNeedApply) {
        bool bBank2 = false;
        uint32_t u32Dual = el15DAC_HARD_OFF;
        if (bCv) {
            bBank2  = true;
            u32Dual = u32El15CalCvDac(&g_sCal, fTarget, g_sCtrl.bRemoteSense);
        } else if (fTarget > 0.0f) {
            u32Dual = u32El15CalCcDac(&g_sCal, fTarget, &bBank2);
        }
        // P1: Force HARD-OFF before toggling PA2 CC/CV analog loop mux
        if (g_bRegActive && (bCv != g_bRegCv)) {
            vEl15BspDacSetDual(el15DAC_HARD_OFF);
        }
        vEl15BspSetCvLoop(bCv);
        vEl15BspSetBank2(bBank2);
        vEl15BspDacSetDual(u32Dual);
        g_sHwDiag.u32DacDual = u32Dual;
        g_bRegActive         = true;
        g_bRegCv             = bCv;
        g_bReg4W             = g_sCtrl.bRemoteSense;
        g_bRegBank2          = bBank2;
        g_fRegTarget         = fTarget;
        g_u32RegTrim_ms      = u32Now_ms;
        g_u8RegFineCnt       = 0U;
    } else if (fTarget > 0.0f && (u32Now_ms - g_u32RegTrim_ms) >= 200U) {
        // Closed-loop vernier DAC2 trim (v2_seg2:0x0802A94C CC, 0x0802AB54 CV)
        // Guard against wind-up on open terminals (CC: V >= 0.05 V; CV: I >= 5 mA)
        g_u32RegTrim_ms = u32Now_ms;
        bool bCanTrim = bCv ? (fI >= 0.005f) : (fV >= 0.05f);
        if (bCanTrim) {
            float fErr   = bCv ? (fTarget - fV) : (fTarget - fI);
            float fAbsE  = (fErr < 0.0f) ? -fErr : fErr;
            float fHi    = bCv ? 0.004f  : 0.003f;
            float fLo    = bCv ? 0.0005f : 0.0003f;
            float fStepE = 0.0f;
            if (fAbsE > fHi) {
                fStepE = fErr;
                g_u8RegFineCnt = 0U;
            } else if (fAbsE > fLo) {
                g_u8RegFineCnt++;
                if (g_u8RegFineCnt >= 4U) {
                    fStepE = fErr * 0.6f;
                    g_u8RegFineCnt = 0U;
                }
            } else {
                g_u8RegFineCnt = 0U;
            }

            if (fStepE != 0.0f) {
                float fSlope = bCv ? (g_bReg4W ? g_sCal.sDac.fCv4wSlope : g_sCal.sDac.fCv2wSlope)
                                   : (g_bRegBank2 ? g_sCal.sDac.fCc2Slope : g_sCal.sDac.fCc1Slope);
                uint16_t u16Cur  = u16El15BspDacGetFine();
                uint16_t u16Next = u16Cur;
                if (bEl15CalTrimFine(u16Cur, fStepE, fSlope, g_sCal.sDac.fFineGain, &u16Next)) {
                    vEl15BspDacSetFine(u16Next);
                    g_sHwDiag.u32DacDual = (g_sHwDiag.u32DacDual & 0x0FFFUL) | ((uint32_t)u16Next << 16);
                } else {
                    // Vernier near rail: re-center coarse+fine DACs while preserving accumulated trim
                    uint32_t u32Dual = u32El15CalRecenterDac(g_sHwDiag.u32DacDual, fStepE, fSlope, g_sCal.sDac.fFineGain);
                    vEl15BspDacSetDual(u32Dual);
                    g_sHwDiag.u32DacDual = u32Dual;
                }
            }
        }
    }
    }

    // PB3 TMR2_CH2 100 Hz load-power proportional PWM (v2_seg1:0x08004186)
    float fP = fV * fI;
    int32_t i32Aux = (int32_t)(15.0f + (fP / 150.0f) * 100.0f);
    if (i32Aux < 0) i32Aux = 0;
    if (i32Aux > 100) i32Aux = 100;
    vEl15BspAuxPowerPwm_pct((uint8_t)i32Aux);
}

static void vHwWdtInit(void)
{
    // Unlock and wait for WDT_STS sync flags before writing DIV/RLD, then enable
    WDT_CMD = WDT_CMD_UNLOCK;
    for (uint32_t i = 0U; i < 100000U && (WDT_STS & 3U); i++) {}
    WDT_DIV = 4U;
    WDT_RLD = 625U;
    for (uint32_t i = 0U; i < 100000U && (WDT_STS & 3U); i++) {}
    WDT_CMD = WDT_CMD_RELOAD;
    WDT_CMD = WDT_CMD_ENABLE;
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
    uint32_t u32Start_ms = g_u32Ms;
    while (iSent < n) {
        uint32_t u32W = u32El15UsbdCdcWrite(pu8 + iSent, (uint32_t)(n - iSent));
        if (u32W == 0U) {
            vEl15UsbdCdcPoll();
            if (!bEl15UsbdCdcReady()) break;
            if ((uint32_t)(g_u32Ms - u32Start_ms) >= 30U) break; // Bounded TX stall timeout (A-06)
        } else {
            u32Start_ms = g_u32Ms;
        }
        iSent += (int)u32W;
    }
    return iSent;
}

static int xNzwRd(uint32_t b, uint32_t o, void *p, uint32_t l, void *c)
{
    (void)c;
    return xEl15FlashNzwRead(b, o, p, l);
}

static int xNzwWr(uint32_t b, uint32_t o, const void *p, uint32_t l, void *c)
{
    (void)c;
    if (g_sCtrl.bLoadOn) return -1; // P1 hardware-boundary gate: zero Flash writes while load ON
    WDT_CMD = WDT_CMD_RELOAD;
    int iRc = xEl15FlashNzwProg(b, o, p, l);
    WDT_CMD = WDT_CMD_RELOAD;
    return iRc;
}

static int xNzwEr(uint32_t b, void *c)
{
    (void)c;
    if (g_sCtrl.bLoadOn) return -1; // P1 hardware-boundary gate: zero Flash erases while load ON
    WDT_CMD = WDT_CMD_RELOAD;
    int iRc = xEl15FlashNzwErase(b);
    WDT_CMD = WDT_CMD_RELOAD;
    return iRc;
}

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
        el15_rx_pop_t eEv = eEl15RxRingPop(psRing, &u8Byte);
        if (eEv == EL15_RX_POP_EMPTY) break;
        if (eEv == EL15_RX_POP_RESET) { vScpiAsmInit(psAsm); continue; }
        if (eEv == EL15_RX_POP_OVERFLOW) {
            vScpiAsmInit(psAsm);
            vScpiError(psCtx, -363, NULL);
            continue;
        }
        if (psAtk && bEl15AtkFeedByte(psAtk, u8Byte, u32Now_ms)) {
            continue;
        }
        int iRv = xScpiAsmFeed(psAsm, u8Byte);
        if (iRv == scpiASM_LINE) {
            el15PERF_START(u32ScpiT0);
            vScpiExec(psCtx, psAsm->acBuf);
            el15PERF_END(el15PERF_SCPI_EXEC, u32ScpiT0);
        } else if (iRv == scpiASM_REJECT) {
            vScpiError(psCtx, psAsm->Err, NULL);
        }
    }
}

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

static float fNtcTempFromAdc2(uint16_t u16AvgRaw, bool *pbFault)
{
    // Open/shorted NTC guard: ADC2 <= 40 or >= 4050 triggers EL15_FLT_NTC (A-02)
    if (u16AvgRaw <= 40U || u16AvgRaw >= 4050U) {
        if (pbFault) *pbFault = true;
        return 25.0f;
    }
    if (pbFault) *pbFault = false;
    float fV = (float)u16AvgRaw * (2.500f / 4095.0f);
    if (fV <= 0.05f || fV >= 3.25f) {
        if (pbFault) *pbFault = true;
        return 25.0f;
    }
    float fRatio = fV / (3.300f - fV);
    return 3950.0f / (fFastLn(fRatio) + 13.2484f) - 273.15f;
}

// ###################################### PERSISTENCE HELPERS ####################################

static __attribute__((noinline)) void vShowToast(const char *pcMsg, bool bGood)
{
    g_sUi.pcToast      = pcMsg;
    g_sUi.bToastGood   = bGood;
    g_u32ToastUntil_ms = g_u32Ms + 2000U;
}

typedef struct {
    float *pfVar;
    float  fLo;
    float  fHi;
} el15_cfg_fmap_t;

static const el15_cfg_fmap_t k_asCfgFloats[13] = {
    { &g_sCtrl.sSafety.sCfg.fOvp_V, 0.5f,          62.0f          },
    { &g_sCtrl.sSafety.sCfg.fOcp_A, 0.1f,          12.5f          },
    { &g_sCtrl.sSafety.sCfg.fOpp_W, 0.5f,          153.0f         },
    { &g_sCtrl.sSafety.sCfg.fOtp_degC, 50.0f,         90.0f          },
    { &g_sCtrl.sSafety.sCfg.fUvp_V, 0.0f,          60.0f          },
    { &g_sCtrl.fCurr_A,           0.0f,          EL15_CURR_MAX  },
    { &g_sCtrl.fVolt_V,           EL15_VOLT_MIN, EL15_VOLT_MAX  },
    { &g_sCtrl.fRes_Ohm,          EL15_RES_MIN,  EL15_RES_MAX   },
    { &g_sCtrl.fPow_W,            0.0f,          EL15_POW_MAX   },
    { &g_sCtrl.fBatt_A,           0.05f,         EL15_CURR_MAX  },
    { &g_sCtrl.fBattCutoff_V,    0.1f,          60.0f          },
    { &g_sCtrl.fDcrI1_A,         0.05f,         EL15_CURR_MAX  },
    { &g_sCtrl.fDcrI2_A,         0.05f,         EL15_CURR_MAX  },
};

static bool bPersistSettings(void)
{
    if (!g_sStorage.bMounted || g_sCtrl.bLoadOn) return false;
    _Static_assert(offsetof(el15_settings_t, fDcrI2_A) - offsetof(el15_settings_t, fOvp_V) == 12U * sizeof(float), "cfg float block");
    el15_settings_t sCfg;
    memset(&sCfg, 0, sizeof(sCfg));
    float *pfDst = &sCfg.fOvp_V;
    for (uint8_t i = 0U; i < 13U; i++) pfDst[i] = *k_asCfgFloats[i].pfVar;
    sCfg.u8UvpEnabled     = g_sCtrl.sSafety.sCfg.bUvpEnabled ? 1U : 0U;
    sCfg.u8ActiveLvl      = g_sDisp.u8ActiveLvl;
    sCfg.u8DimLvl         = g_sDisp.u8DimLvl;
    sCfg.u32DimDelay_ms   = g_sDisp.u32DimDelay_ms;
    sCfg.u32SleepDelay_ms = g_sDisp.u32SleepDelay_ms;
    sCfg.u8BtEnabled      = g_sCtrl.bBtEnabled ? 1U : 0U;
    sCfg.u8RemoteSense    = g_sCtrl.bRemoteSense ? 1U : 0U;
    sCfg.u8BuzzerLvl      = g_sCtrl.u8BuzzerLvl;
    sCfg.u8BootMode       = g_sCtrl.u8BootMode;
    sCfg.u8BtFailsafeOff  = g_sCtrl.bBtFailsafeOff ? 1U : 0U;
    strncpy(sCfg.acBleName, g_sCtrl.acBleName, sizeof(sCfg.acBleName) - 1U);
    WDT_CMD = WDT_CMD_RELOAD;
    int iRv = xEl15StorageSaveSettings(&g_sStorage, &sCfg);
    WDT_CMD = WDT_CMD_RELOAD;
    return (iRv == 0);
}

static bool bPersistSettingsCb(void *pvUd)
{
    (void)pvUd;
    return bPersistSettings();
}

static __attribute__((noinline)) void vPersistSeqToast(void)
{
    bool bOk = (xEl15StorageSaveSeqCtrl(&g_sStorage, &g_sCtrl) == 0);
    vShowToast(bOk ? "Saved" : "Applied (RAM)", bOk);
}

static void vApplyBootScreen(void)
{
    g_u8NavDepth = 0U;
    g_sUi.u8Focus = 0U;
    switch (g_sCtrl.u8BootMode) {
    case 1U: vEl15CtrlSetFunc(&g_sCtrl, EL15_FUNC_CURR); g_eActiveOpScreen = el15SCR_LOAD; break;
    case 2U: vEl15CtrlSetFunc(&g_sCtrl, EL15_FUNC_VOLT); g_eActiveOpScreen = el15SCR_LOAD; break;
    case 3U: vEl15CtrlSetFunc(&g_sCtrl, EL15_FUNC_RES);  g_eActiveOpScreen = el15SCR_LOAD; break;
    case 4U: vEl15CtrlSetFunc(&g_sCtrl, EL15_FUNC_POW);  g_eActiveOpScreen = el15SCR_LOAD; break;
    case 5U: vEl15CtrlSetOpMode(&g_sCtrl, EL15_OPMODE_BATT); g_eActiveOpScreen = el15SCR_BATT; break;
    case 6U: vEl15CtrlSetOpMode(&g_sCtrl, EL15_OPMODE_DCR);  g_eActiveOpScreen = el15SCR_DCR;  break;
    case 7U: vEl15CtrlSetOpMode(&g_sCtrl, EL15_OPMODE_TRAN); g_eActiveOpScreen = el15SCR_TRAN; break;
    case 8U: vEl15CtrlSetOpMode(&g_sCtrl, EL15_OPMODE_LIST); g_eActiveOpScreen = el15SCR_LIST; g_sUi.u8SubAction = 0U; break;
    default: g_eActiveOpScreen = el15SCR_MAIN; break;
    }
    g_sUi.eScreen = g_eActiveOpScreen;
}

static __attribute__((noinline)) void vLoadSettingsFromFlash(void)
{
    el15_settings_t sCfg;
    if (xEl15StorageLoadSettings(&g_sStorage, &sCfg) == 0) {
        const float *pfSrc = &sCfg.fOvp_V;
        for (uint8_t i = 0U; i < 13U; i++) {
            float fV = pfSrc[i];
            if (isfinite(fV) && fV >= k_asCfgFloats[i].fLo && fV <= k_asCfgFloats[i].fHi) {
                *k_asCfgFloats[i].pfVar = fV;
            }
        }
        g_sCtrl.sSafety.sCfg.bUvpEnabled = (sCfg.u8UvpEnabled != 0U);
        if (sCfg.u8ActiveLvl >= 1U && sCfg.u8ActiveLvl <= 10U)          g_sDisp.u8ActiveLvl = sCfg.u8ActiveLvl;
        if (sCfg.u8DimLvl <= 10U)                                       g_sDisp.u8DimLvl = sCfg.u8DimLvl;
        g_sDisp.u32DimDelay_ms   = sCfg.u32DimDelay_ms;
        g_sDisp.u32SleepDelay_ms = sCfg.u32SleepDelay_ms;
        g_sCtrl.bBtEnabled       = (sCfg.u8BtEnabled != 0U);
        g_sCtrl.bRemoteSense     = (sCfg.u8RemoteSense != 0U);
        g_sCtrl.u8BuzzerLvl     = (sCfg.u8BuzzerLvl <= 4U) ? sCfg.u8BuzzerLvl : 1U;
        g_sCtrl.u8BootMode        = (sCfg.u8BootMode < 9U)   ? sCfg.u8BootMode  : 0U;
        g_sCtrl.bBtFailsafeOff  = (sCfg.u8BtFailsafeOff != 0U);
        if (sCfg.acBleName[0] != '\0') {
            strncpy(g_sCtrl.acBleName, sCfg.acBleName, sizeof(g_sCtrl.acBleName) - 1U);
            g_sCtrl.acBleName[sizeof(g_sCtrl.acBleName) - 1U] = '\0';
        }
    }
    (void)xEl15StorageLoadSeqCtrl(&g_sStorage, &g_sCtrl);
}

// ###################################### NAVIGATION STACK #######################################

static __attribute__((noinline)) void vNavPush(el15_screen_e eNext, uint8_t u8NextFocus)
{
    g_sUi.sInline.bActive = false;
    if (g_u8NavDepth < el15NAV_STACK_MAX) {
        g_asNavStack[g_u8NavDepth].eScreen     = g_sUi.eScreen;
        g_asNavStack[g_u8NavDepth].u8Focus     = g_sUi.u8Focus;
        g_asNavStack[g_u8NavDepth].u8SubAction = g_sUi.u8SubAction;
        g_u8NavDepth++;
    }
    g_sUi.eScreen = eNext;
    g_sUi.u8Focus = u8NextFocus;
}

static __attribute__((noinline)) void vNavPop(el15_screen_e eFallback)
{
    g_sUi.sInline.bActive = false;
    if (g_u8NavDepth > 0U) {
        g_u8NavDepth--;
        g_sUi.eScreen     = g_asNavStack[g_u8NavDepth].eScreen;
        g_sUi.u8Focus     = g_asNavStack[g_u8NavDepth].u8Focus;
        g_sUi.u8SubAction = g_asNavStack[g_u8NavDepth].u8SubAction;
    } else {
        g_sUi.eScreen = eFallback;
        g_sUi.u8Focus = 0U;
    }
}

static __attribute__((noinline)) void vNavGoHome(void)
{
    g_sUi.sInline.bActive = false;
    g_u8NavDepth  = 0U;
    g_sUi.eScreen = g_eActiveOpScreen;
    g_sUi.u8Focus = 0U;
    if (g_eActiveOpScreen == el15SCR_MAIN) {
        uint8_t u8Idx = 0U;
        if (psEl15ProfModeBanner(&g_sProf, &u8Idx)) g_sUi.u8SubAction = u8Idx;
    }
}

// ###################################### DIGIT-EDIT POPOVER #####################################

enum {
    EDIT_OVP = 0, EDIT_OCP, EDIT_OPP, EDIT_OTP, EDIT_UVP,
    EDIT_SET_CC, EDIT_SET_CV, EDIT_SET_CR, EDIT_SET_CP,
    EDIT_BATT_I, EDIT_BATT_CUT,
    EDIT_DCR_I1, EDIT_DCR_I2,
    EDIT_TRAN_A, EDIT_TRAN_B, EDIT_TRAN_FREQ, EDIT_TRAN_DUTY, EDIT_TRAN_PW,
    EDIT_LIST_CNT, EDIT_LIST_REP, EDIT_TIMER_S, EDIT_LIST_DWELL,
    EDIT_PROF_CC, EDIT_PROF_CV, EDIT_PROF_CR, EDIT_PROF_CP,
    EDIT_PROF_CUT, EDIT_PROF_OVP, EDIT_PROF_OCP, EDIT_PROF_OPP, EDIT_PROF_OTP,
    EDIT_COUNT,
    EDIT_LIST_LVL = EDIT_COUNT
};

enum {
    EUNIT_NONE = 0, EUNIT_V, EUNIT_A, EUNIT_W, EUNIT_OHM,
    EUNIT_DEGC, EUNIT_HZ, EUNIT_PCT, EUNIT_S, EUNIT_X
};

static const char *const k_apcEditUnit[] = {
    "", "V", "A", "W", "Ω", "°C", "Hz", "%", "s", "x"
};

typedef struct {
    const char *pcTitle;
    int32_t     i32Max;     // Pre-scaled by 10^u8Frac (exact integer, zero FP32 rounding)
    uint16_t    u16Min;     // Pre-scaled by 10^u8Frac
    uint8_t     u8Unit;     // EUNIT_*
    uint8_t     u8DigPack;  // (u8Total << 4) | u8Frac
} el15_edit_meta_t;

#define ED_M(t, u, mn, mx, tot, fr) { (t), (mx), (mn), (u), (uint8_t)(((tot) << 4) | (fr)) }

static const el15_edit_meta_t k_asEditMeta[EDIT_COUNT] = {
    [EDIT_OVP]       = ED_M("Edit OVP",      EUNIT_V,    50U,    6200,    4U, 2U),
    [EDIT_OCP]       = ED_M("Edit OCP",      EUNIT_A,    10U,    1250,    4U, 2U),
    [EDIT_OPP]       = ED_M("Edit OPP",      EUNIT_W,     5U,    1530,    4U, 1U),
    [EDIT_OTP]       = ED_M("Edit OTP",      EUNIT_DEGC, 50U,      90,    2U, 0U),
    [EDIT_UVP]       = ED_M("Edit UVP",      EUNIT_V,     0U,    6000,    4U, 2U),
    [EDIT_SET_CC]    = ED_M("CC Setpoint",   EUNIT_A,     0U,   12000,    5U, 3U),
    [EDIT_SET_CV]    = ED_M("CV Setpoint",   EUNIT_V,    10U,    6000,    4U, 2U),
    [EDIT_SET_CR]    = ED_M("CR Setpoint",   EUNIT_OHM,   1U,   75000,    5U, 1U),
    [EDIT_SET_CP]    = ED_M("CP Setpoint",   EUNIT_W,     0U,   15000,    5U, 2U),
    [EDIT_BATT_I]    = ED_M("Edit Disch I",  EUNIT_A,     5U,    1200,    4U, 2U),
    [EDIT_BATT_CUT]  = ED_M("Edit Cutoff V", EUNIT_V,    10U,    6000,    4U, 2U),
    [EDIT_DCR_I1]    = ED_M("Edit I1 Pulse", EUNIT_A,     5U,    1200,    4U, 2U),
    [EDIT_DCR_I2]    = ED_M("Edit I2 Pulse", EUNIT_A,     5U,    1200,    4U, 2U),
    [EDIT_TRAN_A]    = ED_M("TRAN Level A",  EUNIT_A,     0U,   12000,    5U, 3U),
    [EDIT_TRAN_B]    = ED_M("TRAN Level B",  EUNIT_A,     0U,   12000,    5U, 3U),
    [EDIT_TRAN_FREQ] = ED_M("TRAN Freq",     EUNIT_HZ,    1U,    5000,    4U, 1U),
    [EDIT_TRAN_DUTY] = ED_M("TRAN Duty",     EUNIT_PCT,   1U,      99,    2U, 0U),
    [EDIT_TRAN_PW]   = ED_M("TRAN Width",    EUNIT_S,     1U,   10000,    5U, 3U),
    [EDIT_LIST_CNT]  = ED_M("LIST Steps",    EUNIT_NONE,  1U,      16,    2U, 0U),
    [EDIT_LIST_REP]  = ED_M("LIST Repeat",   EUNIT_X,     0U,    9999,    4U, 0U),
    [EDIT_TIMER_S]   = ED_M("Auto Timer",    EUNIT_S,     0U,   86400,    5U, 0U),
    [EDIT_LIST_DWELL]= ED_M("Step Dwell",    EUNIT_S,     5U, 8640000,    7U, 2U),
    [EDIT_PROF_CC]   = ED_M("Prof Curr",     EUNIT_A,     0U,   12000,    5U, 3U),
    [EDIT_PROF_CV]   = ED_M("Prof Volt",     EUNIT_V,    10U,    6000,    4U, 2U),
    [EDIT_PROF_CR]   = ED_M("Prof Res",      EUNIT_OHM,   1U,   75000,    5U, 1U),
    [EDIT_PROF_CP]   = ED_M("Prof Pow",      EUNIT_W,     0U,   15000,    5U, 2U),
    [EDIT_PROF_CUT]  = ED_M("Prof Cutoff",   EUNIT_V,    10U,    6000,    4U, 2U),
    [EDIT_PROF_OVP]  = ED_M("Prof OVP",      EUNIT_V,    50U,    6200,    4U, 2U),
    [EDIT_PROF_OCP]  = ED_M("Prof OCP",      EUNIT_A,    10U,    1250,    4U, 2U),
    [EDIT_PROF_OPP]  = ED_M("Prof OPP",      EUNIT_W,     5U,    1530,    4U, 1U),
    [EDIT_PROF_OTP]  = ED_M("Prof OTP",      EUNIT_DEGC, 50U,      90,    2U, 0U),
};

static __attribute__((noinline)) void vOpenNumEdit(uint8_t u8Target, float fCur, float fCapMax)
{
    if (u8Target >= EDIT_COUNT) return;
    const el15_edit_meta_t *m = &k_asEditMeta[u8Target];
    uint8_t u8Tot  = (uint8_t)(m->u8DigPack >> 4);
    uint8_t u8Frac = (uint8_t)(m->u8DigPack & 0x0FU);
    float fScale = 1.0f;
    for (uint8_t i = 0U; i < u8Frac; i++) fScale *= 10.0f;
    int32_t i32Min = (int32_t)m->u16Min;
    int32_t i32Max = m->i32Max;
    if (fCapMax > 0.0f) {
        int32_t i32Cap = (int32_t)(fCapMax * fScale + 0.5f);
        if (i32Cap < i32Max) i32Max = i32Cap;
    }
    if (i32Max < i32Min) i32Max = i32Min;
    int32_t i32Val = (int32_t)(fCur * fScale + 0.5f);
    if (i32Val > i32Max) i32Val = i32Max;
    if (i32Val < i32Min) i32Val = i32Min;
    el15_num_edit_t *e = &g_sUi.sEdit;
    e->bActive     = true;
    e->pcTitle     = m->pcTitle;
    e->pcUnit      = k_apcEditUnit[m->u8Unit];
    e->i32Val      = i32Val;
    e->i32Min      = i32Min;
    e->i32Max      = i32Max;
    e->u8TotalDigs = u8Tot;
    e->u8FracDigs  = u8Frac;
    e->u8CursorPos = u8Frac;
    e->u8TargetId  = u8Target;
}

static __attribute__((noinline)) void vOpenFuncNumEdit(el15_func_e eFunc, float fCur)
{
    float fCap = (eFunc == EL15_FUNC_CURR) ? g_sCtrl.sSafety.sCfg.fOcp_A :
                 (eFunc == EL15_FUNC_VOLT) ? g_sCtrl.sSafety.sCfg.fOvp_V :
                 (eFunc == EL15_FUNC_POW)  ? g_sCtrl.sSafety.sCfg.fOpp_W : 0.0f;
    vOpenNumEdit((uint8_t)(EDIT_SET_CC + ((uint8_t)eFunc & 3U)), fCur, fCap);
}

static __attribute__((noinline)) bool bPersistProfiles(void)
{
    if (!g_sStorage.bMounted) return false;
    WDT_CMD = WDT_CMD_RELOAD;
    int iRv = xEl15StorageSaveProfiles(&g_sStorage, &g_sProf);
    WDT_CMD = WDT_CMD_RELOAD;
    return (iRv == 0);
}

static __attribute__((noinline)) void vPersistProfileToast(void)
{
    bool bOk = bPersistProfiles();
    vShowToast(bOk ? "Profile saved" : "Profile updated", bOk);
}

static __attribute__((noinline)) void vPersistSettingsToast(void)
{
    bool bOk = bPersistSettings();
    vShowToast(bOk ? "Saved to Flash" : "Applied (RAM)", bOk);
}

static __attribute__((noinline)) void vCommitNumEdit(void)
{
    el15_num_edit_t *e = &g_sUi.sEdit;
    float fScale = 1.0f;
    for (uint8_t i = 0U; i < e->u8FracDigs; i++) fScale *= 10.0f;
    float fVal = (float)e->i32Val / fScale;

    if (e->u8TargetId == EDIT_LIST_LVL) {
        uint8_t u8S = g_sUi.u8SubAction % ((g_sCtrl.sList.u8Count > 0U) ? g_sCtrl.sList.u8Count : 1U);
        g_sCtrl.sList.asSteps[u8S].fLevel = fVal;
        e->bActive = false;
        vPersistSeqToast();
        return;
    }

    if (e->u8TargetId >= EDIT_PROF_CC) {
        uint8_t u8Slot = g_sUi.u8SubAction % el15PROF_MAX;
        el15_profile_t sP = g_sProf.asProf[u8Slot];
        uint32_t u32M = (uint32_t)(fVal * 1000.0f + 0.5f);
        if (e->u8TargetId == EDIT_PROF_CC)       sP.u32Set_mA     = u32M;
        else if (e->u8TargetId == EDIT_PROF_CV)  sP.u32Set_mV     = u32M;
        else if (e->u8TargetId == EDIT_PROF_CR)  sP.u32Set_mOhm   = u32M;
        else if (e->u8TargetId == EDIT_PROF_CP)  sP.u32Set_mW     = u32M;
        else if (e->u8TargetId == EDIT_PROF_CUT) sP.u32BattCut_mV = u32M;
        else if (e->u8TargetId == EDIT_PROF_OVP) sP.u32Ovp_mV     = u32M;
        else if (e->u8TargetId == EDIT_PROF_OCP) sP.u32Ocp_mA     = u32M;
        else if (e->u8TargetId == EDIT_PROF_OPP) sP.u32Opp_mW     = u32M;
        else if (e->u8TargetId == EDIT_PROF_OTP) sP.u16Otp_degC   = (uint16_t)(fVal + 0.5f);
        e->bActive = false;
        (void)xEl15ProfSave(&g_sProf, u8Slot, &sP);
        vPersistProfileToast();
        return;
    }

    _Static_assert(EDIT_OVP == 0 && EDIT_DCR_I2 < EDIT_TRAN_A &&
                   EDIT_TRAN_PW < EDIT_LIST_CNT && EDIT_LIST_DWELL < EDIT_PROF_CC,
                   "EDIT_* enum range order violated");
    static float *const k_apfFloat[EDIT_TRAN_PW - EDIT_OVP + 1U] = {
        [EDIT_OVP       - EDIT_OVP] = &g_sCtrl.sSafety.sCfg.fOvp_V,
        [EDIT_OCP       - EDIT_OVP] = &g_sCtrl.sSafety.sCfg.fOcp_A,
        [EDIT_OPP       - EDIT_OVP] = &g_sCtrl.sSafety.sCfg.fOpp_W,
        [EDIT_OTP       - EDIT_OVP] = &g_sCtrl.sSafety.sCfg.fOtp_degC,
        [EDIT_UVP       - EDIT_OVP] = &g_sCtrl.sSafety.sCfg.fUvp_V,
        [EDIT_SET_CC    - EDIT_OVP] = &g_sCtrl.fCurr_A,
        [EDIT_SET_CV    - EDIT_OVP] = &g_sCtrl.fVolt_V,
        [EDIT_SET_CR    - EDIT_OVP] = &g_sCtrl.fRes_Ohm,
        [EDIT_SET_CP    - EDIT_OVP] = &g_sCtrl.fPow_W,
        [EDIT_BATT_I    - EDIT_OVP] = &g_sCtrl.fBatt_A,
        [EDIT_BATT_CUT  - EDIT_OVP] = &g_sCtrl.fBattCutoff_V,
        [EDIT_DCR_I1    - EDIT_OVP] = &g_sCtrl.fDcrI1_A,
        [EDIT_DCR_I2    - EDIT_OVP] = &g_sCtrl.fDcrI2_A,
        [EDIT_TRAN_A    - EDIT_OVP] = &g_sCtrl.sTran.fLevelA_A,
        [EDIT_TRAN_B    - EDIT_OVP] = &g_sCtrl.sTran.fLevelB_A,
        [EDIT_TRAN_FREQ - EDIT_OVP] = &g_sCtrl.sTran.fFreq_Hz,
        [EDIT_TRAN_DUTY - EDIT_OVP] = &g_sCtrl.sTran.fDuty_pct,
        [EDIT_TRAN_PW   - EDIT_OVP] = &g_sCtrl.sTran.fPwidth_s,
    };
    if (e->u8TargetId <= EDIT_TRAN_PW) {
        *k_apfFloat[e->u8TargetId - EDIT_OVP] = fVal;
        if (e->u8TargetId == EDIT_UVP) g_sCtrl.sSafety.sCfg.bUvpEnabled = (fVal > 0.0f);
    } else if (e->u8TargetId == EDIT_LIST_CNT) {
        g_sCtrl.sList.u8Count = (uint8_t)e->i32Val;
    } else if (e->u8TargetId == EDIT_LIST_REP) {
        g_sCtrl.sList.u16Repeat = (uint16_t)e->i32Val;
    } else if (e->u8TargetId == EDIT_TIMER_S) {
        g_sCtrl.u32TimerDur_ms = (uint32_t)e->i32Val * 1000UL;
    } else if (e->u8TargetId == EDIT_LIST_DWELL) {
        uint8_t u8S = g_sUi.u8SubAction % ((g_sCtrl.sList.u8Count > 0U) ? g_sCtrl.sList.u8Count : 1U);
        g_sCtrl.sList.asSteps[u8S].u32Dwell_ms = (uint32_t)e->i32Val * 10UL;
    }
    e->bActive = false;
    // EDIT_TIMER_S is strictly volatile (P1 safety); TRAN & LIST edits persist to /cfg/seq.bin
    if (e->u8TargetId == EDIT_TIMER_S) {
        vShowToast("Applied (RAM)", true);
    } else if (e->u8TargetId >= EDIT_TRAN_A) {
        vPersistSeqToast();
    } else {
        vPersistSettingsToast();
    }
}

static __attribute__((noinline)) void vHandleNumEditKey(uint8_t u8Key)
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
        vCommitNumEdit();
    } else if (u8Key == (uint8_t)el15KEY_BACK) {
        e->bActive = false;
        vShowToast("Edit cancelled", false);
    } else if (u8Key == (uint8_t)el15KEY_HOME) {
        e->bActive = false;
        vNavGoHome();
    }
}

// ###################################### UNIFIED KEY ROUTING ####################################

// E6: Sync active UI operating screen to g_sCtrl.opmode (u8Act: 0=poll, 1=init, 2=force switch)
static __attribute__((noinline)) void vSyncUiToCtrlMode(uint8_t u8Act)
{
    static el15_opmode_e s_ePrevOpMode;
    static el15_func_e   s_ePrevFunc;
    if (u8Act == 1U) {
        s_ePrevOpMode = g_sCtrl.eOpMode;
        s_ePrevFunc   = g_sCtrl.eFunc;
        return;
    }
    if (u8Act == 0U && g_sCtrl.eOpMode == s_ePrevOpMode && g_sCtrl.eFunc == s_ePrevFunc) return;
    s_ePrevOpMode = g_sCtrl.eOpMode;
    s_ePrevFunc   = g_sCtrl.eFunc;

    static const uint8_t k_au8OpToScr[5] = {
        el15SCR_LOAD, el15SCR_BATT, el15SCR_DCR, el15SCR_TRAN, el15SCR_LIST
    };
    const uint32_t u32OpMask = (1UL << el15SCR_MAIN) | (1UL << el15SCR_LOAD) | (1UL << el15SCR_BATT) |
                               (1UL << el15SCR_DCR)  | (1UL << el15SCR_TRAN) | (1UL << el15SCR_LIST);
    uint8_t u8Om = (uint8_t)g_sCtrl.eOpMode;
    el15_screen_e eTarget = (u8Om < 5U) ? (el15_screen_e)k_au8OpToScr[u8Om] : el15SCR_LOAD;
    g_eActiveOpScreen = eTarget;
    el15_screen_e eCur = g_sUi.eScreen;
    if (u8Act == 2U || (((u32OpMask >> (uint8_t)eCur) & 1UL) != 0UL &&
        !g_sUi.sEdit.bActive && !g_sUi.sTextEdit.bActive &&
        !g_sUi.sInline.bActive && g_sUi.u8HelpPage == 0U && eCur != eTarget)) {
        g_u8NavDepth  = 0U;
        g_sUi.eScreen = eTarget;
        g_sUi.u8Focus = (eTarget == el15SCR_DCR) ? 2U : 0U;
        if (eTarget == el15SCR_LIST) g_sUi.u8SubAction = 0U;
        g_bUiDirty = true;
    }
}

static void vActivateProfileSlot(uint8_t u8Slot)
{
    if (xEl15ProfSelect(&g_sProf, u8Slot, &g_sCtrl) != 0) {
        vShowToast("Empty profile slot", false);
        return;
    }
    (void)bPersistProfiles();
    vSyncUiToCtrlMode(2U);
    vShowToast("Profile loaded", true);
}

static __attribute__((noinline)) void vSaveCurrentToProfileSlot(uint8_t u8Slot, const char *pcName)
{
    el15_profile_t sP;
    vEl15ProfFromCtrl(&sP, &g_sCtrl, pcName, u8Slot);
    if (xEl15ProfSave(&g_sProf, u8Slot, &sP) == 0) {
        vPersistProfileToast();
    }
}

// Approved profile name charset: space, A-Z, 0-9, and special symbols
static const char k_acNameChars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-_=~*%!#'.[]{}|\\/<>";
static char g_acTextEditTitle[24];

static void vOpenProfileNameEdit(uint8_t u8Slot)
{
    el15_text_edit_t *t = &g_sUi.sTextEdit;
    memset(t, 0, sizeof(*t));
    snprintf(g_acTextEditTitle, sizeof(g_acTextEditTitle), "Profile P%u Name", (unsigned)u8Slot);
    t->bActive     = true;
    t->pcTitle     = g_acTextEditTitle;
    t->u8Len       = el15TEXT_EDIT_MAX;
    t->u8CursorPos = 0U;
    t->u8SlotIdx   = u8Slot;
    memset(t->acText, ' ', el15TEXT_EDIT_MAX);
    t->acText[el15TEXT_EDIT_MAX] = '\0';

    char acSrc[el15PROF_NAME_MAX];
    if (u8Slot < el15PROF_MAX && g_sProf.asProf[u8Slot].u8Valid && g_sProf.asProf[u8Slot].acName[0]) {
        strncpy(acSrc, g_sProf.asProf[u8Slot].acName, sizeof(acSrc) - 1U);
        acSrc[sizeof(acSrc) - 1U] = '\0';
    } else {
        snprintf(acSrc, sizeof(acSrc), "PROF P%u", (unsigned)u8Slot);
    }
    for (uint8_t i = 0U; i < el15TEXT_EDIT_MAX && acSrc[i]; i++) {
        char ch = acSrc[i];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        if (strchr(k_acNameChars, ch)) t->acText[i] = ch;
    }
}

static __attribute__((noinline)) void vHandleTextEditKey(uint8_t u8Key)
{
    el15_text_edit_t *t = &g_sUi.sTextEdit;
    size_t xN = sizeof(k_acNameChars) - 1U;
    if (u8Key == (uint8_t)el15KEY_LEFT) {
        if (t->u8CursorPos > 0U) t->u8CursorPos--;
    } else if (u8Key == (uint8_t)el15KEY_RIGHT) {
        if (t->u8CursorPos + 1U < t->u8Len) t->u8CursorPos++;
    } else if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_DOWN) {
        const char *p = strchr(k_acNameChars, t->acText[t->u8CursorPos]);
        size_t xIdx = p ? (size_t)(p - k_acNameChars) : 0U;
        if (u8Key == (uint8_t)el15KEY_UP) xIdx = (xIdx + 1U) % xN;
        else                              xIdx = (xIdx + xN - 1U) % xN;
        t->acText[t->u8CursorPos] = k_acNameChars[xIdx];
    } else if (u8Key == (uint8_t)el15KEY_OK) {
        char acTrim[el15TEXT_EDIT_MAX + 1U];
        memcpy(acTrim, t->acText, el15TEXT_EDIT_MAX);
        acTrim[el15TEXT_EDIT_MAX] = '\0';
        int iEnd = (int)el15TEXT_EDIT_MAX - 1;
        while (iEnd >= 0 && acTrim[iEnd] == ' ') acTrim[iEnd--] = '\0';
        t->bActive = false;
        if (t->u8SlotIdx < el15PROF_MAX && g_sProf.asProf[t->u8SlotIdx].u8Valid) {
            el15_profile_t sP = g_sProf.asProf[t->u8SlotIdx];
            memset(sP.acName, 0, sizeof(sP.acName));
            if (acTrim[0]) strncpy(sP.acName, acTrim, el15PROF_NAME_MAX - 1U);
            else           snprintf(sP.acName, sizeof(sP.acName), "PROF P%u", (unsigned)t->u8SlotIdx);
            (void)xEl15ProfSave(&g_sProf, t->u8SlotIdx, &sP);
            vPersistProfileToast();
        } else {
            vSaveCurrentToProfileSlot(t->u8SlotIdx, acTrim);
        }
    } else if (u8Key == (uint8_t)el15KEY_BACK) {
        t->bActive = false;
        vShowToast("Save cancelled", false);
    } else if (u8Key == (uint8_t)el15KEY_HOME) {
        t->bActive = false;
        vNavGoHome();
    }
}

// ###################################### UNIFIED INLINE STEPPER (E5) ############################

typedef struct {
    uint8_t  u8Screen;
    uint8_t  u8Row;
    uint8_t  u8Min;
    uint8_t  u8MaxWrap; // bit 7 = wrap, bits 0..6 = max
    uint8_t *pu8Var;    // Direct 1-byte target, or NULL for Saver / Profile
} el15_inline_spec_t;

_Static_assert(sizeof(bool) == 1U, "bool must be 1 byte for inline stepper table");

static const el15_inline_spec_t k_asInlineSpec[10] = {
    { el15SCR_SYSTEM,    0U, 1U, 10U,        &g_sDisp.u8ActiveLvl              }, // 0: Brightness
    { el15SCR_SYSTEM,    1U, 0U, 10U,        &g_sDisp.u8DimLvl                 }, // 1: Dim Level
    { el15SCR_SYSTEM,    2U, 0U,  4U | 0x80U, NULL                             }, // 2: Saver
    { el15SCR_SYSTEM,    3U, 0U,  4U,        &g_sCtrl.u8BuzzerLvl             }, // 3: Buzzer
    { el15SCR_SYSTEM,    4U, 0U,  8U | 0x80U, &g_sCtrl.u8BootMode               }, // 4: Boot Mode
    { el15SCR_COMM,      1U, 0U,  1U | 0x80U, (uint8_t *)&g_sCtrl.bBtEnabled   }, // 5: Bluetooth
    { el15SCR_COMM,      4U, 0U,  1U | 0x80U, (uint8_t *)&g_sCtrl.bBtFailsafeOff }, // 6: Failsafe
    { el15SCR_COMM,      5U, 0U,  1U | 0x80U, (uint8_t *)&g_sCtrl.bRemoteSense }, // 7: Sense
    { el15SCR_PROF_EDIT, 1U, 0U,  5U | 0x80U, NULL                             }, // 8: Prof Mode
    { el15SCR_PROF_EDIT, 8U, 0U,  1U | 0x80U, NULL                             }, // 9: Prof Sense
};

static const uint8_t k_au8SaverMin[5] = { 0U, 1U, 5U, 10U, 30U };

static __attribute__((noinline)) bool bHandleInlineKey(uint8_t u8Key)
{
    if (g_sUi.eScreen == el15SCR_LIST) return false;
    if (g_sUi.sInline.bActive) {
        if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_DOWN) {
            g_sUi.sInline.bActive = false;
            return false;
        }
        if (u8Key == (uint8_t)el15KEY_BACK) {
            g_sUi.sInline.bActive = false;
            vShowToast("Edit cancelled", false);
            return true;
        }
    }
    if (u8Key != (uint8_t)el15KEY_LEFT && u8Key != (uint8_t)el15KEY_RIGHT &&
        u8Key != (uint8_t)el15KEY_OK) {
        return false;
    }

    el15_screen_e eScr = g_sUi.eScreen;
    uint8_t u8Row = (eScr == el15SCR_PROF_EDIT) ? (g_sUi.u8Focus % 9U) : (g_sUi.u8Focus % 6U);
    int8_t i8Idx = -1;
    for (uint8_t i = 0U; i < 10U; i++) {
        if (k_asInlineSpec[i].u8Screen == (uint8_t)eScr && k_asInlineSpec[i].u8Row == u8Row) {
            i8Idx = (int8_t)i;
            break;
        }
    }
    if (i8Idx < 0) return false;
    const el15_inline_spec_t *sp = &k_asInlineSpec[(uint8_t)i8Idx];
    uint8_t u8Slot = g_sUi.u8SubAction % el15PROF_MAX;

    if (u8Key != (uint8_t)el15KEY_OK) {
        int32_t i32V = 0;
        if (g_sUi.sInline.bActive && g_sUi.sInline.u8Row == u8Row) {
            i32V = g_sUi.sInline.i32Draft;
        } else if (sp->pu8Var) {
            i32V = (int32_t)*sp->pu8Var;
        } else if (i8Idx == 2) {
            uint32_t u32Cur = g_sDisp.u32SleepDelay_ms / 60000U;
            for (uint8_t i = 0U; i < 5U; i++) { if ((uint32_t)k_au8SaverMin[i] == u32Cur) i32V = (int32_t)i; }
        } else {
            const el15_profile_t *psP = &g_sProf.asProf[u8Slot];
            i32V = (i8Idx == 8)
                ? ((psP->eOpMode == EL15_OPMODE_BATT) ? 4 :
                   (psP->eOpMode == EL15_OPMODE_DCR)  ? 5 : (int32_t)((uint8_t)psP->eFunc & 3U))
                : (psP->u8Sense4W ? 1 : 0);
        }
        int32_t i32Min = (int32_t)sp->u8Min;
        int32_t i32Max = (int32_t)(sp->u8MaxWrap & 0x7FU);
        i32V += (u8Key == (uint8_t)el15KEY_RIGHT) ? 1 : -1;
        if (i32V < i32Min)      i32V = (sp->u8MaxWrap & 0x80U) ? i32Max : i32Min;
        else if (i32V > i32Max) i32V = (sp->u8MaxWrap & 0x80U) ? i32Min : i32Max;

        g_sUi.sInline.bActive  = true;
        g_sUi.sInline.u8Row    = u8Row;
        g_sUi.sInline.i32Draft = i32V;
        if (i8Idx == 0) {
            vEl15BspBacklightDuty_pct((uint8_t)(i32V * 9 + 10));
        } else if (i8Idx == 3) {
            if (i32V > 0) { vBeepStartLvl((uint8_t)i32V, 35U); }
            else          { vEl15BspBuzzerSet(0U); g_bBeepActive = false; }
        }
        return true;
    }

    if (!g_sUi.sInline.bActive || g_sUi.sInline.u8Row != u8Row) {
        vShowToast("Use ◀▶ to step, OK to save", false);
        return true;
    }
    int32_t i32V = g_sUi.sInline.i32Draft;
    g_sUi.sInline.bActive = false;
    if (sp->pu8Var) {
        *sp->pu8Var = (uint8_t)i32V;
        vPersistSettingsToast();
    } else if (i8Idx == 2) {
        uint32_t u32M = (uint32_t)k_au8SaverMin[(uint8_t)i32V % 5U];
        g_sDisp.u32SleepDelay_ms = u32M * 60000U;
        g_sDisp.u32DimDelay_ms   = (u32M == 0U) ? 0U : (u32M * 30000U);
        vPersistSettingsToast();
    } else {
        el15_profile_t sP = g_sProf.asProf[u8Slot];
        if (i8Idx == 8) {
            uint8_t u8M = (uint8_t)i32V;
            sP.eOpMode = (u8M == 4U) ? EL15_OPMODE_BATT : (u8M == 5U) ? EL15_OPMODE_DCR : EL15_OPMODE_FIXED;
            sP.eFunc   = (u8M < 4U) ? (el15_func_e)u8M : EL15_FUNC_CURR;
        } else {
            sP.u8Sense4W = (uint8_t)(i32V != 0);
        }
        (void)xEl15ProfSave(&g_sProf, u8Slot, &sP);
        vPersistProfileToast();
    }
    return true;
}

// Shared list/grid focus navigation (u8Cols: 0 = 1D all-arrows, 1 = vertical list, >1 = 2D grid)
static __attribute__((noinline)) bool bStepFocus(uint8_t u8Key, uint8_t u8N, uint8_t u8Cols)
{
    uint8_t u8F = g_sUi.u8Focus % u8N;
    uint8_t u8D = 0U;
    if (u8Cols == 0U) {
        if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_LEFT)        u8D = (uint8_t)(u8N - 1U);
        else if (u8Key == (uint8_t)el15KEY_DOWN || u8Key == (uint8_t)el15KEY_RIGHT) u8D = 1U;
    } else if (u8Cols == 1U) {
        if (u8Key == (uint8_t)el15KEY_UP)        u8D = (uint8_t)(u8N - 1U);
        else if (u8Key == (uint8_t)el15KEY_DOWN) u8D = 1U;
    } else {
        if (u8Key == (uint8_t)el15KEY_LEFT)       u8D = (uint8_t)(u8N - 1U);
        else if (u8Key == (uint8_t)el15KEY_RIGHT) u8D = 1U;
        else if (u8Key == (uint8_t)el15KEY_UP)    u8D = (uint8_t)(u8N - u8Cols);
        else if (u8Key == (uint8_t)el15KEY_DOWN)  u8D = u8Cols;
    }
    if (u8D == 0U) return false;
    g_sUi.u8Focus = (uint8_t)((u8F + u8D) % u8N);
    return true;
}

static __attribute__((noinline)) void vListClampStepLevel(el15_list_step_t *psS)
{
    if (!bEl15ListStepValidHw(psS->eFunc, psS->fLevel, psS->u32Dwell_ms)) {
        static const float k_afDef[4] = { 0.5f, 12.0f, 100.0f, 10.0f };
        psS->fLevel = k_afDef[(uint8_t)psS->eFunc & 3U];
    }
}

static __attribute__((noinline)) bool bListHasConflict(uint8_t u8Cnt)
{
    for (uint8_t k = 0U; k < u8Cnt; k++) {
        if (u8El15ListStepConflict(&g_sCtrl, k) != 0U) return true;
    }
    return false;
}

static __attribute__((noinline)) void vHandleLongPress(uint8_t u8Key)
{
    if (u8Key == (uint8_t)el15KEY_POWER) {
        g_sCtrl.bPanelLocked = !g_sCtrl.bPanelLocked;
        vShowToast(g_sCtrl.bPanelLocked ? "KEYPAD LOCKED - Hold ⏻ 1s" : "KEYPAD UNLOCKED",
                   !g_sCtrl.bPanelLocked);
    } else if (u8Key == (uint8_t)el15KEY_HOME && !g_sCtrl.bPanelLocked) {
        g_sUi.sInline.bActive = false;
        vEl15DispPwrSleepNow(&g_sDisp);
        vEl15BspBacklightDuty_pct(0U);
    } else if (u8Key == (uint8_t)el15KEY_GEAR && !g_sCtrl.bPanelLocked) {
        g_sUi.u8HelpPage = (g_sUi.u8HelpPage == 0U) ? 1U : 0U;
    } else if (u8Key == (uint8_t)el15KEY_OK && !g_sCtrl.bPanelLocked &&
               g_sUi.eScreen == el15SCR_LIST && !g_sUi.sEdit.bActive &&
               !g_sUi.sTextEdit.bActive && g_sUi.u8HelpPage == 0U) {
        uint8_t u8F = g_sUi.u8Focus % 7U;
        uint8_t u8Cnt = (g_sCtrl.sList.u8Count >= 1U && g_sCtrl.sList.u8Count <= EL15_LIST_MAX_STEPS)
                        ? g_sCtrl.sList.u8Count : 1U;
        if (u8F == 3U && !g_sCtrl.bLoadOn && !g_sUi.sInline.bActive) {
            el15_list_step_t *psS = &g_sCtrl.sList.asSteps[g_sUi.u8SubAction % u8Cnt];
            psS->eFunc = (el15_func_e)(((uint8_t)psS->eFunc + 1U) % 4U);
            vListClampStepLevel(psS);
            vPersistSeqToast();
            g_bUiDirty = true;
        } else if (u8F == 6U) {
            bool bBad = !g_sCtrl.sList.bRunning && bListHasConflict(u8Cnt);
            vNavPush(bBad ? el15SCR_PLOT : el15SCR_PROT, 0U);
            g_bUiDirty = true;
        }
    }
}

static __attribute__((noinline)) void vHandleKeyAction(uint8_t u8Key)
{
    g_sHwDiag.i8LastKey = (int8_t)u8Key;
    vBeepStart(20U);

    // P1 Safety: Power key ALWAYS forces load OFF if currently active
    if (u8Key == (uint8_t)el15KEY_POWER && g_sCtrl.bLoadOn) {
        vHwGateOff();
        vShowToast("LOAD OFF", false);
        return;
    }

    // Wake dimmed/sleeping screen and absorb the wake press (P1 safety)
    if (bEl15DispPwrWake(&g_sDisp, el15WAKE_KEY, g_u32Ms)) {
        return;
    }

    // Keypad lock blocks all short presses except Power emergency OFF (handled above)
    if (g_sCtrl.bPanelLocked) {
        vShowToast("KEYPAD LOCKED (Hold Power)", false);
        return;
    }

    // Latched fault modal takes priority over everything
    if (bEl15SafetyIsTripped(&g_sCtrl.sSafety)) {
        if (u8Key == (uint8_t)el15KEY_OK || u8Key == (uint8_t)el15KEY_BACK) {
            vEl15SafetyClear(&g_sCtrl.sSafety);
            vShowToast(!bEl15SafetyIsTripped(&g_sCtrl.sSafety) ? "Faults cleared" : "Fault still active!",
                       !bEl15SafetyIsTripped(&g_sCtrl.sSafety));
        }
        return;
    }

    if (u8Key == (uint8_t)el15KEY_POWER) {
        const char *pcConf = NULL;
        if (g_eActiveOpScreen == el15SCR_MAIN) {
            vHwGateOff();
            vShowToast("Select MODE first", false);
        } else if (g_eActiveOpScreen == el15SCR_DCR) {
            if (xEl15CtrlSetLoad(&g_sCtrl, true) == 0) {
                vShowToast("DCR pulsing...", true);
            } else {
                vHwGateOff();
                vShowToast("DCR BLOCKED (FAULT)", false);
            }
        } else if (bEl15CtrlHasLimitConflict(&g_sCtrl, &pcConf)) {
            vHwGateOff();
            vShowToast(pcConf ? pcConf : "SET > OxP LIMIT!", false);
        } else if (xEl15CtrlSetLoad(&g_sCtrl, true) == 0) {
            g_sUi.sInline.bActive = false;
            vShowToast("LOAD ON", true);
        } else {
            vHwGateOff();
            vShowToast("LOAD BLOCKED (FAULT)", false);
        }
        return;
    }

    if (g_sUi.u8HelpPage > 0U) {
        if (u8Key == (uint8_t)el15KEY_LEFT || u8Key == (uint8_t)el15KEY_RIGHT ||
            u8Key == (uint8_t)el15KEY_UP   || u8Key == (uint8_t)el15KEY_DOWN) {
            g_sUi.u8HelpPage = (g_sUi.u8HelpPage == 1U) ? 2U : 1U;
        } else if (g_sUi.u8HelpPage == 2U && u8Key == (uint8_t)el15KEY_OK) {
            g_sUi.u8HelpPage = 0U;
            vNavPush(el15SCR_SCPI_HELP, 0U);
        } else {
            g_sUi.u8HelpPage = 0U;
        }
        return;
    }

    if (g_sUi.sTextEdit.bActive) { vHandleTextEditKey(u8Key); return; }
    if (g_sUi.sEdit.bActive)     { vHandleNumEditKey(u8Key);  return; }

    // Global hard keys: Gear = MENU toggle (preserving nav stack), Home = Active Operating Screen
    if (u8Key == (uint8_t)el15KEY_GEAR) {
        if (g_sUi.eScreen == el15SCR_MENU) vNavPop(g_eActiveOpScreen);
        else                               vNavPush(el15SCR_MENU, 0U);
        return;
    }
    if (u8Key == (uint8_t)el15KEY_HOME) {
        vNavGoHome();
        return;
    }

    if (bHandleInlineKey(u8Key)) {
        return;
    }

    switch (g_sUi.eScreen) {
    case el15SCR_MAIN: {
        uint8_t u8F = g_sUi.u8Focus % 2U;
        if (bStepFocus(u8Key, 2U, 1U)) break;
        if (u8F == 0U && (u8Key == (uint8_t)el15KEY_LEFT || u8Key == (uint8_t)el15KEY_RIGHT)) {
            g_sUi.u8SubAction = u8El15ProfStepValid(&g_sProf, g_sUi.u8SubAction,
                                                    (u8Key == (uint8_t)el15KEY_RIGHT) ? +1 : -1);
        } else if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8F == 0U) vActivateProfileSlot(g_sUi.u8SubAction % el15PROF_MAX);
            else           vNavPush(el15SCR_PROT, 0U);
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPush(el15SCR_MODE, 0U);
        }
        break;
    }

    case el15SCR_MENU: {
        uint8_t u8C = g_sUi.u8Focus % 8U;
        if (bStepFocus(u8Key, 8U, 4U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8C == 4U) {
                g_sCtrl.bRemoteSense = !g_sCtrl.bRemoteSense;
                (void)bPersistSettings();
                vShowToast(g_sCtrl.bRemoteSense ? "4-Wire Sense ON" : "2-Wire Sense ON", true);
            } else {
                static const uint8_t k_au8MenuScr[8] = {
                    el15SCR_MODE, el15SCR_PROT, el15SCR_PLOT, el15SCR_PROFILES,
                    el15SCR_MENU, el15SCR_COMM, el15SCR_SYSTEM, el15SCR_DIAG
                };
                if (u8C == 3U) g_sUi.u8SubAction = 0U;
                vNavPush((el15_screen_e)k_au8MenuScr[u8C], 0U);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(g_eActiveOpScreen);
        }
        break;
    }

    case el15SCR_MODE: {
        uint8_t u8C = g_sUi.u8Focus % 8U;
        if (bStepFocus(u8Key, 8U, 1U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            vHwGateOff(); // P1 safety: force load OFF on mode switch
            if (u8C < 4U) {
                vEl15CtrlSetFunc(&g_sCtrl, (el15_func_e)u8C);
            } else {
                static const uint8_t k_au8OpMode[4] = {
                    EL15_OPMODE_BATT, EL15_OPMODE_DCR, EL15_OPMODE_TRAN, EL15_OPMODE_LIST
                };
                vEl15CtrlSetOpMode(&g_sCtrl, (el15_opmode_e)k_au8OpMode[u8C - 4U]);
            }
            vSyncUiToCtrlMode(2U);
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_MAIN);
        }
        break;
    }

    case el15SCR_LIST: {
        uint8_t u8F   = g_sUi.u8Focus % 7U;
        uint8_t u8Cnt = (g_sCtrl.sList.u8Count >= 1U && g_sCtrl.sList.u8Count <= EL15_LIST_MAX_STEPS)
                        ? g_sCtrl.sList.u8Count : 1U;
        if (g_sUi.sInline.bActive && g_sUi.sInline.u8Row == 3U) {
            if (g_sCtrl.bLoadOn) {
                g_sUi.sInline.bActive = false;
                break;
            }
            uint8_t u8Cur  = (uint8_t)(g_sUi.sInline.i32Draft & 0x0F) % u8Cnt;
            uint8_t u8Func = (uint8_t)((g_sUi.sInline.i32Draft >> 4) & 0x03);
            if (u8Key == (uint8_t)el15KEY_LEFT || u8Key == (uint8_t)el15KEY_RIGHT) {
                uint8_t u8Next = (u8Key == (uint8_t)el15KEY_RIGHT)
                                 ? (uint8_t)((u8Cur + 1U) % u8Cnt)
                                 : (uint8_t)((u8Cur + u8Cnt - 1U) % u8Cnt);
                uint8_t u8Nf = (uint8_t)g_sCtrl.sList.asSteps[u8Next].eFunc & 3U;
                g_sUi.sInline.i32Draft = (int32_t)(u8Next | (u8Nf << 4));
            } else if (u8Key == (uint8_t)el15KEY_UP || u8Key == (uint8_t)el15KEY_DOWN) {
                u8Func = (u8Key == (uint8_t)el15KEY_UP) ? (uint8_t)((u8Func + 1U) & 3U)
                                                        : (uint8_t)((u8Func + 3U) & 3U);
                g_sUi.sInline.i32Draft = (int32_t)(u8Cur | (u8Func << 4));
            } else if (u8Key == (uint8_t)el15KEY_OK) {
                g_sUi.u8SubAction     = u8Cur;
                g_sUi.sInline.bActive = false;
                el15_list_step_t *psS = &g_sCtrl.sList.asSteps[u8Cur];
                if (psS->eFunc != (el15_func_e)u8Func) {
                    psS->eFunc = (el15_func_e)u8Func;
                    vListClampStepLevel(psS);
                    vPersistSeqToast();
                }
            } else if (u8Key == (uint8_t)el15KEY_BACK) {
                g_sUi.sInline.bActive = false;
                vShowToast("Edit cancelled", false);
            }
            break;
        }
        // Compact 4x7 2D focus map for {LEFT, RIGHT, UP, DOWN} across cards 0..5 + hero box 6
        static const uint8_t k_au8ListNav[4][7] = {
            { 6U, 0U, 1U, 2U, 3U, 4U, 5U }, // LEFT
            { 1U, 2U, 3U, 4U, 5U, 6U, 0U }, // RIGHT
            { 6U, 6U, 6U, 0U, 1U, 2U, 5U }, // UP
            { 3U, 4U, 5U, 6U, 6U, 6U, 2U }, // DOWN
        };
        int8_t i8Dir = (u8Key == (uint8_t)el15KEY_LEFT)  ? 0 :
                       (u8Key == (uint8_t)el15KEY_RIGHT) ? 1 :
                       (u8Key == (uint8_t)el15KEY_UP)    ? 2 :
                       (u8Key == (uint8_t)el15KEY_DOWN)  ? 3 : -1;
        if (i8Dir >= 0) {
            g_sUi.u8Focus = k_au8ListNav[(uint8_t)i8Dir][u8F];
            break;
        }
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8F == 6U) {
                bool bBad = !g_sCtrl.sList.bRunning && bListHasConflict(u8Cnt);
                vNavPush(bBad ? el15SCR_PROT : el15SCR_PLOT, 0U);
            } else if (g_sCtrl.bLoadOn) {
                vShowToast("Stop load to edit", false);
            } else if (u8F == 0U) {
                vOpenNumEdit(EDIT_LIST_CNT, (float)u8Cnt, 0.0f);
            } else if (u8F == 1U) {
                vOpenNumEdit(EDIT_LIST_REP, (float)g_sCtrl.sList.u16Repeat, 0.0f);
            } else if (u8F == 2U) {
                vOpenNumEdit(EDIT_TIMER_S, (float)(g_sCtrl.u32TimerDur_ms / 1000UL), 0.0f);
            } else if (u8F == 3U) {
                uint8_t u8Sel = g_sUi.u8SubAction % u8Cnt;
                uint8_t u8Fn  = (uint8_t)g_sCtrl.sList.asSteps[u8Sel].eFunc & 3U;
                g_sUi.sInline.bActive  = true;
                g_sUi.sInline.u8Row    = 3U;
                g_sUi.sInline.i32Draft = (int32_t)(u8Sel | (u8Fn << 4));
            } else {
                const el15_list_step_t *psS = &g_sCtrl.sList.asSteps[g_sUi.u8SubAction % u8Cnt];
                if (u8F == 4U) {
                    vOpenFuncNumEdit(psS->eFunc, psS->fLevel);
                    g_sUi.sEdit.u8TargetId = EDIT_LIST_LVL;
                    g_sUi.sEdit.pcTitle    = "Step Level";
                } else {
                    vOpenNumEdit(EDIT_LIST_DWELL, 0.0f, 0.0f);
                    int32_t i32Cs = (int32_t)((psS->u32Dwell_ms + 5UL) / 10UL);
                    if (i32Cs < g_sUi.sEdit.i32Min) i32Cs = g_sUi.sEdit.i32Min;
                    if (i32Cs > g_sUi.sEdit.i32Max) i32Cs = g_sUi.sEdit.i32Max;
                    g_sUi.sEdit.i32Val = i32Cs;
                }
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPush(el15SCR_MODE, 7U);
        }
        break;
    }

    case el15SCR_TRAN: {
        uint8_t u8F = g_sUi.u8Focus % 6U;
        if (bStepFocus(u8Key, 6U, 3U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            el15_tran_mode_e eTm = g_sCtrl.sTran.eMode;
            if (u8F == 0U) {
                vHwGateOff();
                g_sCtrl.sTran.eMode = (el15_tran_mode_e)(((uint8_t)eTm + 1U) % 3U);
                vPersistSeqToast();
            } else if (u8F == 1U || u8F == 2U) {
                vOpenNumEdit((u8F == 1U) ? EDIT_TRAN_A : EDIT_TRAN_B,
                             (u8F == 1U) ? g_sCtrl.sTran.fLevelA_A : g_sCtrl.sTran.fLevelB_A,
                             g_sCtrl.sSafety.sCfg.fOcp_A);
            } else if (u8F == 3U && eTm != EL15_TRAN_TOGG) {
                vOpenNumEdit((eTm == EL15_TRAN_CONT) ? EDIT_TRAN_FREQ : EDIT_TRAN_PW,
                             (eTm == EL15_TRAN_CONT) ? g_sCtrl.sTran.fFreq_Hz : g_sCtrl.sTran.fPwidth_s, 0.0f);
            } else if (u8F == 4U && eTm == EL15_TRAN_CONT) {
                vOpenNumEdit(EDIT_TRAN_DUTY, g_sCtrl.sTran.fDuty_pct, 0.0f);
            } else if ((u8F == 3U && eTm == EL15_TRAN_TOGG) || (u8F == 4U && eTm == EL15_TRAN_PULS)) {
                bool bOk = bTranTrigCb(NULL);
                vShowToast(bOk ? "Triggered" : "Load ON first", bOk);
            } else {
                vNavPush((u8F == 4U) ? el15SCR_PROT : el15SCR_PLOT, 0U);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPush(el15SCR_MODE, 6U);
        }
        break;
    }

    case el15SCR_LOAD: {
        uint8_t u8F = g_sUi.u8Focus % 3U;
        if (bStepFocus(u8Key, 3U, 0U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8F == 0U) {
                float fCur = (g_sCtrl.eFunc == EL15_FUNC_CURR) ? g_sCtrl.fCurr_A :
                             (g_sCtrl.eFunc == EL15_FUNC_VOLT) ? g_sCtrl.fVolt_V :
                             (g_sCtrl.eFunc == EL15_FUNC_RES)  ? g_sCtrl.fRes_Ohm : g_sCtrl.fPow_W;
                vOpenFuncNumEdit(g_sCtrl.eFunc, fCur);
            } else {
                vNavPush((u8F == 1U) ? el15SCR_PLOT : el15SCR_PROT, 0U);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPush(el15SCR_MODE, (uint8_t)g_sCtrl.eFunc);
        }
        break;
    }

    case el15SCR_BATT: {
        uint8_t u8F = g_sUi.u8Focus % 4U;
        if (bStepFocus(u8Key, 4U, 0U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8F == 0U) {
                vOpenNumEdit(EDIT_BATT_I, (float)g_sCtrl.fBatt_A, (float)g_sCtrl.sSafety.sCfg.fOcp_A);
            } else if (u8F == 1U) {
                vOpenNumEdit(EDIT_BATT_CUT, (float)g_sCtrl.fBattCutoff_V, (float)g_sCtrl.sSafety.sCfg.fOvp_V);
            } else if (u8F == 2U) {
                vEl15CtrlResetCounters(&g_sCtrl);
                vShowToast("Ah/Wh counters reset", true);
            } else {
                vNavPush(el15SCR_PLOT, 0U);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPush(el15SCR_MODE, 4U);
        }
        break;
    }

    case el15SCR_DCR: {
        uint8_t u8F = g_sUi.u8Focus % 3U;
        if (bStepFocus(u8Key, 3U, 0U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8F <= 1U) {
                vOpenNumEdit((u8F == 0U) ? EDIT_DCR_I1 : EDIT_DCR_I2,
                             (u8F == 0U) ? (float)g_sCtrl.fDcrI1_A : (float)g_sCtrl.fDcrI2_A,
                             (float)g_sCtrl.sSafety.sCfg.fOcp_A);
            } else {
                bool bOk = (xEl15CtrlSetLoad(&g_sCtrl, true) == 0);
                vShowToast(bOk ? "DCR pulsing..." : "DCR BLOCKED (FAULT)", bOk);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPush(el15SCR_MODE, 5U);
        }
        break;
    }

    case el15SCR_PLOT: {
        el15_plot_key_e ePk = el15PKEY_BACK;
        uint8_t u8Step = 1U;
        if (u8Key == (uint8_t)el15KEY_UP)         { ePk = el15PKEY_UP; }
        else if (u8Key == (uint8_t)el15KEY_DOWN)  { ePk = el15PKEY_DOWN; }
        else if (u8Key == (uint8_t)el15KEY_OK)    { ePk = el15PKEY_OK; }
        else if (u8Key == (uint8_t)el15KEY_LEFT)  { ePk = el15PKEY_LEFT;  u8Step = 8U; }
        else if (u8Key == (uint8_t)el15KEY_RIGHT) { ePk = el15PKEY_RIGHT; u8Step = 8U; }
        if (!g_sPlot.bPaused && psEl15ScpiEnv()->bTraceFrozen &&
            (ePk == el15PKEY_OK || ePk == el15PKEY_LEFT)) {
            vShowToast("TRAC:FREEZE active", false);
            break;
        }
        if (eEl15PlotHandleKey(&g_sPlot, &g_sHist, ePk, u8Step) == el15PLOT_ACT_EXIT_SCREEN) {
            vNavPop(g_eActiveOpScreen);
        }
        break;
    }

    case el15SCR_PROT: {
        uint8_t u8C = g_sUi.u8Focus % 6U;
        if (bStepFocus(u8Key, 6U, 1U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8C < 5U) {
                static const float *const k_apfProt[5] = {
                    &g_sCtrl.sSafety.sCfg.fOvp_V, &g_sCtrl.sSafety.sCfg.fOcp_A,
                    &g_sCtrl.sSafety.sCfg.fOpp_W, &g_sCtrl.sSafety.sCfg.fOtp_degC,
                    &g_sCtrl.sSafety.sCfg.fUvp_V
                };
                vOpenNumEdit((uint8_t)(EDIT_OVP + u8C), *k_apfProt[u8C], 0.0f);
            } else {
                vEl15SafetyClear(&g_sCtrl.sSafety);
                bool bClr = !bEl15SafetyIsTripped(&g_sCtrl.sSafety);
                vShowToast(bClr ? "Faults cleared" : "Fault still active!", bClr);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_MENU);
        }
        break;
    }

    case el15SCR_PROFILES: {
        uint8_t u8C = g_sUi.u8Focus % el15PROF_MAX;
        if (bStepFocus(u8Key, el15PROF_MAX, 1U)) break;
        if (u8Key == (uint8_t)el15KEY_LEFT || u8Key == (uint8_t)el15KEY_RIGHT) {
            g_sUi.u8SubAction = (g_sUi.u8SubAction == 0U) ? 1U : 0U;
        } else if (u8Key == (uint8_t)el15KEY_OK) {
            if (g_sUi.u8SubAction == 0U) {
                vActivateProfileSlot(u8C);
            } else {
                // Direct profile editor: initialize slot if empty without disturbing live load
                if (!g_sProf.asProf[u8C].u8Valid) {
                    vSaveCurrentToProfileSlot(u8C, NULL);
                }
                vNavPush(el15SCR_PROF_EDIT, 0U);
                g_sUi.u8SubAction = u8C;
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_MENU);
        }
        break;
    }

    case el15SCR_PROF_EDIT: {
        uint8_t u8Slot = g_sUi.u8SubAction % el15PROF_MAX;
        uint8_t u8F    = g_sUi.u8Focus % 9U;
        el15_profile_t sP = g_sProf.asProf[u8Slot];
        if (bStepFocus(u8Key, 9U, 1U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            float fPOvp = (float)sP.u32Ovp_mV * 1e-3f;
            float fPOcp = (float)sP.u32Ocp_mA * 1e-3f;
            float fPOpp = (float)sP.u32Opp_mW * 1e-3f;
            if (u8F == 0U) {
                vOpenProfileNameEdit(u8Slot);
            } else if (u8F == 2U) {
                if (sP.eOpMode == EL15_OPMODE_BATT || (sP.eOpMode == EL15_OPMODE_FIXED && sP.eFunc == EL15_FUNC_CURR)) {
                    vOpenNumEdit(EDIT_PROF_CC, (float)sP.u32Set_mA * 1e-3f, fPOcp);
                } else if (sP.eOpMode == EL15_OPMODE_FIXED && sP.eFunc == EL15_FUNC_VOLT) {
                    vOpenNumEdit(EDIT_PROF_CV, (float)sP.u32Set_mV * 1e-3f, fPOvp);
                } else if (sP.eOpMode == EL15_OPMODE_FIXED && sP.eFunc == EL15_FUNC_RES) {
                    vOpenNumEdit(EDIT_PROF_CR, (float)sP.u32Set_mOhm * 1e-3f, 0.0f);
                } else if (sP.eOpMode == EL15_OPMODE_FIXED && sP.eFunc == EL15_FUNC_POW) {
                    vOpenNumEdit(EDIT_PROF_CP, (float)sP.u32Set_mW * 1e-3f, fPOpp);
                } else {
                    vShowToast("DCR uses I1/I2 on DCR screen", false);
                }
            } else if (u8F >= 3U && u8F <= 7U) {
                const float afV[5] = { (float)sP.u32BattCut_mV * 1e-3f, fPOvp, fPOcp, fPOpp, (float)sP.u16Otp_degC };
                vOpenNumEdit((uint8_t)(EDIT_PROF_CUT + (u8F - 3U)), afV[u8F - 3U], (u8F == 3U) ? fPOvp : 0.0f);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_PROFILES);
        }
        break;
    }

    case el15SCR_COMM: {
        if (bStepFocus(u8Key, 6U, 1U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            vShowToast("Read-only / SCPI config", false);
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_MENU);
        }
        break;
    }

    case el15SCR_SYSTEM: {
        uint8_t u8C = g_sUi.u8Focus % 7U;
        if (bStepFocus(u8Key, 7U, 1U)) break;
        if (u8Key == (uint8_t)el15KEY_OK && u8C == 5U) {
            if (g_sCtrl.bLoadOn) {
                vShowToast("Stop load to edit", false);
            } else {
                vOpenNumEdit(EDIT_TIMER_S, (float)(g_sCtrl.u32TimerDur_ms / 1000UL), 0.0f);
            }
        } else if (u8Key == (uint8_t)el15KEY_OK && u8C == 6U) {
            vEl15CtrlReset(&g_sCtrl);
            vEl15DispPwrInit(&g_sDisp, g_u32Ms);
            (void)bPersistSettings();
            vShowToast("Factory defaults restored", true);
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_MENU);
        }
        break;
    }

    case el15SCR_DIAG: {
        uint8_t u8F = g_sUi.u8Focus % 3U;
        if (bStepFocus(u8Key, 3U, 0U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            if (u8F == 0U) {
                g_sCtrl.bDiagUnlocked = !g_sCtrl.bDiagUnlocked;
                vShowToast(g_sCtrl.bDiagUnlocked ? "SYST:DIAG UNLOCKED" : "SYST:DIAG LOCKED",
                           !g_sCtrl.bDiagUnlocked);
            } else if (u8F == 1U) {
                vNavPush(el15SCR_SCPI_HELP, 0U);
            } else if (g_sCtrl.bDiagUnlocked) {
                g_sCtrl.bDfuRequested = true;
            } else {
                vShowToast("Unlock SYST:DIAG first", false);
            }
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(el15SCR_MENU);
        }
        break;
    }

    case el15SCR_SCPI_HELP: {
        uint8_t u8C = g_sUi.u8Focus % el15HELP_TOPIC_COUNT;
        if (bStepFocus(u8Key, 9U, 3U)) break;
        if (u8Key == (uint8_t)el15KEY_OK) {
            vNavPush(el15SCR_SCPI_TOPIC, 0U);
            g_sUi.u8SubAction = u8C;
        } else if (u8Key == (uint8_t)el15KEY_BACK) {
            vNavPop(g_eActiveOpScreen);
        }
        break;
    }

    case el15SCR_SCPI_TOPIC: {
        uint8_t u8Topic = g_sUi.u8SubAction % el15HELP_TOPIC_COUNT;
        uint8_t u8Total = u8El15HelpVisibleCount(u8Topic, g_sCtrl.bDiagUnlocked);
        uint8_t u8MaxTop = (u8Total > 7U) ? (uint8_t)(u8Total - 7U) : 0U;
        if (u8Key == (uint8_t)el15KEY_UP) {
            if (g_sUi.u8Focus > 0U) g_sUi.u8Focus--;
        } else if (u8Key == (uint8_t)el15KEY_DOWN) {
            if (g_sUi.u8Focus < u8MaxTop) g_sUi.u8Focus++;
        } else if (u8Key == (uint8_t)el15KEY_LEFT) {
            g_sUi.u8Focus = (g_sUi.u8Focus > 7U) ? (uint8_t)(g_sUi.u8Focus - 7U) : 0U;
        } else if (u8Key == (uint8_t)el15KEY_RIGHT) {
            uint8_t u8Next = (uint8_t)(g_sUi.u8Focus + 7U);
            g_sUi.u8Focus = (u8Next > u8MaxTop) ? u8MaxTop : u8Next;
        } else if (u8Key == (uint8_t)el15KEY_BACK || u8Key == (uint8_t)el15KEY_OK) {
            vNavPop(el15SCR_SCPI_HELP);
        }
        break;
    }

    case el15SCR_FAULT:
        break;
    }
}

static void vDiagInjectKey(uint8_t u8Code, void *pvUd)
{
    (void)pvUd;
    if (u8Code < (uint8_t)el15KEY_COUNT) {
        vHandleKeyAction(u8Code);
    } else if (u8Code >= 10U && (uint8_t)(u8Code - 10U) < (uint8_t)el15KEY_COUNT) {
        vHandleLongPress((uint8_t)(u8Code - 10U));
    }
    g_bUiDirty = true;
}

static void vDiagSetScreen(uint8_t u8Scr, void *pvUd)
{
    (void)pvUd;
    if (u8Scr > (uint8_t)el15SCR_LIST) return;
    (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_KEY, g_u32Ms);
    g_sUi.sEdit.bActive     = false;
    g_sUi.sTextEdit.bActive = false;
    g_sUi.sInline.bActive   = false;
    g_sUi.u8HelpPage        = 0U;
    g_sUi.pcToast           = NULL;
    g_u8NavDepth            = 0U;
    g_sUi.eScreen           = (el15_screen_e)u8Scr;
    g_sUi.u8Focus           = 0U;
    g_sUi.u8SubAction       = 0U;
    g_bUiDirty              = true;
}

static uint8_t u8AdcSettleForRate(uint16_t u16Rate_sps)
{
    // Discard early MUX-switch conversions (~1.5 ms RC settle on AIN1 divider before integrating)
    if (u16Rate_sps >= 2000U) return 3U; // 1.50 ms settle + 0.50 ms int = 2.00 ms/ch (250 Hz 2-ch)
    if (u16Rate_sps >= 1200U) return 2U; // 1.67 ms settle + 0.83 ms int = 2.50 ms/ch (200 Hz 2-ch)
    if (u16Rate_sps >= 350U)  return 1U; // 1.52..2.86 ms settle
    return 0U;                           // <= 180 SPS already >= 5.5 ms/conv
}

static bool bScreenIsStatic(el15_screen_e eScr)
{
    switch (eScr) {
    case el15SCR_MENU:
    case el15SCR_MODE:
    case el15SCR_PROT:
    case el15SCR_PROFILES:
    case el15SCR_PROF_EDIT:
    case el15SCR_COMM:
    case el15SCR_DIAG:
    case el15SCR_SCPI_HELP:
    case el15SCR_SCPI_TOPIC:
        return true;
    case el15SCR_SYSTEM:
        return !(g_sCtrl.bLoadOn && g_sCtrl.u32TimerDur_ms > 0U);
    default:
        return false;
    }
}

static __attribute__((noinline)) void vUpdateFanDuty(uint32_t u32Now_ms)
{
    const el15_scpi_env_t *psEnv = psEl15ScpiEnv();
    uint8_t u8FanTarget_pct = (psEnv && psEnv->i8FanPwmOverride >= 0)
                                  ? (uint8_t)psEnv->i8FanPwmOverride
                                  : (uint8_t)(g_sCtrl.sMeas.u8FanSpeed * 20U);
    // D-01 / #2: Un-overridable P1 thermal safety floor bypasses ECO ramp immediately
    bool bThermalFloor = (g_sCtrl.sMeas.fTemp_degC >= g_sCtrl.sSafety.sCfg.fOtp_degC - 10.0f) ||
                         ((g_sCtrl.sSafety.u16ActiveFaults & (EL15_FLT_NTC | EL15_FLT_OTP)) != 0U);
    static uint8_t  s_u8FanCur_pct      = 0U;
    static uint32_t s_u32LastFanRamp_ms = 0U;
    if (bThermalFloor || !g_sCtrl.bEcoEnabled || u8FanTarget_pct <= s_u8FanCur_pct ||
        s_u8FanCur_pct == 0U || (u32Now_ms - s_u32LastFanRamp_ms) >= 50U) {
        uint8_t u8Next_pct = u8El15FanSlewStep(s_u8FanCur_pct, u8FanTarget_pct,
                                               g_sCtrl.bEcoEnabled, bThermalFloor);
        if (u8Next_pct != s_u8FanCur_pct || (u32Now_ms - s_u32LastFanRamp_ms) >= 50U) {
            s_u32LastFanRamp_ms = u32Now_ms;
        }
        s_u8FanCur_pct = u8Next_pct;
    }
    vEl15BspFanDuty_pct(s_u8FanCur_pct);
}

static __attribute__((noinline)) void vOtaTryCommit(void)
{
    vEl15ScpiClearOtaCommitReq(); // A-16: clear request unconditionally before commit attempt
    vHwGateOff();
    vEl15BspFanDuty_pct(0U);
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
    if (u32OtaSz >= el15OTA_MIN_BYTES && u32OtaSz <= el15OTA_MAX_BYTES &&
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
        if (u32Got == u32OtaSz && u32El15Crc32(pu8Ram, u32OtaSz) == u32OtaCrc) {
            (void)xEl15FlashOtaCommitFromRam(pu8Ram, u32OtaSz);
        }
    }
    vEl15OtaAbort(&g_sOta);
    vEl15HistInit(&g_sHist);
    vEl15PlotInit(&g_sPlot, &g_sHistFreeze, el15PLOT_DEFAULT_COLS);
}

int main(void)
{
    // P1: Drive analog DAC/gate/PWM hard-OFF before clocks or peripherals initialize (A-26)
    vEl15BspEarlySafeOff();
    vHwGateOff();
    vEl15BspClockInit240MHz();
    vEl15BspIoInit();
    vEl15LcdXmcInit();
    vEl15BspBtInit();
    vEl15BspSpi4Bind(&g_sAdc);
    (void)eEl15AdcDetectAndInit(&g_sAdc, 1200U);

    g_sHwDiag.u32LcdId  = u32El15LcdXmcGetCachedId();
    g_sHwDiag.u8AdcType = (uint8_t)g_sAdc.eType;

    // Read-only load of unit's factory calibration from OEM NV sectors 501 (ADC) & 502 (DAC)
    (void)bEl15CalLoadOemSector(&g_sCal,
                                (const uint8_t *)(uintptr_t)el15CAL_OEM_SEC501_ADDR,
                                el15CAL_OEM_SEC501_LEN);
    (void)bEl15CalLoadOemDacSector(&g_sCal,
                                   (const uint8_t *)(uintptr_t)el15CAL_OEM_SEC502_ADDR,
                                   el15CAL_OEM_SEC502_LEN);

    vEl15CtrlInit(&g_sCtrl, vHwGateOff);

    // Read-only load of unit HW revision & factory serial from OEM sector 511 (0x080FF800)
    el15_unit_id_t sUnitId;
    bool bUidFromOem = bEl15CalLoadOemUnitId(&sUnitId,
                                             (const uint8_t *)(uintptr_t)el15CAL_OEM_SEC511_ADDR,
                                             el15CAL_OEM_SEC511_LEN);
    if (bUidFromOem) {
        g_sCtrl.u8HwRev10 = sUnitId.u8HwRev10;
        strncpy(g_sCtrl.acSerial, sUnitId.acSerial, sizeof(g_sCtrl.acSerial) - 1U);
        g_sCtrl.acSerial[sizeof(g_sCtrl.acSerial) - 1U] = '\0';
    } else {
        g_sCtrl.u8HwRev10 = (g_sAdc.eType == el15ADC_SC1641) ? 10U : 20U;
        uint32_t u32Uid0 = REG32(0x1FFFF7E8UL);
        uint32_t u32Uid1 = REG32(0x1FFFF7ECUL);
        uint32_t u32Uid2 = REG32(0x1FFFF7F0UL);
        snprintf(g_sCtrl.acSerial, sizeof(g_sCtrl.acSerial), "%04X%04X%04X",
                 (unsigned)(u32Uid0 & 0xFFFFU), (unsigned)(u32Uid1 & 0xFFFFU),
                 (unsigned)(u32Uid2 & 0xFFFFU));
    }
    g_sHwDiag.u8CalFlags = (uint8_t)((g_sCal.bLoadedFromOem ? 1U : 0U) |
                                     (g_sCal.bDacLoadedFromOem ? 2U : 0U) |
                                     (bUidFromOem ? 4U : 0U));

    snprintf(g_acIdn, sizeof(g_acIdn), "ALIENTEK,EL15-OPEN,%s,%s-HW%u.%u",
             g_sCtrl.acSerial, EL15_FW_VERSION,
             (unsigned)(g_sCtrl.u8HwRev10 / 10U), (unsigned)(g_sCtrl.u8HwRev10 % 10U));

    vEl15ProfInit(&g_sProf);
    vEl15DispPwrInit(&g_sDisp, 0U);
    el15_blkdev_t sNzwDev = { xNzwRd, xNzwWr, xNzwEr, NULL, el15FLASH_SECTOR_SZ, el15FLASH_LFS_SECTORS };
    if (xEl15StorageMount(&g_sStorage, &sNzwDev, true) == 0) {
        (void)xEl15StorageLoadProfiles(&g_sStorage, &g_sProf);
        vLoadSettingsFromFlash();
    }
    vEl15UiSetHwHealth(g_sHwDiag.u8AdcType, g_sStorage.bMounted);
    vApplyBootScreen();
    vEl15BspBacklightDuty_pct(u8El15DispPwrDuty_pct(&g_sDisp));

    vEl15OtaInit(&g_sOta, &g_sStorage);
    vEl15SessLogInit(&g_sSessLog);
    vEl15HistInit(&g_sHist);
    vEl15PlotInit(&g_sPlot, &g_sHistFreeze, el15PLOT_DEFAULT_COLS);
    vEl15AtkInit(&g_sAtk, &g_sCtrl, xBtWrite, NULL, g_sCtrl.u8HwRev10);
    xEl15ScpiInit(&g_sCtrl, g_acIdn);
    vEl15ScpiBindEnv(&g_sProf, &g_sDisp, &g_sHist);
    vEl15ScpiBindTraceFreeze(&g_sHistFreeze, &g_sPlot.bPaused);
    vEl15ScpiBindStorage(&g_sStorage, &g_sOta);
    vEl15ScpiBindDiag(&g_sHwDiag);
    vEl15ScpiBindKeyCb(vDiagInjectKey, NULL);
    vEl15ScpiBindScrCb(vDiagSetScreen, NULL);
    vEl15ScpiBindPersistCb(bPersistSettingsCb, NULL);
    vEl15ScpiBindTranTrigCb(bTranTrigCb, NULL);
    vEl15BspTranBindIsr(vTranTimerIsr);

    vEl15UiRenderFrame(&g_sUi, &g_sCtrl, &g_sProf, &g_sHist, &g_sDisp, g_au16Strip, vFlushLcdStrip, NULL);

    xEl15RxRingInit(&g_sUsbRing, g_au8UsbRx, sizeof(g_au8UsbRx));
    xEl15RxRingInit(&g_sBtRing,  g_au8BtRx,  sizeof(g_au8BtRx));
    vEl15BspBtBindRing(&g_sBtRing); // A-08: Enable interrupt-driven USART1 RX ring
    vScpiAsmInit(&g_sUsbAsm);
    vScpiAsmInit(&g_sBtAsm);

    // C-02 + P2: Enable USB D+ pull-up only after LittleFS mount, first LCD frame, and rings are ready
    vEl15UsbdCdcSetSerial(g_sCtrl.acSerial);
    vEl15UsbdCdcInit();

    memset(&g_sUsbCtx, 0, sizeof(g_sUsbCtx));
    g_sUsbCtx.pfWrite = xUsbWrite; g_sUsbCtx.Chan = 0;

    memset(&g_sBtCtx, 0, sizeof(g_sBtCtx));
    g_sBtCtx.pfWrite = xBtWrite; g_sBtCtx.Chan = 1;

    // 1 kHz SysTick at HCLK = 240 MHz; clear PRIMASK (DFU bootloader jumps with IRQs disabled!)
    SYST_RVR = (el15CLK_HCLK_HZ / 1000UL) - 1UL;
    SYST_CVR = 0U;
    SYST_CSR = 7U;
    __asm__ volatile("cpsie i" ::: "memory");

    vHwWdtInit();

    uint32_t u32LastCtrl_ms  = 0U;
    uint32_t u32LastUi_ms    = 0U;
    uint32_t u32LastDrdy_ms  = 0U;
    uint16_t u16KeyRawPrev   = 0U;
    uint16_t u16KeyStable    = 0U;
    uint8_t  u8KeyStableCnt  = 0U;
    uint32_t au32KeyDown_ms[el15KEY_COUNT] = {0};
    uint32_t au32KeyRep_ms[el15KEY_COUNT]  = {0};
    uint16_t u16LongFired    = 0U;
    uint8_t  u8AdcMuxCh      = 0U;
    uint8_t  u8AdcSettleLeft = u8AdcSettleForRate(g_sAdc.u16Rate_sps);
    bool     bBtEnabledHw    = true;
    bool     bBtConnPrev     = bEl15BspBtStatusPin();
    vSyncUiToCtrlMode(1U);
#if EL15_ENABLE_PERF
    COREDEBUG_DEMCR |= COREDEBUG_DEMCR_TRCENA;
    if ((DWT_CTRL & DWT_CTRL_NOCYCCNT) == 0UL) {
        DWT_CYCCNT = 0UL;
        DWT_CTRL  |= DWT_CTRL_CYCCNTENA;
    }
    vEl15PerfReset();
    uint32_t u32LoopPrevCyc   = DWT_CYCCNT;
    uint32_t u32UiFrameCycAcc = 0U;
#endif
    for (;;) {
#if EL15_ENABLE_PERF
        uint32_t u32LoopNowCyc = DWT_CYCCNT;
        vEl15PerfRecordSpan(el15PERF_LOOP_ITER, u32LoopPrevCyc, u32LoopNowCyc);
        u32LoopPrevCyc = u32LoopNowCyc;
#endif
        uint32_t u32Now_ms = g_u32Ms;
        vEl15UsbdCdcPoll();
        if (bEl15UsbdCdcTakeResetEvent()) {
            // A-09 + A-14 + D-07: Reset USB parser/lease & apply remote failsafe on USB reset/drop
            vEl15RxRingMarkReset(&g_sUsbRing);
            vEl15ScpiReleaseLockForChan(0U);
            if (g_sCtrl.bLoadOn && g_sCtrl.bBtFailsafeOff && g_sCtrl.bLoadStartedRemote) {
                vHwGateOff();
                vShowToast("USB drop - LOAD OFF", false);
                g_bUiDirty = true;
            }
        }
        uint8_t au8UsbTmp[64];
        uint32_t u32Got = u32El15UsbdCdcRead(au8UsbTmp, sizeof(au8UsbTmp));
        if (u32Got > 0U) {
            xEl15RxRingPush(&g_sUsbRing, au8UsbTmp, u32Got);
        }
        vPollChannel(&g_sUsbRing, &g_sUsbAsm, &g_sUsbCtx, NULL,    u32Now_ms);
        vPollChannel(&g_sBtRing,  &g_sBtAsm,  &g_sBtCtx,  &g_sAtk, u32Now_ms);
        vSyncUiToCtrlMode(0U);

        // Poll 24-bit SPI4 ADC on active-low PE3 DRDY with adaptive MUX-settling discard
        if (g_sAdc.eType != el15ADC_NONE && bEl15BspSpi4Drdy()) {
            int32_t i32Raw = i32El15AdcRead24(&g_sAdc);
            u32LastDrdy_ms = u32Now_ms;
            vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms); // A-04: real ADC DRDY heartbeat
            if (u8AdcSettleLeft > 0U) {
                u8AdcSettleLeft--;
            } else {
                if (u8AdcMuxCh == 0U) {
                    g_sHwDiag.i32AdcCh0 = i32Raw;
                    u8AdcMuxCh = 1U;
                } else if (u8AdcMuxCh == 1U) {
                    g_sHwDiag.i32AdcCh1 = i32Raw;
                    u8AdcMuxCh = bEl15BspGetBank2() ? 2U : 0U;
                } else {
                    g_sHwDiag.i32AdcCh2 = i32Raw;
                    u8AdcMuxCh = 0U;
                }
                (void)xEl15AdcSetMux(&g_sAdc, u8AdcMuxCh);
                u8AdcSettleLeft = u8AdcSettleForRate(g_sAdc.u16Rate_sps);
            }
        }

        if ((uint32_t)(u32Now_ms - u32LastCtrl_ms) >= 5U) { // Phase-locked 200 Hz control, keypad & history tick
            u32LastCtrl_ms += 5U;
            if ((uint32_t)(u32Now_ms - u32LastCtrl_ms) > 50U) {
                u32LastCtrl_ms = u32Now_ms; // Prevent runaway catch-up after Flash/OTA stall
            }

            // Debounced 9-button scan (20 ms stability) with long-press & D-pad auto-repeat
            const uint16_t u16LongMask = (uint16_t)((1U << el15KEY_POWER) | (1U << el15KEY_HOME) |
                                                    (1U << el15KEY_GEAR)  | (1U << el15KEY_OK));
            uint16_t u16KeyRaw = u16El15BspKeysSample();
            g_sHwDiag.u16KeyMask = u16KeyRaw;
            if (u16KeyRaw == u16KeyRawPrev) {
                if (u8KeyStableCnt < 4U) {
                    u8KeyStableCnt++;
                } else if (u16KeyRaw != u16KeyStable) {
                    uint16_t u16Rise = (uint16_t)(u16KeyRaw & (uint16_t)(~u16KeyStable));
                    uint16_t u16Fall = (uint16_t)(u16KeyStable & (uint16_t)(~u16KeyRaw));
                    u16KeyStable = u16KeyRaw;
                    for (uint8_t k = 0U; k < (uint8_t)el15KEY_COUNT; k++) {
                        uint16_t u16Bit = (uint16_t)(1U << k);
                        if (u16Rise & u16Bit) {
                            au32KeyDown_ms[k] = u32Now_ms;
                            au32KeyRep_ms[k]  = u32Now_ms + 450U;
                            u16LongFired &= (uint16_t)(~u16Bit);
                            if (k == (uint8_t)el15KEY_POWER) {
                                // P1 Safety: immediate emergency OFF on press if load is ON
                                if (g_sCtrl.bLoadOn) {
                                    u16LongFired |= u16Bit;
                                    vHandleKeyAction(k);
                                    g_bUiDirty = true;
                                }
                            } else if ((u16Bit & u16LongMask) == 0U) {
                                vHandleKeyAction(k);
                                g_bUiDirty = true;
                            }
                        } else if (u16Fall & u16Bit) {
                            if ((u16Bit & u16LongMask) != 0U && !(u16LongFired & u16Bit)) {
                                vHandleKeyAction(k);
                                g_bUiDirty = true;
                            }
                            u16LongFired &= (uint16_t)(~u16Bit);
                        }
                    }
                }
            } else {
                u16KeyRawPrev  = u16KeyRaw;
                u8KeyStableCnt = 0U;
            }

            // Hold handlers: >= 1000 ms long-press (Power=Lock, Home=Sleep, Gear=Help, OK=LIST func) & D-pad repeat
            for (uint8_t k = 0U; k < (uint8_t)el15KEY_COUNT; k++) {
                uint16_t u16Bit = (uint16_t)(1U << k);
                if (!(u16KeyStable & u16Bit)) continue;
                if ((u16Bit & u16LongMask) != 0U) {
                    if (!(u16LongFired & u16Bit) && (u32Now_ms - au32KeyDown_ms[k]) >= 1000U) {
                        u16LongFired |= u16Bit;
                        vHandleLongPress(k);
                        g_bUiDirty = true;
                    }
                } else if (k == (uint8_t)el15KEY_UP || k == (uint8_t)el15KEY_DOWN ||
                           k == (uint8_t)el15KEY_LEFT || k == (uint8_t)el15KEY_RIGHT) {
                    if ((int32_t)(u32Now_ms - au32KeyRep_ms[k]) >= 0) {
                        au32KeyRep_ms[k] = u32Now_ms + 120U;
                        vHandleKeyAction(k);
                        g_bUiDirty = true;
                    }
                }
            }

            // Apply live BT ON/OFF toggle or BT name programming (P1: force load OFF before AT delays)
            if (g_sCtrl.bBtEnabled != bBtEnabledHw) {
                vHwGateOff();
                bBtEnabledHw = g_sCtrl.bBtEnabled;
                WDT_CMD = WDT_CMD_RELOAD;
                vEl15BspBtSetEnable(bBtEnabledHw);
                WDT_CMD = WDT_CMD_RELOAD;
                u32Now_ms = g_u32Ms;
                u32LastDrdy_ms = u32Now_ms;
                vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms); // R2-04: refresh ADC stall guard after AT wait
            }
            if (g_sCtrl.bBleNameDirty && bBtEnabledHw) {
                vHwGateOff();
                g_sCtrl.bBleNameDirty = false;
                WDT_CMD = WDT_CMD_RELOAD;
                vEl15BspBtSetName(g_sCtrl.acBleName);
                WDT_CMD = WDT_CMD_RELOAD;
                u32Now_ms = g_u32Ms;
                u32LastDrdy_ms = u32Now_ms;
                vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms); // R2-04: refresh ADC stall guard after AT wait
            }
            bool bBtConnNow = bEl15BspBtStatusPin();
            g_sHwDiag.u8BtPb8 = bBtConnNow ? 1U : 0U;
            if (bBtConnPrev && !bBtConnNow) {
                // Guardrail #3: mask USART1 RX IRQ while marking ring reset
                vEl15BspBtIrqMask(true);
                vEl15RxRingMarkReset(&g_sBtRing);
                vEl15BspBtIrqMask(false);
                vEl15ScpiReleaseLockForChan(1U);
                // Guardrail #4: force Load OFF on BT drop only if load was remotely started
                if (g_sCtrl.bLoadOn && g_sCtrl.bBtFailsafeOff && g_sCtrl.bLoadStartedRemote) {
                    vHwGateOff();
                    vShowToast("BT drop - LOAD OFF", false);
                    g_bUiDirty = true;
                }
            }
            bBtConnPrev = bBtConnNow;

            uint32_t u32NtcSum = (uint32_t)u16El15BspAdc2Read() + (uint32_t)u16El15BspAdc2Read() +
                                 (uint32_t)u16El15BspAdc2Read() + (uint32_t)u16El15BspAdc2Read();
            g_sHwDiag.u16Adc2Raw = (uint16_t)(u32NtcSum >> 2);
            bool bNtcFault = false;
            float fTemp_c = fNtcTempFromAdc2(g_sHwDiag.u16Adc2Raw, &bNtcFault);

            // Live factory-calibrated voltmeter & dual-bank ammeter (v2_seg1:0x08009C2C)
            float fV = 0.0f;
            float fI = 0.0f;
            if (g_sAdc.eType != el15ADC_NONE) {
                const el15_cal_curve_t *psVCurve = g_sCtrl.bRemoteSense ? &g_sCal.sV4Wire : &g_sCal.sV2Wire;
                int32_t i32V  = (g_sHwDiag.i32AdcCh0 > 0) ? g_sHwDiag.i32AdcCh0 : 0;
                int32_t i32I1 = (g_sHwDiag.i32AdcCh1 > 0) ? g_sHwDiag.i32AdcCh1 : 0;
                int32_t i32I2 = (g_sHwDiag.i32AdcCh2 > 0) ? g_sHwDiag.i32AdcCh2 : 0;
                fV = fEl15CalEval(psVCurve, (float)i32V);
                fI = fEl15CalEval(&g_sCal.sIBank1, (float)i32I1);
                if (bEl15BspGetBank2()) {
                    float fI2 = fEl15CalEval(&g_sCal.sIBank2, (float)i32I2);
                    if (fI2 > 0.0f) fI += fI2;
                }
                if (fV < 0.0f) fV = 0.0f;
                if (fI < 0.0f || (!g_sCtrl.bLoadOn && fI < 0.002f)) fI = 0.0f;
            }
            // PB9 reverse-polarity guard + NTC open/short + external ADC DRDY stall guard
            bool bPolOk = bEl15BspPolarityOkPin();
            g_sHwDiag.u8PolPb9 = bPolOk ? 1U : 0U;
            uint16_t u16HwFlt = EL15_FLT_NONE;
            if (fV > 1.0f && !bPolOk) u16HwFlt |= EL15_FLT_REV;
            if (bNtcFault)            u16HwFlt |= EL15_FLT_NTC;
            if (g_sAdc.eType == el15ADC_NONE || (int32_t)(u32Now_ms - u32LastDrdy_ms) > 250) {
                u16HwFlt |= EL15_FLT_EXT_IC;
            }
            el15PERF_START(u32CtrlT0);
            (void)u16El15CtrlUpdateMeas(&g_sCtrl, fV, fI, fTemp_c, 0.005f, u16HwFlt);
            vActiveLoadRegulateTick(u32Now_ms, fV, fI);
            vEl15HistPush(&g_sHist, (int32_t)(fV * 10000.0f + 0.5f), (int32_t)(fI * 10000.0f + 0.5f));
            el15PERF_END(el15PERF_CTRL_200HZ, u32CtrlT0);

            if (g_sCtrl.bBattCutoffEvent || g_sCtrl.bTimerDoneEvent || g_sCtrl.bListDoneEvent) {
                const char *pcEv = g_sCtrl.bBattCutoffEvent ? "BATT cutoff reached"
                                 : (g_sCtrl.bListDoneEvent  ? "LIST complete" : "Timer complete");
                g_sCtrl.bBattCutoffEvent = false;
                g_sCtrl.bTimerDoneEvent  = false;
                g_sCtrl.bListDoneEvent   = false;
                (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_CYCLE_END, u32Now_ms);
                vBeepStart(120U);
                vShowToast(pcEv, true);
                g_bUiDirty = true;
            }

            vEl15BspSetRemoteSense(g_sCtrl.bRemoteSense);
            vEl15SafetyHbCtrl(&g_sCtrl.sSafety, u32Now_ms);
            // Guardrail #2: keep WDT alive in latched safe fault state if external ADC is absent/stalled
            if (g_sAdc.eType == el15ADC_NONE ||
                ((g_sCtrl.sSafety.u16LatchedFaults & EL15_FLT_EXT_IC) != 0U && !g_sCtrl.bLoadOn)) {
                vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms);
            }
            vEl15ScpiTick(u32Now_ms); // D-05: 5-minute SYST:DIAG auto-relock
            vEl15DispPwrTick(&g_sDisp, u32Now_ms);
            bool bTripped = bEl15SafetyIsTripped(&g_sCtrl.sSafety);
            if (bTripped) {
                (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_ALARM, u32Now_ms);
                if (!g_bFaultPrev) {
                    vHwGateOff(); // P1: guarantee hard-OFF before any Flash event write
                    vBeepStart(200U);
                    WDT_CMD = WDT_CMD_RELOAD;
                    (void)xEl15StorageAppendEvent(&g_sStorage, u32Now_ms, 0, g_sCtrl.sSafety.u16LatchedFaults);
                    WDT_CMD = WDT_CMD_RELOAD;
                    u32Now_ms = g_u32Ms;
                    u32LastDrdy_ms = u32Now_ms;
                    vEl15SafetyHbCtrl(&g_sCtrl.sSafety, u32Now_ms);
                    vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms); // R2-04: refresh ADC stall guard after Flash write
                    g_bUiDirty = true;
                }
            } else if (g_bFaultPrev) {
                g_bUiDirty = true;
            }
            g_bFaultPrev = bTripped;
            vBeepTick(u32Now_ms);
            uint8_t u8BlDuty = u8El15DispPwrDuty_pct(&g_sDisp);
            if (g_sUi.sInline.bActive && g_sUi.eScreen == el15SCR_SYSTEM &&
                g_sUi.sInline.u8Row == 0U && g_sDisp.eState == el15DISP_ACTIVE) {
                uint8_t u8Lvl = (uint8_t)g_sUi.sInline.i32Draft;
                if (u8Lvl >= 1U && u8Lvl <= 10U) u8BlDuty = (uint8_t)(u8Lvl * 9U + 10U);
            }
            vEl15BspBacklightDuty_pct(u8BlDuty);
            const el15_scpi_env_t *psEnv = psEl15ScpiEnv();
            if (psEnv && psEnv->u16AdcRate_sps != g_sAdc.u16Rate_sps && g_sAdc.eType != el15ADC_NONE) {
                (void)eEl15AdcDetectAndInit(&g_sAdc, psEnv->u16AdcRate_sps);
                u8AdcSettleLeft = u8AdcSettleForRate(g_sAdc.u16Rate_sps);
                u32Now_ms = g_u32Ms;
                u32LastDrdy_ms = u32Now_ms;
                vEl15SafetyHbCtrl(&g_sCtrl.sSafety, u32Now_ms);
                vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms); // R2-04: refresh ADC stall guard after re-init
            }
            vUpdateFanDuty(u32Now_ms);
        }

        // P4-RT-01: Non-blocking strip-sliced UI (1 strip per main() iteration) to keep 200 Hz control exact
        if (g_sDisp.eState == el15DISP_SLEEP) {
            g_sUiFrame.bActive = false;
            g_bUiDirty         = false;
#if EL15_ENABLE_PERF
            u32UiFrameCycAcc   = 0U;
#endif
        } else {
            bool bFaultPreempt = g_sUiFrame.bActive &&
                                 bEl15SafetyIsTripped(&g_sCtrl.sSafety) &&
                                 g_sUiFrame.eScr != el15SCR_FAULT;
            if (g_bUiDirty || bFaultPreempt) {
                g_bUiDirty   = false;
                u32LastUi_ms = u32Now_ms;
                if (g_sUi.pcToast && (int32_t)(u32Now_ms - g_u32ToastUntil_ms) >= 0) {
                    g_sUi.pcToast = NULL;
                }
                vEl15UiFrameBegin(&g_sUiFrame, &g_sUi, &g_sCtrl, &g_sHist, false);
#if EL15_ENABLE_PERF
                u32UiFrameCycAcc = 0U;
#endif
            } else if (!g_sUiFrame.bActive && (u32Now_ms - u32LastUi_ms) >= 100U) {
                u32LastUi_ms = u32Now_ms;
                bool bFull = false;
                if (g_sUi.pcToast && (int32_t)(u32Now_ms - g_u32ToastUntil_ms) >= 0) {
                    g_sUi.pcToast = NULL;
                    bFull = true;
                }
                bool bTopBarOnly = !bFull && !bEl15SafetyIsTripped(&g_sCtrl.sSafety) &&
                                   bScreenIsStatic(g_sUi.eScreen) && !g_sUi.sEdit.bActive &&
                                   !g_sUi.sTextEdit.bActive && g_sUi.u8HelpPage == 0U &&
                                   g_sUi.pcToast == NULL;
                vEl15UiFrameBegin(&g_sUiFrame, &g_sUi, &g_sCtrl, &g_sHist, bTopBarOnly);
#if EL15_ENABLE_PERF
                u32UiFrameCycAcc = 0U;
#endif
            }

            if (g_sUiFrame.bActive) {
                bool bTop = g_sUiFrame.bTopBarOnly;
#if EL15_ENABLE_PERF
                uint32_t u32StripT0 = DWT_CYCCNT;
#endif
                bool bMore = bEl15UiFrameStep(&g_sUiFrame, &g_sUi, &g_sCtrl, &g_sProf, &g_sHist,
                                              &g_sDisp, g_au16Strip, vFlushLcdStrip, NULL);
#if EL15_ENABLE_PERF
                u32UiFrameCycAcc += (uint32_t)(DWT_CYCCNT - u32StripT0);
                if (!bMore) {
                    vEl15PerfRecordSpan(bTop ? el15PERF_UI_TOPBAR : el15PERF_UI_FRAME, 0UL, u32UiFrameCycAcc);
                    u32UiFrameCycAcc = 0U;
                }
#else
                (void)bTop;
                (void)bMore;
#endif
            }
        }

        // G-07 / P3-1: RAM-only session capture outside 200 Hz hot path; P1-gated batch flush ONLY when load_on == false
        el15PERF_START(u32SessT0);
        vEl15SessLogTick(&g_sSessLog, &g_sCtrl, u32Now_ms);
        el15PERF_END(el15PERF_SESS_TICK, u32SessT0);
        if (g_sSessLog.bFlushPending && !g_sCtrl.bLoadOn) {
            WDT_CMD = WDT_CMD_RELOAD;
            (void)xEl15SessLogFlush(&g_sSessLog, &g_sCtrl, &g_sStorage);
            WDT_CMD = WDT_CMD_RELOAD;
            u32Now_ms = g_u32Ms;
            u32LastDrdy_ms = u32Now_ms;
            vEl15SafetyHbCtrl(&g_sCtrl.sSafety, u32Now_ms);
            vEl15SafetyHbSamp(&g_sCtrl.sSafety, u32Now_ms); // R2-04: refresh ADC stall guard after Flash flush
        }

        if (bEl15SafetyCanKickWdt(&g_sCtrl.sSafety, u32Now_ms)) {
            WDT_CMD = WDT_CMD_RELOAD;
        }

        if (psEl15ScpiEnv()->bOtaCommitReq && bEl15OtaCanCommit(&g_sOta, &g_sCtrl)) {
            vOtaTryCommit();
        }

        if (g_sCtrl.bDfuRequested) {
            vHwGateOff();
            SCB_AIRCR = 0x05FA0004UL;
            while (1) {}
        }

        // #2: Safe guarded WFI idle sleep (wakes on 1 kHz SysTick or USART1 BT RX IRQ)
        if (g_sCtrl.bEcoEnabled &&
            !g_sCtrl.bLoadOn &&
            !g_sUiFrame.bActive && !g_bUiDirty &&
            !g_sSessLog.bFlushPending &&
            g_sOta.eState == el15OTA_IDLE && !g_sStorage.bWebStaging &&
            bEl15UsbdCdcIdle() &&
            bEl15RxRingIdle(&g_sUsbRing) &&
            bEl15RxRingIdle(&g_sBtRing)) {
            __asm__ volatile("wfi");
        }
    }
}
