// SPDX-License-Identifier: AGPL-3.0-or-later
// bench_el15.c — Host CPU micro-benchmark harness (clang -O2, make bench)
// Note: Measures host CPU latency only; AT32F403A silicon DWT CYCCNT timing requires live hardware.
#define _POSIX_C_SOURCE 200809L
#include "el15_cal.h"
#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_help.h"
#include "el15_hist.h"
#include "el15_plot_ctrl.h"
#include "el15_profile.h"
#include "el15_scpi.h"
#include "el15_sess_log.h"
#include "el15_ui.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile uint64_t g_u64Sink = 0ULL;

static uint64_t u64Now_ns(void)
{
    struct timespec sTs;
    clock_gettime(CLOCK_MONOTONIC, &sTs);
    return (uint64_t)sTs.tv_sec * 1000000000ULL + (uint64_t)sTs.tv_nsec;
}

static void vDummyGateOff(void) { g_u64Sink++; }

static void vDummyFlush(int16_t i16Y, int16_t i16H, const uint16_t *pu16Px, void *pvUd)
{
    (void)pvUd;
    g_u64Sink += (uint64_t)(uint16_t)(i16Y + i16H) + pu16Px[0] + pu16Px[(size_t)i16H * el15LCD_W - 1U];
}

static int xDummyScpiWr(const void *pvData, int iLen, void *pvUd)
{
    (void)pvUd;
    if (pvData && iLen > 0) g_u64Sink += (uint64_t)iLen + ((const uint8_t *)pvData)[0];
    return iLen;
}

static void vPackOemKey(uint8_t *pu8Sec, size_t *pxOff, uint8_t u8Key, const float afVals[6])
{
    uint8_t au8Raw[24];
    memcpy(au8Raw, afVals, 24U);
    for (size_t xI = 0U; xI < 24U; xI++) {
        pu8Sec[(*pxOff)++] = u8Key;
        pu8Sec[(*pxOff)++] = au8Raw[xI];
    }
}

static void vInitSampleCal(el15_cal_t *psCal)
{
    uint8_t au8Sec501[el15CAL_OEM_SEC501_LEN];
    memset(au8Sec501, 0xFF, sizeof(au8Sec501));
    au8Sec501[0] = 0xAAU; au8Sec501[1] = 0xAAU;
    size_t xOff = 2U;
    const float afV2[6] = { 323323.6875f, 925236.8125f, 6459963.0f, 0.09992f, 4.997241f, 50.003223f };
    const float afV4[6] = { 323708.75f,   931444.1875f, 6521565.0f, 0.102336f, 4.997933f, 50.003819f };
    const float afI1[6] = { 487504.1875f, 1074019.25f,  7072776.0f, 0.12934f, 0.586061f, 5.257259f };
    const float afI2[6] = { 487855.8125f, 1074415.75f,  7073213.0f, 0.129309f, 0.586231f, 5.257518f };
    vPackOemKey(au8Sec501, &xOff, 1U, afV2);
    vPackOemKey(au8Sec501, &xOff, 3U, afV4);
    vPackOemKey(au8Sec501, &xOff, 5U, afI1);
    vPackOemKey(au8Sec501, &xOff, 6U, afI2);
    (void)bEl15CalLoadOemSector(psCal, au8Sec501, sizeof(au8Sec501));

    uint8_t au8Sec502[el15CAL_OEM_SEC502_LEN];
    memset(au8Sec502, 0xFF, sizeof(au8Sec502));
    au8Sec502[0] = 0xAAU; au8Sec502[1] = 0xAAU;
    const float afDac[13] = {
        -18.905603f,
        0.12934f, 5.257259f, 590.882935f,
        0.25861f, 10.514575f, 295.437805f,
        1.438737f, 54.987663f, 56.583767f,
        1.423321f, 54.443275f, 57.148296f
    };
    uint8_t au8Raw[52];
    memcpy(au8Raw, afDac, sizeof(au8Raw));
    for (size_t xI = 0U; xI < sizeof(au8Raw); xI++) {
        au8Sec502[2U + xI * 2U] = 9U;
        au8Sec502[3U + xI * 2U] = au8Raw[xI];
    }
    (void)bEl15CalLoadOemDacSector(psCal, au8Sec502, sizeof(au8Sec502));
}

static int xCmpDouble(const void *pvA, const void *pvB)
{
    double dA = *(const double *)pvA, dB = *(const double *)pvB;
    return (dA < dB) ? -1 : (dA > dB);
}

static void vReportBench(const char *pcName, const double *pdRuns, int iN)
{
    double adSorted[16];
    double dSum = 0.0;
    for (int iI = 0; iI < iN; iI++) { adSorted[iI] = pdRuns[iI]; dSum += pdRuns[iI]; }
    qsort(adSorted, (size_t)iN, sizeof(double), xCmpDouble);
    printf("  %-34s mean=%8.1f ns/op  median=%8.1f ns/op\n", pcName, dSum / iN, adSorted[iN / 2]);
}

int main(int iArgc, char **ppcArgv)
{
    const char *pcLabel = (iArgc > 1) ? ppcArgv[1] : "HEAD";

    static el15_ctrl_t       sCtrl;
    static el15_cal_t        sCal;
    static el15_hist_t       sHist, sFreeze;
    static el15_plot_ctrl_t  sPlot;
    static el15_prof_store_t sProf;
    static el15_disp_pwr_t   sDisp;
    static uint16_t          au16Strip[el15LCD_W * el15STRIP_H];

    vInitSampleCal(&sCal);
    vEl15CtrlInit(&sCtrl, vDummyGateOff);
    vEl15ProfInit(&sProf);
    vEl15DispPwrInit(&sDisp, 0U);
    vEl15HistInit(&sHist);
    vEl15PlotInit(&sPlot, &sFreeze, el15PLOT_DEFAULT_COLS);
    for (uint32_t u32I = 0U; u32I < 600U; u32I++) {
        vEl15HistPush(&sHist, 123450 + (int32_t)(u32I % 50U), 25000);
    }

    printf("=== HOST BENCHMARK [%s] (clang -O2, host CPU; silicon timing unverified) ===\n", pcLabel);
    const int iRuns = 5;
    double adRun_ns[5];

    // 1. Control & safety hot path: u16El15CtrlUpdateMeas (200,000 iters, load ON, CC)
    vEl15CtrlReset(&sCtrl);
    sCtrl.fCurr_A = 2.5f;
    xEl15CtrlSetLoad(&sCtrl, true);
    for (int iW = 0; iW < 2; iW++) {
        for (int iI = 0; iI < 50000; iI++) {
            g_u64Sink += u16El15CtrlUpdateMeas(&sCtrl, 12.345f, 2.500f, 42.3f, 0.005f, 0U);
        }
    }
    for (int iRun = 0; iRun < iRuns; iRun++) {
        vEl15CtrlReset(&sCtrl);
        sCtrl.fCurr_A = 2.5f;
        xEl15CtrlSetLoad(&sCtrl, true);
        uint64_t u64T0_ns = u64Now_ns();
        for (int iI = 0; iI < 200000; iI++) {
            g_u64Sink += u16El15CtrlUpdateMeas(&sCtrl, 12.345f, 2.500f, 42.3f, 0.005f, 0U);
        }
        uint64_t u64T1_ns = u64Now_ns();
        adRun_ns[iRun] = (double)(u64T1_ns - u64T0_ns) / 200000.0;
    }
    vReportBench("u16El15CtrlUpdateMeas (200k)", adRun_ns, iRuns);

    // 1b. Session log RAM producer tick (200,000 iters, load ON, outside 200 Hz hot path)
    static el15_sess_log_t sBenchLog;
    for (int iRun = 0; iRun < iRuns; iRun++) {
        vEl15SessLogInit(&sBenchLog);
        uint64_t u64T0_ns = u64Now_ns();
        for (uint32_t u32I = 0U; u32I < 200000U; u32I++) {
            vEl15SessLogTick(&sBenchLog, &sCtrl, u32I * 5U);
        }
        uint64_t u64T1_ns = u64Now_ns();
        g_u64Sink += sBenchLog.u16Count + sBenchLog.u32Period_ms;
        adRun_ns[iRun] = (double)(u64T1_ns - u64T0_ns) / 200000.0;
    }
    vReportBench("vEl15SessLogTick (200k)", adRun_ns, iRuns);

    // 2. Calibration & DAC loop (200,000 iters)
    for (int iRun = 0; iRun < iRuns; iRun++) {
        uint64_t u64T0_ns = u64Now_ns();
        for (int iI = 0; iI < 200000; iI++) {
            float fV_V = fEl15CalEval(&sCal.sV2Wire, 1500000.0f + (float)(iI & 1023));
            bool bBank2 = false;
            uint32_t u32Dac = u32El15CalCcDac(&sCal, 1.5f + (float)(iI & 63) * 0.05f, &bBank2);
            uint16_t u16Fine = 2000U;
            (void)bEl15CalTrimFine(2000U, 0.002f, sCal.sDac.fCc2Slope, sCal.sDac.fFineGain, &u16Fine);
            g_u64Sink += (uint64_t)u32Dac + u16Fine + (uint64_t)(fV_V > 0.0f);
        }
        uint64_t u64T1_ns = u64Now_ns();
        adRun_ns[iRun] = (double)(u64T1_ns - u64T0_ns) / 200000.0;
    }
    vReportBench("cal+CcDac+TrimFine (200k)", adRun_ns, iRuns);

    // 3. UI Rendering (1,000 frames each)
    el15_ui_state_t sUiLoad  = { el15SCR_LOAD, 0U, &sPlot, 0U, {0}, {0}, {0}, 0U, NULL, false };
    el15_ui_state_t sUiPlot  = { el15SCR_PLOT, 0U, &sPlot, 0U, {0}, {0}, {0}, 0U, NULL, false };
    el15_ui_state_t sUiHelp  = { el15SCR_MENU, 2U, &sPlot, 0U, {0}, {0}, {0}, 1U, NULL, false };
    el15_ui_state_t sUiTopic = { el15SCR_SCPI_TOPIC, 0U, &sPlot, 2U, {0}, {0}, {0}, 0U, NULL, false };

    const char *apcUiNames[5] = {
        "UI LOAD (1k frames)", "UI PLOT LIVE (1k frames)", "UI PLOT HOLD (1k frames)",
        "UI HELP overlay (1k frames)", "UI SCPI_TOPIC (1k frames)"
    };
    el15_ui_state_t *apsUiStates[5] = { &sUiLoad, &sUiPlot, &sUiPlot, &sUiHelp, &sUiTopic };
    for (int iS = 0; iS < 5; iS++) {
        if (iS == 1) sPlot.bPaused = false;
        if (iS == 2) (void)eEl15PlotHandleKey(&sPlot, &sHist, el15PKEY_OK, 1U);
        for (int iW = 0; iW < 50; iW++) {
            vEl15UiRenderFrame(apsUiStates[iS], &sCtrl, &sProf, &sHist, &sDisp, au16Strip, vDummyFlush, NULL);
        }
        for (int iRun = 0; iRun < iRuns; iRun++) {
            uint64_t u64T0_ns = u64Now_ns();
            for (int iI = 0; iI < 1000; iI++) {
                vEl15UiRenderFrame(apsUiStates[iS], &sCtrl, &sProf, &sHist, &sDisp, au16Strip, vDummyFlush, NULL);
            }
            uint64_t u64T1_ns = u64Now_ns();
            adRun_ns[iRun] = (double)(u64T1_ns - u64T0_ns) / 1000.0;
        }
        vReportBench(apcUiNames[iS], adRun_ns, iRuns);
    }

    // 4. SCPI dispatch & formatting (10,000 / 2,000 iters each)
    xEl15ScpiInit(&sCtrl, "ALIENTEK,EL15-OPEN,BENCH001,0.3.2-HW2.0");
    vEl15ScpiBindEnv(&sProf, &sDisp, &sHist);
    static scpi_t sScpiCtx;
    memset(&sScpiCtx, 0, sizeof(sScpiCtx));
    sScpiCtx.pfWrite = xDummyScpiWr;
    sScpiCtx.Chan    = 0;

    const char *apcCmds[4] = {
        "MEAS:VOLT?", "CURR 1.2345", "SYST:HELP? \"prot\",0", "SYST:HELP:JSON?"
    };
    const char *apcCNames[4] = {
        "SCPI MEAS:VOLT? (10k)", "SCPI CURR 1.2345 (10k)",
        "SCPI SYST:HELP? (10k)", "SCPI SYST:HELP:JSON? (2k)"
    };
    int aiCIters[4] = { 10000, 10000, 10000, 2000 };
    for (int iC = 0; iC < 4; iC++) {
        char acBuf[64];
        for (int iW = 0; iW < 100; iW++) {
            strncpy(acBuf, apcCmds[iC], sizeof(acBuf) - 1U); acBuf[sizeof(acBuf) - 1U] = '\0';
            vScpiExec(&sScpiCtx, acBuf);
        }
        for (int iRun = 0; iRun < iRuns; iRun++) {
            uint64_t u64T0_ns = u64Now_ns();
            for (int iI = 0; iI < aiCIters[iC]; iI++) {
                strncpy(acBuf, apcCmds[iC], sizeof(acBuf) - 1U); acBuf[sizeof(acBuf) - 1U] = '\0';
                vScpiExec(&sScpiCtx, acBuf);
            }
            uint64_t u64T1_ns = u64Now_ns();
            adRun_ns[iRun] = (double)(u64T1_ns - u64T0_ns) / (double)aiCIters[iC];
        }
        vReportBench(apcCNames[iC], adRun_ns, iRuns);
    }

    return (g_u64Sink == 0ULL) ? 1 : 0;
}
