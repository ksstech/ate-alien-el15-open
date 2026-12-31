// SPDX-License-Identifier: AGPL-3.0-or-later
// test_el15.c — Comprehensive host C unit & safety tests (ASan + UBSan)
#include "el15_adc_drv.h"
#include "el15_cal.h"
#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_gfx_strip.h"
#include "el15_help.h"
#include "el15_hist.h"
#include "el15_profile.h"
#include "el15_rx_ring.h"
#include "el15_atk_proto.h"
#include "el15_ota.h"
#include "el15_perf.h"
#include "el15_plot_ctrl.h"
#include "el15_scpi.h"
#include "el15_sess_log.h"
#include "el15_storage.h"
#include "el15_tran.h"
#include "el15_ui.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// G-04: Target freestanding libc functions compiled into host test binary (EL15_HOST_TEST_LIBC)
extern float fEl15TargetStrtof(const char *s, char **endptr);
extern int   iEl15TargetSnprintf(char *buf, size_t cap, const char *fmt, ...);

static int g_gate_off_calls = 0;
static el15_ctrl_t g_ctrl;
static char g_reply[16384];
static int g_reply_len = 0;

static void mock_gate_off(void)
{
    g_gate_off_calls++;
    g_ctrl.bLoadOn = false;
}

static int mock_write(const void *p, int n, void *ud)
{
    (void)ud;
    if (g_reply_len + n < (int)sizeof(g_reply)) {
        memcpy(g_reply + g_reply_len, p, (size_t)n);
        g_reply_len += n;
        g_reply[g_reply_len] = '\0';
    }
    return n;
}

static const char *exec_scpi_ch(int ch, const char *cmd)
{
    scpi_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.pfWrite = mock_write;
    ctx.Chan    = (uint8_t)ch;
    g_reply_len = 0;
    g_reply[0]  = '\0';
    char buf[512];
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    vScpiExec(&ctx, buf);
    while (g_reply_len > 0 && (g_reply[g_reply_len - 1] == '\n' || g_reply[g_reply_len - 1] == '\r')) {
        g_reply[--g_reply_len] = '\0';
    }
    return g_reply;
}

static const char *exec_scpi(const char *cmd) { return exec_scpi_ch(0, cmd); }

static void test_safety_all_faults(void)
{
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(!g_ctrl.bLoadOn);
    assert(g_gate_off_calls >= 1);

    // Health-gated WDT
    vEl15SafetyHbCtrl(&g_ctrl.sSafety, 100);
    vEl15SafetyHbSamp(&g_ctrl.sSafety, 100);
    assert(bEl15SafetyCanKickWdt(&g_ctrl.sSafety, 200));
    assert(!bEl15SafetyCanKickWdt(&g_ctrl.sSafety, 500));

    // OVP
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    assert(u16El15CtrlUpdateMeas(&g_ctrl, 65.0, 1.0, 30.0, 0.1, 0) & EL15_FLT_OVP);
    assert(!g_ctrl.bLoadOn && xEl15CtrlSetLoad(&g_ctrl, true) != 0);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.1, 0);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // OCP
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    assert(u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 13.0, 30.0, 0.1, 0) & EL15_FLT_OCP);
    assert(!g_ctrl.bLoadOn);
    u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // OPP
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    assert(u16El15CtrlUpdateMeas(&g_ctrl, 20.0, 8.0, 30.0, 0.1, 0) & EL15_FLT_OPP); // 160 W > 153 W
    assert(!g_ctrl.bLoadOn);
    u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // OTP & NTC open
    assert(u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, 91.0, 0.1, 0) & EL15_FLT_OTP);
    u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, -40.0, 0.1, 0);
    assert(u16El15SafetyFaults(&g_ctrl.sSafety) & EL15_FLT_NTC);
    u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // Reverse polarity
    assert(u16El15CtrlUpdateMeas(&g_ctrl, -1.0, 0.0, 30.0, 0.1, 0) & EL15_FLT_REV);
    u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // NaN measurement triggers EXT_IC fault
    assert(u16El15CtrlUpdateMeas(&g_ctrl, NAN, 0.0, 30.0, 0.1, 0) & EL15_FLT_EXT_IC);
    u16El15CtrlUpdateMeas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // UVP when load ON
    g_ctrl.sSafety.sCfg.fUvp_V = 9.0;
    g_ctrl.sSafety.sCfg.bUvpEnabled = true;
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    assert(u16El15CtrlUpdateMeas(&g_ctrl, 8.5, 1.0, 30.0, 0.1, 0) & EL15_FLT_UVP);
    assert(!g_ctrl.bLoadOn);
    printf("[PASS] test_safety_all_faults\n");
}

static void test_battery_and_integration(void)
{
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15CtrlSetOpMode(&g_ctrl, EL15_OPMODE_BATT);
    g_ctrl.fBattCutoff_V = 3.2;
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);

    // 10 seconds at 3.6 V, 1.8 A -> 0.005 Ah, 0.018 Wh
    for (int k = 0; k < 10; k++) {
        u16El15CtrlUpdateMeas(&g_ctrl, 3.6, 1.8, 32.0, 1.0, 0);
    }
    assert(g_ctrl.bLoadOn);
    assert(fabs(g_ctrl.sMeas.fCharge_Ah - 0.005) < 1e-6);
    assert(fabs(g_ctrl.sMeas.fEnergy_Wh - 0.018) < 1e-6);
    assert(fabs(g_ctrl.sMeas.fElapsed_s - 10.0) < 1e-6);

    // Drop to cutoff -> auto-OFF
    u16El15CtrlUpdateMeas(&g_ctrl, 3.1, 1.8, 32.0, 1.0, 0);
    assert(!g_ctrl.bLoadOn);
    printf("[PASS] test_battery_and_integration\n");
}

static void test_scpi_full_surface(void)
{
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);

    assert(strcmp(exec_scpi("*IDN?"), "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    assert(strcmp(exec_scpi("MEM:NST?"), "10") == 0);

    // All 4 modes + MIN/MAX/DEF
    exec_scpi("FUNC CURR"); exec_scpi("CURR MAX"); assert(fabs(atof(exec_scpi("CURR?")) - 12.0) < 1e-4);
    exec_scpi("FUNC VOLT"); exec_scpi("VOLT MIN"); assert(fabs(atof(exec_scpi("VOLT?")) - 0.1) < 1e-4);
    exec_scpi("FUNC RES");  exec_scpi("RES 100");  assert(fabs(atof(exec_scpi("RES?")) - 100.0) < 1e-4);
    exec_scpi("FUNC POW");  exec_scpi("POW 50");   assert(fabs(atof(exec_scpi("POW?")) - 50.0) < 1e-4);

    // Protection limits + IEEE 488.2 status
    exec_scpi("VOLT:PROT 24.0");
    exec_scpi("CURR:PROT 5.0");
    exec_scpi("POW:PROT 80.0");
    exec_scpi("SYST:TEMP:PROT 70.0");
    exec_scpi("VOLT:OFF 2.5");
    assert(fabs(atof(exec_scpi("VOLT:PROT?")) - 24.0) < 1e-3);
    assert(fabs(atof(exec_scpi("CURR:PROT?")) - 5.0) < 1e-3);
    assert(fabs(atof(exec_scpi("POW:PROT?")) - 80.0) < 1e-3);
    assert(fabs(atof(exec_scpi("SYST:TEMP:PROT?")) - 70.0) < 1e-2);
    assert(fabs(atof(exec_scpi("VOLT:OFF?")) - 2.5) < 1e-3);

    // Separate error queue per transport (ch0 = USB, ch1 = BT)
    exec_scpi_ch(0, "SYST:DFU"); // locked -> -221 on ch0
    int c0 = 0, c1 = 0; char msg[64];
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -221);
    assert(xScpiErrPop(1, &c1, msg, sizeof(msg)) == 0);

    // Unlock SYST:DIAG -> DFU allowed; *RST re-locks
    exec_scpi("SYST:DIAG ON");
    assert(strcmp(exec_scpi("SYST:DIAG?"), "1") == 0);
    exec_scpi("*RST");
    assert(strcmp(exec_scpi("SYST:DIAG?"), "0") == 0);
    exec_scpi("SYST:DIAG ON");
    exec_scpi("SYST:DFU");
    assert(g_ctrl.bDfuRequested);

    // *SAV / *RCL + CRC32 tamper detection
    exec_scpi("CURR 3.75");
    exec_scpi("*SAV 2");
    exec_scpi("CURR 0.5");
    exec_scpi("*RCL 2");
    assert(fabs(atof(exec_scpi("CURR?")) - 3.75) < 1e-4);
    g_ctrl.asSav[2].fCurr_A = 11.9;
    exec_scpi("*RCL 2");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -221);

    // BT name validation (D-04: strict [A-Za-z0-9_-], 1..9 chars)
    exec_scpi("SYST:COMM:BLE:NAME \"EL15PRO\"");
    assert(strcmp(exec_scpi("SYST:COMM:BLE:NAME?"), "EL15PRO") == 0);
    assert(g_ctrl.bBleNameDirty);
    exec_scpi("SYST:COMM:BLE:NAME \"TOOLONGNAME123\"");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -222);
    exec_scpi("SYST:COMM:BLE:NAME \"AT+RST\"");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -222);

    // OPER bit 12 reflects load ON
    exec_scpi("INP ON");
    assert((strtoul(exec_scpi("STAT:OPER:COND?"), NULL, 10) & (1UL << 12)) != 0);
    exec_scpi("INP OFF");
    assert((strtoul(exec_scpi("STAT:OPER:COND?"), NULL, 10) & (1UL << 12)) == 0);

    // XT30 4-wire remote sense
    exec_scpi("VOLT:SENS EXT");
    assert(strcmp(exec_scpi("VOLT:SENS?"), "EXT") == 0);

    // Out-of-range rejected (-222)
    exec_scpi("CURR 25");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -222);

    // OxP vs Setpoint P1 conflict guard: OVP=25V with CV=60V does NOT rewrite CV, blocks INP ON (-221)
    exec_scpi("FUNC VOLT");
    exec_scpi("VOLT 60");
    exec_scpi("VOLT:PROT 25");
    assert(fabs(atof(exec_scpi("VOLT?")) - 60.0) < 1e-3);
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, NULL));
    exec_scpi("INP ON");
    assert(!g_ctrl.bLoadOn);
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -221);
    exec_scpi("VOLT 20");
    assert(!bEl15CtrlHasLimitConflict(&g_ctrl, NULL));
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn);
    exec_scpi("INP OFF");

    // SCPI HELP:TOP?, HELP? (paged topics matching ate-atorch-t3-open), SYNT?, and JSON?
    assert(strstr(exec_scpi("SYST:HELP:TOP?"), "9,\"ieee:IEEE / *\"") != NULL);
    assert(strstr(exec_scpi("SYST:HELP?"), "9,\"ieee:IEEE / *\"") != NULL);
    assert(strstr(exec_scpi("SYST:HELP? \"prot\",0"), "prot,0,") != NULL);
    exec_scpi("SYST:DIAG OFF");
    assert(strstr(exec_scpi("SYST:HELP? \"syn\",7"), "DIAG LOCKED") != NULL);
    exec_scpi("SYST:DIAG ON");
    assert(strstr(exec_scpi("SYST:HELP? \"syn\",7"), "DIAG UNLOCKED") != NULL);
    exec_scpi("SYST:DIAG OFF");
    exec_scpi("SYST:HELP? \"badtopic\"");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -224);
    assert(strstr(exec_scpi("SYST:HELP:SYNT? \"VOLT:PROT\""), "OVP level") != NULL);
    assert(strstr(exec_scpi("SYST:HELP:JSON?"), "\"table\":\"EL15\"") != NULL);
    printf("[PASS] test_scpi_full_surface\n");
}

static void test_rx_ring_overflow_and_reset(void)
{
    uint8_t storage[16];
    el15_rx_ring_t r;
    assert(xEl15RxRingInit(&r, storage, sizeof(storage)) == 0);

    const uint8_t s1[] = "CURR 1.0\nCURR 2.5\nVOLT 5.0\n";
    xEl15RxRingPush(&r, s1, strlen((const char *)s1));
    uint8_t b = 0; int got_ovf = 0;
    while (1) {
        el15_rx_pop_t ev = eEl15RxRingPop(&r, &b);
        if (ev == EL15_RX_POP_EMPTY) break;
        if (ev == EL15_RX_POP_OVERFLOW) got_ovf = 1;
    }
    assert(got_ovf == 1);

    // Reset marker preserves bytes pushed after reset
    xEl15RxRingPush(&r, (const uint8_t *)"OLD\n", 4);
    vEl15RxRingMarkReset(&r);
    xEl15RxRingPush(&r, (const uint8_t *)"*IDN?\n", 6);
    int got_rst = 0; char out[16]; int oi = 0;
    while (1) {
        el15_rx_pop_t ev = eEl15RxRingPop(&r, &b);
        if (ev == EL15_RX_POP_EMPTY) break;
        if (ev == EL15_RX_POP_RESET) got_rst = 1;
        if (ev == EL15_RX_POP_BYTE && oi < 15) out[oi++] = (char)b;
    }
    out[oi] = '\0';
    assert(got_rst == 1);
    assert(strcmp(out, "*IDN?\n") == 0);
    printf("[PASS] test_rx_ring_overflow_and_reset\n");
}

static void test_profiles_and_disp_pwr(void)
{
    el15_prof_store_t sStore;
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sStore);
    assert(bEl15ProfVerify(&sStore));

    // Before selection, MODE banner shows default slot 0
    uint8_t u8Idx = 99U;
    const el15_profile_t *psP = psEl15ProfModeBanner(&sStore, &u8Idx);
    assert(psP && u8Idx == 0U && strcmp(psP->acName, "DEFAULT CC") == 0);

    // Select slot 1 -> load forced OFF, MODE banner updates to last-used slot 1
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    assert(xEl15ProfSelect(&sStore, 1U, &g_ctrl) == 0);
    assert(!g_ctrl.bLoadOn);
    assert(g_ctrl.eOpMode == EL15_OPMODE_BATT);
    psP = psEl15ProfModeBanner(&sStore, &u8Idx);
    assert(psP && u8Idx == 1U && strcmp(psP->acName, "LI-ION 1S 1A") == 0);

    // Tamper check fails CRC32
    sStore.asProf[1].u32Ovp_mV = 99999U;
    assert(!bEl15ProfVerify(&sStore));
    assert(psEl15ProfModeBanner(&sStore, &u8Idx) == NULL);

    // Display dimming, screen saver, and 4 wakeup sources
    el15_disp_pwr_t sDisp;
    vEl15DispPwrInit(&sDisp, 0U);
    assert(u8El15DispPwrDuty_pct(&sDisp) == 73U); // level 7 = 7*9+10
    vEl15DispPwrTick(&sDisp, 300000U);
    assert(sDisp.eState == el15DISP_DIM && u8El15DispPwrDuty_pct(&sDisp) == 19U);
    vEl15DispPwrTick(&sDisp, 1800000U);
    assert(sDisp.eState == el15DISP_SLEEP && u8El15DispPwrDuty_pct(&sDisp) == 0U);

    // Wake on KEY absorbs wake press
    assert(bEl15DispPwrWake(&sDisp, el15WAKE_KEY, 1800100U) == true);
    assert(sDisp.eState == el15DISP_ACTIVE && u8El15DispPwrDuty_pct(&sDisp) == 73U);
    assert(bEl15DispPwrWake(&sDisp, el15WAKE_KEY, 1800200U) == false);

    // Wake on ALARM, ERROR, CYCLE_END
    vEl15DispPwrTick(&sDisp, 4000000U);
    assert(sDisp.eState == el15DISP_SLEEP);
    assert(bEl15DispPwrWake(&sDisp, el15WAKE_ALARM, 4000010U) == true && sDisp.eLastWake == el15WAKE_ALARM);
    vEl15DispPwrTick(&sDisp, 6000000U);
    assert(bEl15DispPwrWake(&sDisp, el15WAKE_ERROR, 6000010U) == true && sDisp.eLastWake == el15WAKE_ERROR);
    vEl15DispPwrTick(&sDisp, 8000000U);
    assert(bEl15DispPwrWake(&sDisp, el15WAKE_CYCLE_END, 8000010U) == true && sDisp.eLastWake == el15WAKE_CYCLE_END);
    printf("[PASS] test_profiles_and_disp_pwr\n");
}

static void test_hist_non_clearing_and_spikes(void)
{
    static el15_hist_t sH;
    vEl15HistInit(&sH);

    // Push 2000 samples (10 s @ 200 Hz) at 12.0000 V, 2.0000 A with ONE 5 ms spike to 45.0000 V
    for (uint32_t i = 0U; i < 2000U; i++) {
        int32_t v = (i == 1500U) ? 450000 : 120000;
        vEl15HistPush(&sH, v, 20000);
    }
    assert(sH.sRing.u32T1Count == 2000U);
    assert(sH.sRing.u32T2Count == 100U);

    // Switch through all 5 windows: counts must NEVER clear
    const uint32_t au32Wins[] = { 5U, 15U, 30U, 60U, 300U };
    for (size_t k = 0; k < 5; k++) {
        assert(xEl15HistSetWindow(&sH, au32Wins[k]) == 0);
        assert(sH.sRing.u32T1Count == 2000U);
        assert(sH.sRing.u32T2Count == 100U);
    }
    assert(xEl15HistSetWindow(&sH, 42U) != 0);

    // Verify the single 5 ms 45 V spike is preserved in 300 s Tier 2 envelope
    assert(xEl15HistSetWindow(&sH, 300U) == 0);
    int32_t i32Peak = 0;
    for (uint16_t c = 0; c < 286U; c++) {
        el15_hist_col_t sCol;
        vEl15HistQueryCol(&sH, c, 286U, &sCol);
        if (sCol.bValid && sCol.i32VMax_100uV > i32Peak) {
            i32Peak = sCol.i32VMax_100uV;
        }
    }
    assert(i32Peak == 450000);
    printf("[PASS] test_hist_non_clearing_and_spikes\n");
}

typedef struct {
    int     iChip; // 1=LTD2220, 2=SC1641
    uint8_t au8Reg[4];
    uint8_t u8State;
    uint8_t u8RegIdx;
    uint8_t u8Rem;
    int32_t i32Sample;
} mock_spi_t;

static void vMockCs(bool bHigh, void *pvUd)
{
    mock_spi_t *psM = (mock_spi_t *)pvUd;
    if (bHigh) { psM->u8State = 0; psM->u8Rem = 0; }
}

static uint8_t u8MockXfer(uint8_t u8Tx, void *pvUd)
{
    mock_spi_t *psM = (mock_spi_t *)pvUd;
    if (psM->iChip == 1) { // LTD2220 (ADS1220)
        if (psM->u8State == 0) {
            if ((u8Tx & 0xF0U) == 0x40U) { psM->u8State = 1; psM->u8RegIdx = (u8Tx >> 2) & 3U; psM->u8Rem = (u8Tx & 3U) + 1U; return 0; }
            if ((u8Tx & 0xF0U) == 0x20U) { psM->u8State = 2; psM->u8RegIdx = (u8Tx >> 2) & 3U; psM->u8Rem = (u8Tx & 3U) + 1U; return 0; }
            if (u8Tx == 0x10U) { psM->u8State = 3; psM->u8Rem = 3U; return 0; }
            return 0;
        }
        if (psM->u8State == 1 && psM->u8Rem > 0) { psM->au8Reg[psM->u8RegIdx++ & 3U] = u8Tx; psM->u8Rem--; return 0; }
        if (psM->u8State == 2 && psM->u8Rem > 0) { psM->u8Rem--; return psM->au8Reg[psM->u8RegIdx++ & 3U]; }
        if (psM->u8State == 3 && psM->u8Rem > 0) {
            psM->u8Rem--;
            return (uint8_t)((psM->i32Sample >> (psM->u8Rem * 8U)) & 0xFF);
        }
    } else if (psM->iChip == 2) { // SC1641 (AD7793)
        if (psM->u8State == 0) {
            if (u8Tx == 0x60U) { psM->u8State = 10; return 0; }
            if (u8Tx == 0x58U) { psM->u8State = 11; psM->u8Rem = 3U; return 0; }
            return 0;
        }
        if (psM->u8State == 10) { psM->u8State = 0; return 0x4BU; } // ID low nibble 0xB
        if (psM->u8State == 11 && psM->u8Rem > 0) {
            psM->u8Rem--;
            uint32_t u32Off = (uint32_t)(psM->i32Sample + 0x800000L);
            return (uint8_t)((u32Off >> (psM->u8Rem * 8U)) & 0xFFU);
        }
    }
    return 0xFFU;
}

static void test_adc_autodetect_and_strip_and_new_scpi(void)
{
    // 1. HW 2.x LTD2220 auto-detect + signed negative 24-bit read
    mock_spi_t sM1 = { .iChip = 1, .i32Sample = -123456 };
    el15_adc_drv_t sD1 = { .pfCsSet = vMockCs, .pfSpiXfer = u8MockXfer, .pvUd = &sM1 };
    assert(eEl15AdcDetectAndInit(&sD1, 660U) == el15ADC_LTD2220);
    assert(xEl15AdcSetMux(&sD1, 2U) == 0);
    assert(i32El15AdcRead24(&sD1) == -123456);

    // 2. HW 1.x SC1641 auto-detect + 24-bit offset-binary read
    mock_spi_t sM2 = { .iChip = 2, .i32Sample = 543210 };
    el15_adc_drv_t sD2 = { .pfCsSet = vMockCs, .pfSpiXfer = u8MockXfer, .pvUd = &sM2 };
    assert(eEl15AdcDetectAndInit(&sD2, 660U) == el15ADC_SC1641);
    assert(xEl15AdcSetMux(&sD2, 1U) == 0);
    assert(i32El15AdcRead24(&sD2) == 543210);

    // 3. Option A strip renderer bounds & clipping under ASan
    uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    el15_strip_t sSt = { au16Strip, (int16_t)el15LCD_W, 16, (int16_t)el15STRIP_H };
    vEl15StripFill(&sSt, 0x0000U);
    vEl15StripRect(&sSt, -10, 10, 30, 12, 0xF800U);
    vEl15StripVBar(&sSt, 50, 0, 100, 0x07E0U);
    vEl15StripLine(&sSt, 0, 16, 319, 31, 0x001FU);
    assert(au16Strip[0] == 0x001FU);
    assert(au16Strip[50] == 0x07E0U);

    // 4. New SCPI commands (PROFile, DISPlay, BOOT, SAMPling:RATE)
    static el15_hist_t sH;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sH);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    vEl15ScpiBindEnv(&sP, &sDp, &sH);

    assert(strcmp(exec_scpi("PROF:ACT?"), "0,\"DEFAULT CC\"") == 0);
    exec_scpi("PROF:LOAD 1");
    assert(strcmp(exec_scpi("PROF:ACT?"), "1,\"LI-ION 1S 1A\"") == 0);
    exec_scpi("PROF:SAV 2,\"18650 3S\"");
    assert(strstr(exec_scpi("PROF:LIST?"), "2:\"18650 3S\"") != NULL);
    assert(u8El15ProfStepValid(&sP, 1U, +1) == 2U);
    assert(u8El15ProfStepValid(&sP, 2U, +1) == 0U); // Skips empty slots P3..P7!
    exec_scpi("PROF:DEL 2");
    assert(strstr(exec_scpi("PROF:LIST?"), "18650") == NULL);
    assert(u8El15ProfStepValid(&sP, 1U, +1) == 0U);
    exec_scpi("DISP:BRIG 9");
    assert(strcmp(exec_scpi("DISP:BRIG?"), "9") == 0);
    assert(strcmp(exec_scpi("DISP:STAT?"), "ACTIVE,91") == 0);
    exec_scpi("DISP:SAV:TIM 600");
    assert(strcmp(exec_scpi("DISP:SAV:TIM?"), "600") == 0);
    exec_scpi("DISP:PLOT:WIND 300");
    assert(strcmp(exec_scpi("DISP:PLOT:WIND?"), "300") == 0);
    exec_scpi("SYST:BOOT:MODE BATT");
    assert(strcmp(exec_scpi("SYST:BOOT:MODE?"), "BATT") == 0);
    exec_scpi("SENS:SAMP:RATE 1200");
    assert(strcmp(exec_scpi("SENS:SAMP:RATE?"), "1200") == 0);
    printf("[PASS] test_adc_autodetect_and_strip_and_new_scpi\n");
}

static void vHostFlushFb(int16_t i16Y, int16_t i16H, const uint16_t *pu16Px, void *pvUd)
{
    uint16_t *pu16Fb = (uint16_t *)pvUd;
    assert(i16Y >= 0 && i16H > 0 && (i16Y + i16H) <= (int16_t)el15LCD_H);
    memcpy(&pu16Fb[(size_t)i16Y * el15LCD_W], pu16Px, (size_t)i16H * el15LCD_W * sizeof(uint16_t));
}

static void test_ui_all_screens_strip_render(void)
{
    static uint16_t au16Fb[el15LCD_W * el15LCD_H];
    static uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    static el15_hist_t sH;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sH);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.345, 2.500, 38.0, 1.0, 1200);
    for (uint32_t i = 0U; i < 600U; i++) {
        int32_t v = (i == 300U) ? 240000 : 123450;
        vEl15HistPush(&sH, v, 25000);
    }

    const el15_screen_e aeScreens[] = {
        el15SCR_MAIN, el15SCR_MODE, el15SCR_LOAD, el15SCR_PLOT, el15SCR_BATT, el15SCR_FAULT,
        el15SCR_MENU, el15SCR_DCR,  el15SCR_PROT, el15SCR_COMM, el15SCR_DIAG,
        el15SCR_PROFILES, el15SCR_SYSTEM, el15SCR_PROF_EDIT, el15SCR_SCPI_HELP, el15SCR_SCPI_TOPIC,
        el15SCR_TRAN, el15SCR_LIST
    };
    for (size_t s = 0; s < sizeof(aeScreens) / sizeof(aeScreens[0]); s++) {
        el15_ui_state_t sUi = { aeScreens[s], 1U, NULL, 0U, {0}, {0}, {0}, 0U, NULL, false };
        memset(au16Fb, 0, sizeof(au16Fb));
        vEl15UiRenderFrame(&sUi, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16Fb);
        uint32_t u32NonBg = 0U;
        for (size_t px = 0; px < (size_t)el15LCD_W * el15LCD_H; px++) {
            if (au16Fb[px] != 0x0862U) u32NonBg++;
        }
        assert(u32NonBg > 10000U); // Substantial UI pixels drawn on every screen
    }

    // Verify active digit-edit popover, text-edit popover, and 2-page help overlay under ASan/UBSan
    el15_ui_state_t sPop = {
        el15SCR_PROT, 0U, NULL, 0U,
        { true, "Edit OVP", "V", 6200, 50, 6200, 4U, 2U, 2U, 0U },
        {0}, {0}, 0U, "Saved to Flash", true
    };
    memset(au16Fb, 0, sizeof(au16Fb));
    vEl15UiRenderFrame(&sPop, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16Fb);
    uint32_t u32PopPx = 0U;
    for (size_t px = 0; px < (size_t)el15LCD_W * el15LCD_H; px++) {
        if (au16Fb[px] != 0x0862U) u32PopPx++;
    }
    assert(u32PopPx > 15000U);

    el15_ui_state_t sTxt = {
        el15SCR_PROFILES, 2U, NULL, 1U, {0},
        { true, "Name Profile P2", "18650 3S      ", 14U, 3U, 2U },
        {0}, 0U, NULL, false
    };
    vEl15UiRenderFrame(&sTxt, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16Fb);

    el15_ui_state_t sHlp = { el15SCR_LOAD, 0U, NULL, 0U, {0}, {0}, {0}, 1U, NULL, false };
    vEl15UiRenderFrame(&sHlp, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16Fb);
    sHlp.u8HelpPage = 2U;
    vEl15UiRenderFrame(&sHlp, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16Fb);

    // Export PLOT screen to build/ui_plot.ppm for optional visual inspection
    el15_ui_state_t sPlot = { el15SCR_PLOT, 0U, NULL, 0U, {0}, {0}, {0}, 0U, NULL, false };
    vEl15UiRenderFrame(&sPlot, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16Fb);
    FILE *pf = fopen("build/ui_plot.ppm", "wb");
    if (pf) {
        fprintf(pf, "P6\n%u %u\n255\n", (unsigned)el15LCD_W, (unsigned)el15LCD_H);
        for (size_t px = 0; px < (size_t)el15LCD_W * el15LCD_H; px++) {
            uint16_t c = au16Fb[px];
            uint8_t rgb[3] = {
                (uint8_t)(((c >> 11) & 0x1FU) * 255U / 31U),
                (uint8_t)(((c >> 5)  & 0x3FU) * 255U / 63U),
                (uint8_t)((c & 0x1FU) * 255U / 31U)
            };
            fwrite(rgb, 1, 3, pf);
        }
        fclose(pf);
    }
    printf("[PASS] test_ui_all_screens_strip_render\n");
}

// Strict 1->0 NOR Flash simulator (64 sectors x 2 KiB = 128 KiB) to verify LittleFS + OTA
typedef struct {
    uint8_t au8Mem[64U * 2048U];
} mock_nor_t;

static int xNorRd(uint32_t u32Blk, uint32_t u32Off, void *pvBuf, uint32_t u32Len, void *pvCtx)
{
    mock_nor_t *psN = (mock_nor_t *)pvCtx;
    assert(u32Blk < 64U && u32Off + u32Len <= 2048U);
    memcpy(pvBuf, &psN->au8Mem[u32Blk * 2048U + u32Off], u32Len);
    return 0;
}

static int xNorWr(uint32_t u32Blk, uint32_t u32Off, const void *pvBuf, uint32_t u32Len, void *pvCtx)
{
    mock_nor_t *psN = (mock_nor_t *)pvCtx;
    assert(u32Blk < 64U && u32Off + u32Len <= 2048U);
    const uint8_t *pu8Src = (const uint8_t *)pvBuf;
    uint8_t *pu8Dst = &psN->au8Mem[u32Blk * 2048U + u32Off];
    for (uint32_t i = 0U; i < u32Len; i++) {
        // Strict NOR invariant: cannot program 0 bit back to 1 without sector erase
        assert((pu8Src[i] & ~pu8Dst[i]) == 0U);
        pu8Dst[i] &= pu8Src[i];
    }
    return 0;
}

static int xNorEr(uint32_t u32Blk, void *pvCtx)
{
    mock_nor_t *psN = (mock_nor_t *)pvCtx;
    assert(u32Blk < 64U);
    memset(&psN->au8Mem[u32Blk * 2048U], 0xFF, 2048U);
    return 0;
}

static void test_littlefs_storage_and_scpi_ota(void)
{
    static mock_nor_t sNor;
    memset(sNor.au8Mem, 0xFF, sizeof(sNor.au8Mem));
    el15_blkdev_t sDev = { xNorRd, xNorWr, xNorEr, &sNor, 2048U, 64U };

    el15_storage_t sSt;
    assert(xEl15StorageMount(&sSt, &sDev, true) == 0);

    // 1. Atomic profile persistence across unmount/remount
    el15_prof_store_t sP1, sP2;
    vEl15ProfInit(&sP1);
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15ProfSelect(&sP1, 1U, &g_ctrl) == 0);
    assert(xEl15StorageSaveProfiles(&sSt, &sP1) == 0);

    // 1b. Atomic persistent settings (/cfg/settings.bin, ELS3) across unmount/remount
    el15_settings_t sCfgOut, sCfgIn;
    memset(&sCfgOut, 0, sizeof(sCfgOut));
    sCfgOut.fOvp_V = 48.5f; sCfgOut.fOcp_A = 6.25f; sCfgOut.fBattCut_V = 3.15f;
    sCfgOut.u8ActiveLvl = 9U; sCfgOut.u8BuzzerLvl = 2U; sCfgOut.u8BootMode = 1U;
    assert(xEl15StorageSaveSettings(&sSt, &sCfgOut) == 0);

    // 2. 24-byte CRC-8 session telemetry + freestanding fault event logs
    el15_sess_rec_t sRec = { 1000U, 120000, 20000, 500U, 6000U, 3550, 1U, 0U };
    assert(xEl15StorageAppendSession(&sSt, sRec) == 0);
    assert(xEl15StorageAppendEvent(&sSt, 1200U, -300, EL15_FLT_OVP) == 0);
    assert(sSt.u32SessCount == 1U && sSt.u32EvtCount == 1U);

    vEl15StorageUnmount(&sSt);
    assert(xEl15StorageMount(&sSt, &sDev, false) == 0);
    assert(sSt.u32SessCount == 1U && sSt.u32EvtCount == 1U);
    assert(xEl15StorageLoadProfiles(&sSt, &sP2) == 0);
    assert(sP2.u8LastUsedIdx == 1U && sP2.u8HasLastUsed == 1U);
    assert(xEl15StorageLoadSettings(&sSt, &sCfgIn) == 0);
    assert(fabsf(sCfgIn.fOvp_V - 48.5f) < 1e-4f && fabsf(sCfgIn.fBattCut_V - 3.15f) < 1e-4f &&
           sCfgIn.u8ActiveLvl == 9U && sCfgIn.u8BuzzerLvl == 2U && sCfgIn.u8BootMode == 1U);

    el15_sess_rec_t sRdRec;
    el15_evt_rec_t  sRdEvt;
    assert(xEl15StorageReadSession(&sSt, 0U, &sRdRec) == 0 && sRdRec.i32Volt_100uV == 120000);
    assert(xEl15StorageReadEvent(&sSt, 0U, &sRdEvt) == 0 && sRdEvt.u16FaultMask == EL15_FLT_OVP);

    // 3. Stage-Verify-Then-RAM-Commit OTA via SCPI (requires USB + SYST:DIAG ON + EL15 marker)
    el15_ota_t sOta;
    vEl15OtaInit(&sOta, &sSt);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    vEl15ScpiBindStorage(&sSt, &sOta);

    // C-05: DATA:LOG:COUN? / EVEN? / SESS? queries before clearing
    assert(strcmp(exec_scpi("DATA:LOG:COUN?"), "1,1") == 0);
    assert(strcmp(exec_scpi("DATA:LOG:EVEN? 0"), "1200,-300,0x0001") == 0);
    assert(strncmp(exec_scpi("DATA:LOG:SESS? 0"), "1000,12.0000,2.0000,", 20) == 0);
    exec_scpi("DATA:LOG:CLE");
    assert(strcmp(exec_scpi("DATA:LOG:COUN?"), "0,0") == 0);
    assert(strcmp(exec_scpi("DATA:LOG:EVEN?"), "EMPTY") == 0);

    // Build valid 416-byte Cortex-M4 image with 16 B EL15 header at offset 0x184 (D-01)
    uint8_t au8Img[416];
    memset(au8Img, 0xAA, sizeof(au8Img));
    uint32_t u32Msp = 0x20038000UL, u32Rst = 0x0800118DUL;
    memcpy(au8Img + 0U, &u32Msp, 4U);
    memcpy(au8Img + 4U, &u32Rst, 4U);
    el15_img_hdr_t sHdr = { el15OTA_IMG_MAGIC, el15OTA_BOARD_ID, el15OTA_IMG_TYPE_APP, el15OTA_HDR_VER, 0U, 0UL };
    memcpy(au8Img + el15OTA_HDR_OFFSET, &sHdr, sizeof(sHdr));
    uint32_t u32Crc = u32El15Crc32(au8Img, sizeof(au8Img));

    // Must reject OTA when SYST:DIAG is OFF
    char acCmd[160];
    snprintf(acCmd, sizeof(acCmd), "SYST:OTA:BEG %u,\"%08X\"", (unsigned)sizeof(au8Img), (unsigned)u32Crc);
    exec_scpi(acCmd);
    assert(sOta.eState == el15OTA_IDLE);

    // Unlock SYST:DIAG ON, stage 416 bytes in 13x32-byte hex chunks, verify, and check commit gate
    exec_scpi("SYST:DIAG ON");
    exec_scpi(acCmd);
    assert(sOta.eState == el15OTA_STAGING);

    char acHex[72];
    for (size_t off = 0U; off < sizeof(au8Img); off += 32U) {
        if (off == 192U) {
            // R2-01: Interleave LittleFS event/settings I/O mid-OTA while /ota/stage.bin is open
            assert(xEl15StorageAppendEvent(&sSt, 5555U, -200, EL15_FLT_OTP) == 0);
            assert(xEl15StorageReadEvent(&sSt, 0U, &sRdEvt) == 0 &&
                   sRdEvt.u32Time_ms == 5555U && sRdEvt.i16Code == -200 &&
                   sRdEvt.u16FaultMask == EL15_FLT_OTP);
            assert(xEl15StorageSaveSettings(&sSt, &sCfgOut) == 0);
        }
        for (size_t i = 0U; i < 32U; i++) {
            snprintf(&acHex[i * 2U], 3, "%02X", (unsigned)au8Img[off + i]);
        }
        snprintf(acCmd, sizeof(acCmd), "SYST:OTA:DATA \"%s\"", acHex);
        exec_scpi(acCmd);
    }
    assert(strcmp(exec_scpi("SYST:OTA:POS?"), "416") == 0);
    assert(strcmp(exec_scpi("SYST:OTA:VER?"), "1") == 0);
    assert(strcmp(exec_scpi("SYST:OTA:STAT?"), "VERIFIED,416,416") == 0);
    assert(xEl15StorageReadEvent(&sSt, 0U, &sRdEvt) == 0 &&
           sRdEvt.u32Time_ms == 5555U && sRdEvt.u16FaultMask == EL15_FLT_OTP);
    assert(bEl15OtaCanCommit(&sOta, &g_ctrl));
    exec_scpi("SYST:OTA:COMM");
    assert(psEl15ScpiEnv()->bOtaCommitReq == true);
    vEl15ScpiClearOtaCommitReq();
    assert(psEl15ScpiEnv()->bOtaCommitReq == false);

    // D-01 negative test: image without EL15 app header at 0x184 (e.g. dumper) MUST fail VERify
    memset(au8Img + el15OTA_HDR_OFFSET, 0x00, sizeof(sHdr));
    u32Crc = u32El15Crc32(au8Img, sizeof(au8Img));
    snprintf(acCmd, sizeof(acCmd), "SYST:OTA:BEG %u,\"%08X\"", (unsigned)sizeof(au8Img), (unsigned)u32Crc);
    exec_scpi(acCmd);
    for (size_t off = 0U; off < sizeof(au8Img); off += 32U) {
        for (size_t i = 0U; i < 32U; i++) {
            snprintf(&acHex[i * 2U], 3, "%02X", (unsigned)au8Img[off + i]);
        }
        snprintf(acCmd, sizeof(acCmd), "SYST:OTA:DATA \"%s\"", acHex);
        exec_scpi(acCmd);
    }
    assert(strcmp(exec_scpi("SYST:OTA:VER?"), "0") == 0);
    exec_scpi("SYST:OTA:ABOR");

    // Unsigned-underflow guard: stale u32Now_ms < u32LastAct_ms must NEVER trigger sleep
    el15_disp_pwr_t sDpGuard;
    vEl15DispPwrInit(&sDpGuard, 1000U);
    vEl15DispPwrTick(&sDpGuard, 999U);
    assert(sDpGuard.eState == el15DISP_ACTIVE);

    // 4. Boot-locked DIAG:KEY, DIAG:SCR and DIAG:FAUL (require SYST:DIAG ON)
    exec_scpi("*CLS");
    exec_scpi("SYST:DIAG OFF");
    exec_scpi("DIAG:KEY 0");
    assert(strncmp(exec_scpi("SYST:ERR?"), "-221,", 5) == 0);
    exec_scpi("DIAG:SCR 0");
    assert(strncmp(exec_scpi("SYST:ERR?"), "-221,", 5) == 0);
    exec_scpi("DIAG:FAUL 1");
    assert(strncmp(exec_scpi("SYST:ERR?"), "-221,", 5) == 0);
    exec_scpi("SYST:DIAG ON");
    exec_scpi("DIAG:SCR 0");
    assert(strncmp(exec_scpi("SYST:ERR?"), "0,", 2) == 0);
    exec_scpi("DIAG:FAUL 1");
    assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_OVP) != 0U && !g_ctrl.bLoadOn);
    exec_scpi("DIAG:FAUL 0");
    assert(!bEl15SafetyIsTripped(&g_ctrl.sSafety));
    exec_scpi("DIAG:KEY 9");
    assert(strncmp(exec_scpi("SYST:ERR?"), "-222,", 5) == 0);
    exec_scpi("DIAG:KEY 4");
    assert(strncmp(exec_scpi("SYST:ERR?"), "0,", 2) == 0);

    vEl15StorageUnmount(&sSt);
    printf("[PASS] test_littlefs_storage_and_scpi_ota\n");
}

#if EL15_ENABLE_ATK_PROTO
typedef struct {
    uint8_t au8Buf[64];
    int     iLen;
} mock_atk_tx_t;

static int xMockAtkTx(const void *pvData, int iLen, void *pvUd)
{
    mock_atk_tx_t *psTx = (mock_atk_tx_t *)pvUd;
    assert(iLen > 0 && iLen <= (int)sizeof(psTx->au8Buf));
    memcpy(psTx->au8Buf, pvData, (size_t)iLen);
    psTx->iLen = iLen;
    return iLen;
}

static void vFeedAtkFrame(el15_atk_proto_t *psAtk, uint16_t u16Dev, uint8_t u8Func,
                          const uint8_t *pu8Dat, uint8_t u8Len, uint32_t u32Now_ms)
{
    uint8_t au8Fr[32];
    au8Fr[0] = 0xAFU;
    au8Fr[1] = (uint8_t)(u16Dev & 0xFFU);
    au8Fr[2] = (uint8_t)(u16Dev >> 8);
    au8Fr[3] = u8Func;
    au8Fr[4] = u8Len;
    if (u8Len > 0U && pu8Dat) memcpy(&au8Fr[5], pu8Dat, u8Len);
    au8Fr[5U + u8Len] = u8El15AtkChecksum(au8Fr, (uint32_t)(5U + u8Len));
    for (uint8_t i = 0U; i < (uint8_t)(6U + u8Len); i++) {
        assert(bEl15AtkFeedByte(psAtk, au8Fr[i], u32Now_ms) == true);
    }
}

static void test_atk_proto_and_scpi_coexistence(void)
{
    mock_atk_tx_t sTx = { .iLen = 0 };
    el15_atk_proto_t sAtk;
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.5, 2.0, 35.0, 1.0, 2);
    vEl15AtkInit(&sAtk, &g_ctrl, xMockAtkTx, &sTx, 20U);

    // 1. Verbatim live HW V1.8 identify: AF FF FF 00 00 53 -> DF FF FF 00 02 07 03 17
    const uint8_t au8IdReq[6] = { 0xAF, 0xFF, 0xFF, 0x00, 0x00, 0x53 };
    for (int i = 0; i < 6; i++) assert(bEl15AtkFeedByte(&sAtk, au8IdReq[i], 10U));
    assert(sTx.iLen == 8 && sTx.au8Buf[0] == 0xDF && sTx.au8Buf[1] == 0xFF && sTx.au8Buf[2] == 0xFF &&
           sTx.au8Buf[3] == 0x00 && sTx.au8Buf[5] == 0x07 && sTx.au8Buf[6] == 0x03 && sTx.au8Buf[7] == 0x17);

    // 2. Verbatim real-time poll: AF 07 03 08 00 3F -> 22 B telemetry (total 28 B)
    const uint8_t au8RtReq[6] = { 0xAF, 0x07, 0x03, 0x08, 0x00, 0x3F };
    sTx.iLen = 0;
    for (int i = 0; i < 6; i++) assert(bEl15AtkFeedByte(&sAtk, au8RtReq[i], 20U));
    assert(sTx.iLen == 28 && sTx.au8Buf[0] == 0xDF && sTx.au8Buf[3] == 0x08 && sTx.au8Buf[4] == 22U);
    assert(u8El15AtkChecksum(sTx.au8Buf, 27U) == sTx.au8Buf[27]);

    // 3. Mode CV (0x09), setpoint 15.0 V, CAP current, BLE name
    uint8_t u8Mode = 0x09U;
    vFeedAtkFrame(&sAtk, 0x0307U, 0x03U, &u8Mode, 1U, 30U);
    assert(g_ctrl.eFunc == EL15_FUNC_VOLT && !g_ctrl.bLoadOn);
    float fSp = 15.0f;
    uint8_t au8F[4];
    memcpy(au8F, &fSp, 4U);
    vFeedAtkFrame(&sAtk, 0x0307U, 0x04U, au8F, 4U, 40U);
    assert(fabs(g_ctrl.fVolt_V - 15.0) < 0.001);

    // 4. P1 safety: latched OVP fault blocks 0x09 Load ON; clear bit unlocks
    u16El15CtrlUpdateMeas(&g_ctrl, 65.0, 0.0, 30.0, 0.1, 0);
    assert(bEl15SafetyIsTripped(&g_ctrl.sSafety));
    uint8_t u8On = 0x04U;
    vFeedAtkFrame(&sAtk, 0x0307U, 0x09U, &u8On, 1U, 50U);
    assert(!g_ctrl.bLoadOn); // Blocked by P1 safety!

    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.1, 0);
    uint8_t u8ClrOn = 0x06U; // bit1 clear + bit2 load ON
    vFeedAtkFrame(&sAtk, 0x0307U, 0x09U, &u8ClrOn, 1U, 60U);
    assert(g_ctrl.bLoadOn && !bEl15SafetyIsTripped(&g_ctrl.sSafety));

    // 5. Truncated 0xAF frame times out after 100 ms; ASCII SCPI passes cleanly untouched
    assert(bEl15AtkFeedByte(&sAtk, 0xAFU, 100U) == true);
    assert(bEl15AtkFeedByte(&sAtk, 0x07U, 105U) == true);
    // 200 ms later -> timeout resets binary parser; '*' passes to SCPI (returns false)
    assert(bEl15AtkFeedByte(&sAtk, (uint8_t)'*', 310U) == false);
    assert(bEl15AtkFeedByte(&sAtk, (uint8_t)'I', 311U) == false);
    printf("[PASS] test_atk_proto_and_scpi_coexistence\n");
}
#endif

static void test_plot_pause_zoom_pan_and_popup(void)
{
    static el15_hist_t sLive;
    static el15_hist_t sFreeze;
    static uint16_t au16Fb[el15LCD_W * el15LCD_H];
    static uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    el15_plot_ctrl_t sPlot;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sLive);
    assert(xEl15HistSetWindow(&sLive, 5U) == 0);
    vEl15PlotInit(&sPlot, &sFreeze, 300U);

    // Push 20.0 s @ 200 Hz (4000 samples): 40 V spike at -17.0 s (T2), 25 V spike at -3.0 s (T1)
    for (uint32_t i = 0U; i < 4000U; i++) {
        int32_t v = 120000;
        if (i == 600U)  v = 400000; // Age = 3400 * 5 ms = 17.0 s (Tier 2!)
        if (i == 3400U) v = 250000; // Age = 600  * 5 ms =  3.0 s (Tier 1!)
        vEl15HistPush(&sLive, v, 20000);
    }

    // 1. Press OK -> enters PAUSED (HOLD) with full 20 s frozen snapshot
    assert(eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_OK, 1U) == el15PLOT_ACT_NONE);
    assert(sPlot.bPaused && sPlot.u32Win_ms == 5000U && sPlot.u32CursorAge_ms == 0U && sPlot.bAtEndLimit);

    // Live ring continues recording in background without altering frozen snapshot
    for (uint32_t i = 0U; i < 200U; i++) vEl15HistPush(&sLive, 50000, 1000);
    assert(u32El15HistMaxAge_ms(&sFreeze) == 20000U);

    // 2. Scroll LEFT past the 5 s window left edge into Tier 2 (-17 s spike) and hit START clamp at -20 s
    int32_t i32Seen40V = 0;
    for (int step = 0; step < 300; step++) {
        (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_LEFT, 5U);
        el15_hist_col_t sCur;
        vEl15PlotQueryCursor(&sPlot, &sLive, &sCur);
        if (sCur.bValid && sCur.i32VMax_100uV >= 390000) {
            i32Seen40V = sCur.i32VMax_100uV;
            assert(sCur.bIsTier2); // Seamlessly switched from Tier 1 to Tier 2 past -15 s!
        }
    }
    assert(i32Seen40V == 400000);
    assert(sPlot.bAtStartLimit && sPlot.u32CursorAge_ms == 20000U); // Hard stop at oldest sample!

    // 3. Move cursor to ~10 s, then zoom period UP (5->15->30->60 s) and DOWN -> cursor age stays anchored!
    for (int step = 0; step < 120; step++) (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_RIGHT, 5U);
    uint32_t u32Anchored_ms = sPlot.u32CursorAge_ms;
    assert(u32Anchored_ms > 5000U && u32Anchored_ms < 15000U);
    (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_UP, 1U); // 15 s
    assert(sPlot.u32Win_ms == 15000U && sPlot.u32CursorAge_ms == u32Anchored_ms);
    (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_UP, 1U); // 30 s
    assert(sPlot.u32Win_ms == 30000U && sPlot.u32CursorAge_ms == u32Anchored_ms);
    (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_DOWN, 1U); // 15 s
    (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_DOWN, 1U); // 5 s
    assert(sPlot.u32Win_ms == 5000U && sPlot.u32CursorAge_ms == u32Anchored_ms);

    // 4. Render paused cursor + exact-value popup frame under ASan
    el15_ui_state_t sUi = { el15SCR_PLOT, 0U, &sPlot, 0U, {0}, {0}, {0}, 0U, NULL, false };
    vEl15UiRenderFrame(&sUi, &g_ctrl, &sP, &sLive, &sDp, au16Strip, vHostFlushFb, au16Fb);

    // 5. Scroll RIGHT all the way to 0.0 s -> hard clamp END, stays PAUSED
    for (int step = 0; step < 200; step++) (void)eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_RIGHT, 5U);
    assert(sPlot.bPaused && sPlot.u32CursorAge_ms == 0U && sPlot.bAtEndLimit);

    // 6. BACK exits Pause -> LIVE; second BACK exits GRAPHS screen
    assert(eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_BACK, 1U) == el15PLOT_ACT_NONE);
    assert(!sPlot.bPaused);
    assert(eEl15PlotHandleKey(&sPlot, &sLive, el15PKEY_BACK, 1U) == el15PLOT_ACT_EXIT_SCREEN);
    printf("[PASS] test_plot_pause_zoom_pan_and_popup\n");
}

static void vPackOemKey(uint8_t *pu8Sec, size_t *pxOff, uint8_t u8Key, const float afVals[6])
{
    uint8_t au8Raw[24];
    memcpy(au8Raw, afVals, 24U);
    for (size_t i = 0; i < 24U; i++) {
        pu8Sec[(*pxOff)++] = u8Key;
        pu8Sec[(*pxOff)++] = au8Raw[i];
    }
}

static void test_oem_factory_cal(void)
{
    uint8_t au8Sec[el15CAL_OEM_SEC501_LEN];
    memset(au8Sec, 0xFF, sizeof(au8Sec));
    au8Sec[0] = 0xAAU;
    au8Sec[1] = 0xAAU;
    size_t xOff = 2U;
    const float afV2[6] = { 323323.6875f, 925236.8125f, 6459963.0f, 0.09992f, 4.997241f, 50.003223f };
    const float afV4[6] = { 323708.75f,   931444.1875f, 6521565.0f, 0.102336f, 4.997933f, 50.003819f };
    const float afI1[6] = { 487504.1875f, 1074019.25f,  7072776.0f, 0.12934f, 0.586061f, 5.257259f };
    const float afI2[6] = { 487855.8125f, 1074415.75f,  7073213.0f, 0.129309f, 0.586231f, 5.257518f };
    vPackOemKey(au8Sec, &xOff, 1U, afV2);
    vPackOemKey(au8Sec, &xOff, 3U, afV4);
    vPackOemKey(au8Sec, &xOff, 5U, afI1);
    vPackOemKey(au8Sec, &xOff, 6U, afI2);

    el15_cal_t sCal;
    assert(bEl15CalLoadOemSector(&sCal, au8Sec, sizeof(au8Sec)));
    assert(sCal.bLoadedFromOem);
    assert(fabsf(fEl15CalEval(&sCal.sV2Wire, 925236.8125f) - 4.997241f) < 1e-4f);
    assert(fabsf(fEl15CalEval(&sCal.sV2Wire, 6459963.0f)   - 50.003223f) < 1e-3f);
    assert(fabsf(fEl15CalEval(&sCal.sIBank1, 1074019.25f)  - 0.586061f) < 1e-4f);
    assert(fEl15CalEval(&sCal.sV2Wire, 310169.0f) < 0.0f);

    memset(au8Sec, 0xFF, sizeof(au8Sec));
    assert(!bEl15CalLoadOemSector(&sCal, au8Sec, sizeof(au8Sec)));
    assert(!sCal.bLoadedFromOem && sCal.sV2Wire.bValid);

    // Sector 502 (0x080FB000) Key 9 (52 B = 13 floats) DAC coarse + inverting fine vernier math
    uint8_t au8Sec502[el15CAL_OEM_SEC502_LEN];
    memset(au8Sec502, 0xFF, sizeof(au8Sec502));
    au8Sec502[0] = 0xAAU;
    au8Sec502[1] = 0xAAU;
    const float afDac[13] = {
        -18.905603f,
        0.12934f, 5.257259f, 590.882935f,
        0.25861f, 10.514575f, 295.437805f,
        1.438737f, 54.987663f, 56.583767f,
        1.423321f, 54.443275f, 57.148296f
    };
    uint8_t au8DacBytes[52];
    memcpy(au8DacBytes, afDac, sizeof(au8DacBytes));
    for (size_t i = 0U; i < sizeof(au8DacBytes); i++) {
        au8Sec502[2U + i * 2U] = 9U;
        au8Sec502[3U + i * 2U] = au8DacBytes[i];
    }
    assert(bEl15CalLoadOemDacSector(&sCal, au8Sec502, sizeof(au8Sec502)));
    assert(sCal.bDacLoadedFromOem && sCal.sDac.bValid);

    bool bBank2 = true;
    // I <= 0 -> HARD-OFF (DAC1=0, DAC2=4095)
    assert(u32El15CalCcDac(&sCal, 0.0f, &bBank2) == el15DAC_HARD_OFF && !bBank2);
    // Single-bank low cal point -> DAC1=330, DAC2=2000, PA1=0
    uint32_t u32D = u32El15CalCcDac(&sCal, 0.12934f, &bBank2);
    assert(!bBank2 && (u32D & 0x0FFFUL) == 330UL && ((u32D >> 16) & 0x0FFFUL) == 2000UL);
    // Handover above 1.20 A -> PA1=1; dual-bank low/high cal points
    u32D = u32El15CalCcDac(&sCal, 1.50f, &bBank2);
    assert(bBank2 && (u32D & 0x0FFFUL) >= 690UL && (u32D & 0x0FFFUL) <= 705UL);
    // 2W vs 4W CV cal low point -> DAC1=330, DAC2=2000
    u32D = u32El15CalCvDac(&sCal, 1.438737f, false);
    assert((u32D & 0x0FFFUL) == 330UL && ((u32D >> 16) & 0x0FFFUL) == 2000UL);
    u32D = u32El15CalCvDac(&sCal, 1.423321f, true);
    assert((u32D & 0x0FFFUL) == 330UL && ((u32D >> 16) & 0x0FFFUL) == 2000UL);
    // Inverting fine vernier trim: +err decreases DAC2; rail excursion returns false
    uint16_t u16Next = 0U;
    assert(bEl15CalTrimFine(2000U, 0.005f, sCal.sDac.fCc1Slope, sCal.sDac.fFineGain, &u16Next));
    assert(u16Next < 2000U && u16Next > 1900U);
    assert(!bEl15CalTrimFine(320U, 0.05f, sCal.sDac.fCc1Slope, sCal.sDac.fFineGain, &u16Next));

    // Sector 511 (0x080FF800) Key 0xF0 unit identity (HW 2.0 + 12-char factory serial)
    uint8_t au8Sec511[el15CAL_OEM_SEC511_LEN];
    memset(au8Sec511, 0xFF, sizeof(au8Sec511));
    au8Sec511[0] = 0xAAU; au8Sec511[1] = 0xAAU;
    const uint8_t au8IdRec[21] = {
        0x07U, 0x03U, 0x14U, 0x00U, 0x22U, 0xB1U,
        '1','2','3','4','5','6','7','8','9','0','1','2',
        0x19U, 0x02U, 0x14U
    };
    for (size_t i = 0U; i < sizeof(au8IdRec); i++) {
        au8Sec511[2U + i * 2U] = 0xF0U;
        au8Sec511[3U + i * 2U] = au8IdRec[i];
    }
    el15_unit_id_t sId;
    assert(bEl15CalLoadOemUnitId(&sId, au8Sec511, sizeof(au8Sec511)));
    assert(sId.bValid && sId.u8HwRev10 == 20U && strcmp(sId.acSerial, "123456789012") == 0);

    // A-18: Re-calibrated OEM sector appends newer Key 1 record; loader must retain the LAST record
    memset(au8Sec, 0xFF, sizeof(au8Sec));
    au8Sec[0] = 0xAAU; au8Sec[1] = 0xAAU;
    xOff = 2U;
    vPackOemKey(au8Sec, &xOff, 1U, afV2);
    vPackOemKey(au8Sec, &xOff, 3U, afV4);
    vPackOemKey(au8Sec, &xOff, 5U, afI1);
    vPackOemKey(au8Sec, &xOff, 6U, afI2);
    const float afV2New[6] = { 323323.6875f, 925236.8125f, 6459963.0f, 0.1000f, 5.1234f, 50.5000f };
    vPackOemKey(au8Sec, &xOff, 1U, afV2New);
    assert(bEl15CalLoadOemSector(&sCal, au8Sec, sizeof(au8Sec)));
    assert(fabsf(fEl15CalEval(&sCal.sV2Wire, 925236.8125f) - 5.1234f) < 1e-4f);

    // A-10: Vernier re-centering preserves accumulated coarse+fine drive while pulling DAC2 near 2000
    uint32_t u32NearRail = 500UL | (310UL << 16);
    uint32_t u32Rec = u32El15CalRecenterDac(u32NearRail, 0.005f, sCal.sDac.fCc1Slope, sCal.sDac.fFineGain);
    uint16_t u16NewC = (uint16_t)(u32Rec & 0x0FFFUL);
    uint16_t u16NewF = (uint16_t)((u32Rec >> 16) & 0x0FFFUL);
    assert(u16NewC > 580U && u16NewC < 605U);
    assert(u16NewF >= 1985U && u16NewF <= 2015U);

    printf("[PASS] test_oem_factory_cal\n");
}

static void test_audit_regressions(void)
{
    int iCode = 0;
    char acMsg[64];
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;
    static el15_hist_t sH;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sH);
    el15_hw_diag_t sDiag;
    memset(&sDiag, 0, sizeof(sDiag));
    sDiag.u8AdcType  = 2U;
    sDiag.u8CalFlags = 0x07U;
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    vEl15ScpiBindEnv(&sP, &sDp, &sH);
    vEl15ScpiBindDiag(&sDiag);

    // A-02: temp > 150 C latches EL15_FLT_NTC (not OTP) and forces fan speed 5
    uint16_t u16F = u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 165.0, 0.005, 0U);
    assert((u16F & EL15_FLT_NTC) != 0U && (u16F & EL15_FLT_OTP) == 0U);
    assert(g_ctrl.sMeas.u8FanSpeed == 5U);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.005, 0U);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // A-23: Fan 2 degC hysteresis (rises to step 1 at 35 C, stays step 1 at 34 C, drops at 32.5 C)
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 36.0, 0.005, 0U);
    assert(g_ctrl.sMeas.u8FanSpeed == 1U);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 34.0, 0.005, 0U);
    assert(g_ctrl.sMeas.u8FanSpeed == 1U);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 32.5, 0.005, 0U);
    assert(g_ctrl.sMeas.u8FanSpeed == 0U);

    // C-03: Uncommanded leakage current (>50 mA for >=100 ms while load OFF) trips EL15_FLT_LEAK
    assert(!g_ctrl.bLoadOn);
    for (int i = 0; i < 10; i++) {
        assert((u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.08, 30.0, 0.005, 0U) & EL15_FLT_LEAK) == 0U);
    }
    for (int i = 0; i < 15; i++) {
        (void)u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.08, 30.0, 0.005, 0U);
    }
    assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_LEAK) != 0U);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.005, 0U);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // A-05: FUNC change and *RCL force load OFF
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn && g_ctrl.bLoadStartedRemote);
    exec_scpi("FUNC VOLT");
    assert(!g_ctrl.bLoadOn);
    exec_scpi("*SAV 1");
    exec_scpi("VOLT 12");
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn);
    exec_scpi("*RCL 1");
    assert(!g_ctrl.bLoadOn);

    // C-04: DCR:I1 / DCR:I2 SCPI commands + profile persistence
    exec_scpi("DCR:I1 0.75");
    exec_scpi("DCR:I2 3.25");
    assert(fabs(atof(exec_scpi("DCR:I1?")) - 0.75) < 1e-3);
    assert(fabs(atof(exec_scpi("DCR:I2?")) - 3.25) < 1e-3);
    exec_scpi("PROF:SAV 3,\"DCR TEST\"");
    exec_scpi("DCR:I1 0.50");
    exec_scpi("PROF:LOAD 3");
    assert(fabs(g_ctrl.fDcrI1_A - 0.75) < 1e-3 && fabs(g_ctrl.fDcrI2_A - 3.25) < 1e-3);

    // C-06: DIAG:CAL? on USB reports adc_oem,dac_oem,uid_oem,adc_type
    assert(strcmp(exec_scpi("DIAG:CAL?"), "1,1,1,2") == 0);

    // D-01: Strict channel isolation — BT (ch1) blocked from DIAG/OTA/DFU/FAN:PWM even if USB unlocked DIAG!
    exec_scpi_ch(0, "SYST:DIAG ON");
    assert(g_ctrl.bDiagUnlocked);
    exec_scpi_ch(1, "*CLS");
    exec_scpi_ch(1, "SYST:DIAG ON");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(1, "SYST:DFU");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221 && !g_ctrl.bDfuRequested);
    exec_scpi_ch(1, "SYST:FAN:PWM 50");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(1, "DIAG:HW?");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(1, "DIAG:CAL?");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(1, "DIAG:FAUL 1");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(1, "SYST:OTA:STAT?");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);

    // D-08: DIAG:FAUL 8192 injects EL15_FLT_NTC; DIAG:FAUL 0 clears injected bits without clobbering active OVP
    exec_scpi_ch(0, "DIAG:FAUL 8192");
    assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_NTC) != 0U);
    u16El15CtrlUpdateMeas(&g_ctrl, 65.0, 0.0, 30.0, 0.005, 0U); // Real active OVP
    exec_scpi_ch(0, "DIAG:FAUL 0");
    assert((g_ctrl.sSafety.u16InjectedFaults) == 0U);
    assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_OVP) != 0U); // Real OVP still active & latched!
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.005, 0U);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // D-05: 5-minute SYST:DIAG auto-relock + manual fan PWM reset
    exec_scpi_ch(0, "SYST:FAN:PWM 60");
    assert(psEl15ScpiEnv()->i8FanPwmOverride == 60);
    vEl15ScpiTick(1000U);
    vEl15ScpiTick(300999U);
    assert(g_ctrl.bDiagUnlocked);
    vEl15ScpiTick(301000U);
    assert(!g_ctrl.bDiagUnlocked && psEl15ScpiEnv()->i8FanPwmOverride == -1);

    // D-07 & R2-03: Single-channel exclusive control lease blocks mutators, *RST, *CLS, and BT atk-xtool;
    // P1 emergency Load OFF from non-owning channel MUST ALWAYS SUCCEED
    assert(strcmp(exec_scpi_ch(0, "SYST:LOCK:OWN?"), "NONE") == 0);
    assert(strcmp(exec_scpi_ch(0, "SYST:LOCK:REQ?"), "1") == 0);
    assert(strcmp(exec_scpi_ch(1, "SYST:LOCK:REQ?"), "0") == 0);
    assert(strcmp(exec_scpi_ch(1, "SYST:LOCK:OWN?"), "USB") == 0);
    exec_scpi_ch(0, "FUNC CURR");
    exec_scpi_ch(0, "CURR 1.5");
    exec_scpi_ch(0, "INP ON");
    assert(g_ctrl.bLoadOn);
    exec_scpi_ch(1, "CURR 5.0");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert(fabs(g_ctrl.fCurr_A - 1.5) < 1e-4);

    // R2-03: BT *RST must NOT reset controller or break USB's lease
    exec_scpi_ch(1, "*RST");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert(strcmp(exec_scpi_ch(1, "SYST:LOCK:OWN?"), "USB") == 0);
    assert(fabs(g_ctrl.fCurr_A - 1.5) < 1e-4 && g_ctrl.bLoadOn);

    // R2-03: BT *CLS must NOT clear latched protection faults while USB holds lease
    u16El15CtrlUpdateMeas(&g_ctrl, 65.0, 0.0, 30.0, 0.005, 0U);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.005, 0U);
    assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_OVP) != 0U);
    exec_scpi_ch(1, "*CLS");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_OVP) != 0U);
    exec_scpi_ch(0, "*CLS");
    assert(!bEl15SafetyIsTripped(&g_ctrl.sSafety));

    // P1 Safety: INP OFF from non-owning channel MUST ALWAYS SUCCEED
    exec_scpi_ch(0, "INP ON");
    assert(g_ctrl.bLoadOn);
    exec_scpi_ch(1, "INP OFF");
    assert(!g_ctrl.bLoadOn);

#if EL15_ENABLE_ATK_PROTO
    // R2-03: BT binary atk-xtool mutators blocked while USB holds SYST:LOCK; emergency Load OFF allowed
    {
        mock_atk_tx_t sAtkTx = { .iLen = 0 };
        el15_atk_proto_t sAtkLock;
        vEl15AtkInit(&sAtkLock, &g_ctrl, xMockAtkTx, &sAtkTx, 20U);

        uint8_t u8CvMode = 0x09U;
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x03U, &u8CvMode, 1U, 10U);
        assert(g_ctrl.eFunc == EL15_FUNC_CURR); // Blocked!

        float fBadI = 9.0f;
        uint8_t au8BadF[4];
        memcpy(au8BadF, &fBadI, 4U);
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x04U, au8BadF, 4U, 20U);
        assert(fabs(g_ctrl.fCurr_A - 1.5) < 1e-4); // Blocked!

        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x05U, au8BadF, 4U, 30U);
        assert(fabs(g_ctrl.fBatt_A - 9.0) > 0.1); // Blocked!

        const uint8_t au8Hack[4] = { 'H', 'A', 'C', 'K' };
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x06U, au8Hack, 4U, 40U);
        assert(strcmp(g_ctrl.acBleName, "HACK") != 0); // Blocked!

        uint8_t u8AtkOn = 0x04U;
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x09U, &u8AtkOn, 1U, 50U);
        assert(!g_ctrl.bLoadOn); // Load ON blocked!

        uint8_t u8AtkLock = 0x01U; // bit0 = panel_lock
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x09U, &u8AtkLock, 1U, 60U);
        assert(!g_ctrl.bPanelLocked); // Panel lock blocked!

        // bit1 = clear_alarm must also be blocked while USB holds SYST:LOCK
        u16El15CtrlUpdateMeas(&g_ctrl, 65.0, 0.0, 30.0, 0.005, 0U);
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0, 0.0, 30.0, 0.005, 0U);
        assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_OVP) != 0U);
        uint8_t u8AtkClr = 0x02U;
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x09U, &u8AtkClr, 1U, 65U);
        assert((g_ctrl.sSafety.u16LatchedFaults & EL15_FLT_OVP) != 0U);
        exec_scpi_ch(0, "*CLS");
        assert(!bEl15SafetyIsTripped(&g_ctrl.sSafety));

        // USB turns load ON; BT binary 0x09 pure emergency Load OFF (0x00) MUST still succeed
        exec_scpi_ch(0, "INP ON");
        assert(g_ctrl.bLoadOn);
        uint8_t u8AtkOff = 0x00U;
        vFeedAtkFrame(&sAtkLock, 0x0307U, 0x09U, &u8AtkOff, 1U, 70U);
        assert(!g_ctrl.bLoadOn); // P1 emergency OFF succeeded!
    }
#endif

    exec_scpi_ch(0, "SYST:LOCK:REL");
    assert(strcmp(exec_scpi_ch(0, "SYST:LOCK:OWN?"), "NONE") == 0);

    // A-13 & A-14: SYST:BOOT:MODE directly updates g_ctrl.boot_mode; SYST:COMM:BT:FAIL toggles bt_failsafe_off
    exec_scpi("SYST:BOOT:MODE CR");
    assert(g_ctrl.u8BootMode == 3U);
    exec_scpi("SYST:COMM:BT:FAIL OFF");
    assert(!g_ctrl.bBtFailsafeOff && strcmp(exec_scpi("SYST:COMM:BT:FAIL?"), "0") == 0);
    exec_scpi("SYST:COMM:BT:FAIL ON");
    assert(g_ctrl.bBtFailsafeOff);

    // A-21 & A-23 & D-04: scpiT_BOOL finite guard, SYST:HELP? start>=total, bad OTA CRC hex, bad profile name
    exec_scpi("INP NaN");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -104);
    exec_scpi("INP 1e30");
    assert(g_ctrl.bLoadOn);
    exec_scpi("INP OFF");
    assert(strcmp(exec_scpi("SYST:HELP? \"ieee\",300"), "ieee,300,0,13") == 0);
    exec_scpi("PROF:SAV 4,\"BAD\x01NAME\"");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);

    // B-07: vEl15UiRenderTopBarOnly flushes only top 22 rows
    static uint16_t au16Fb[el15LCD_W * el15LCD_H];
    static uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    el15_ui_state_t sUi = { el15SCR_MENU, 0U, NULL, 0U, {0}, {0}, {0}, 0U, NULL, false };
    memset(au16Fb, 0, sizeof(au16Fb));
    vEl15UiRenderTopBarOnly(&sUi, &g_ctrl, au16Strip, vHostFlushFb, au16Fb);
    assert(au16Fb[25U * el15LCD_W] == 0U); // Row 25 untouched!

    printf("[PASS] test_audit_regressions\n");
}

static uint32_t u32TestFnv1a(uint32_t u32H, const void *pvData, size_t xLen)
{
    const uint8_t *pu8 = (const uint8_t *)pvData;
    for (size_t i = 0U; i < xLen; i++) {
        u32H ^= (uint32_t)pu8[i];
        u32H *= 16777619UL;
    }
    return u32H;
}

static double dRefCalEval(const el15_cal_curve_t *psC, double dRaw)
{
    double dX0 = (double)psC->fX[0], dX1 = (double)psC->fX[1], dX2 = (double)psC->fX[2];
    double dY0 = (double)psC->fY[0], dY1 = (double)psC->fY[1], dY2 = (double)psC->fY[2];
    double dM0 = (dY1 - dY0) / (dX1 - dX0);
    double dB0 = dY0 - dM0 * dX0;
    double dM1 = (dY2 - dY1) / (dX2 - dX1);
    double dB1 = dY1 - dM1 * dX1;
    double dVal = (dRaw < dX1) ? (dM0 * dRaw + dB0) : (dM1 * dRaw + dB1);
    return (dVal < 0.0) ? 0.0 : dVal;
}

static uint32_t u32RefCcDac(const el15_cal_t *psCal, double dCurr_A, bool *pbBank2)
{
    const el15_dac_cal_t *psD = &psCal->sDac;
    bool bB2 = (dCurr_A >= (double)el15DAC_BANK2_THRESH_A);
    if (pbBank2) *pbBank2 = bB2;
    if (dCurr_A <= 0.0005) return el15DAC_HARD_OFF;
    double dLow   = bB2 ? (double)psD->fCc2Low_A : (double)psD->fCc1Low_A;
    double dSlope = bB2 ? (double)psD->fCc2Slope : (double)psD->fCc1Slope;
    double dIdeal = 330.0 + (dCurr_A - dLow) * dSlope;
    int32_t iC = (int32_t)lround(dIdeal);
    double dRem = dIdeal - (double)iC;
    int32_t iF = (int32_t)lround(2000.0 + dRem * (double)psD->fFineGain);
    if (iC < 0) iC = 0; else if (iC > 4095) iC = 4095;
    if (iF < 0) iF = 0; else if (iF > 4095) iF = 4095;
    return ((uint32_t)iC & 0xFFFUL) | (((uint32_t)iF & 0xFFFUL) << 16);
}

static uint32_t u32RefCvDac(const el15_cal_t *psCal, double dVolt_V, bool bSense4W)
{
    const el15_dac_cal_t *psD = &psCal->sDac;
    if (dVolt_V < 0.05) return el15DAC_HARD_OFF;
    double dLow   = bSense4W ? (double)psD->fCv4wLow_V : (double)psD->fCv2wLow_V;
    double dSlope = bSense4W ? (double)psD->fCv4wSlope : (double)psD->fCv2wSlope;
    double dIdeal = 330.0 + (dVolt_V - dLow) * dSlope;
    int32_t iC = (int32_t)lround(dIdeal);
    double dRem = dIdeal - (double)iC;
    int32_t iF = (int32_t)lround(2000.0 + dRem * (double)psD->fFineGain);
    if (iC < 0) iC = 0; else if (iC > 4095) iC = 4095;
    if (iF < 0) iF = 0; else if (iF > 4095) iF = 4095;
    return ((uint32_t)iC & 0xFFFUL) | (((uint32_t)iF & 0xFFFUL) << 16);
}

static void test_group_a_accuracy_and_migration(void)
{
    // 1. ADC Calibration sweep (0.05..60.00 V 2W/4W, 0.01..12.00 A Bank1/Bank2) vs double ground truth
    el15_cal_t sCal;
    vEl15CalInitDefaults(&sCal);
    double dMaxV2Err = 0.0, dMaxV4Err = 0.0, dMaxI1Err = 0.0, dMaxI2Err = 0.0;
    for (int i = 0; i <= 1000; i++) {
        double dFrac = (double)i / 1000.0;
        double dRawV2 = (double)sCal.sV2Wire.fX[0] + dFrac * ((double)sCal.sV2Wire.fX[2] - (double)sCal.sV2Wire.fX[0]);
        double dRawV4 = (double)sCal.sV4Wire.fX[0] + dFrac * ((double)sCal.sV4Wire.fX[2] - (double)sCal.sV4Wire.fX[0]);
        double dRawI1 = (double)sCal.sIBank1.fX[0] + dFrac * ((double)sCal.sIBank1.fX[2] - (double)sCal.sIBank1.fX[0]);
        double dRawI2 = (double)sCal.sIBank2.fX[0] + dFrac * ((double)sCal.sIBank2.fX[2] - (double)sCal.sIBank2.fX[0]);
        double eV2 = fabs((double)fEl15CalEval(&sCal.sV2Wire, (float)dRawV2) - dRefCalEval(&sCal.sV2Wire, dRawV2));
        double eV4 = fabs((double)fEl15CalEval(&sCal.sV4Wire, (float)dRawV4) - dRefCalEval(&sCal.sV4Wire, dRawV4));
        double eI1 = fabs((double)fEl15CalEval(&sCal.sIBank1, (float)dRawI1) - dRefCalEval(&sCal.sIBank1, dRawI1));
        double eI2 = fabs((double)fEl15CalEval(&sCal.sIBank2, (float)dRawI2) - dRefCalEval(&sCal.sIBank2, dRawI2));
        if (eV2 > dMaxV2Err) dMaxV2Err = eV2;
        if (eV4 > dMaxV4Err) dMaxV4Err = eV4;
        if (eI1 > dMaxI1Err) dMaxI1Err = eI1;
        if (eI2 > dMaxI2Err) dMaxI2Err = eI2;
    }
    assert(dMaxV2Err <= 1e-4 && dMaxV4Err <= 1e-4);
    assert(dMaxI1Err <= 1e-5 && dMaxI2Err <= 1e-5);

    // 2. DAC Coarse/Vernier sweep (single-bank & dual-bank CC, 2W & 4W CV, trim, re-center)
    int iMaxCcLsb = 0, iMaxCvLsb = 0;
    for (int i = 1; i <= 1200; i++) {
        double dI = (double)i * 0.01;
        bool bB2F = false, bB2D = false;
        uint32_t uF = u32El15CalCcDac(&sCal, (float)dI, &bB2F);
        uint32_t uD = u32RefCcDac(&sCal, dI, &bB2D);
        assert(bB2F == bB2D);
        double dEqF = (double)(uF & 0xFFFUL) + ((double)(uF >> 16) - 2000.0) / (double)sCal.sDac.fFineGain;
        double dEqD = (double)(uD & 0xFFFUL) + ((double)(uD >> 16) - 2000.0) / (double)sCal.sDac.fFineGain;
        int iFineLsb = (int)llround(fabs(dEqF - dEqD) * fabs((double)sCal.sDac.fFineGain));
        if (iFineLsb > iMaxCcLsb) iMaxCcLsb = iFineLsb;
    }
    for (int i = 1; i <= 600; i++) {
        double dV = (double)i * 0.1;
        for (int s4 = 0; s4 <= 1; s4++) {
            uint32_t uF = u32El15CalCvDac(&sCal, (float)dV, s4 != 0);
            uint32_t uD = u32RefCvDac(&sCal, dV, s4 != 0);
            double dEqF = (double)(uF & 0xFFFUL) + ((double)(uF >> 16) - 2000.0) / (double)sCal.sDac.fFineGain;
            double dEqD = (double)(uD & 0xFFFUL) + ((double)(uD >> 16) - 2000.0) / (double)sCal.sDac.fFineGain;
            int iFineLsb = (int)llround(fabs(dEqF - dEqD) * fabs((double)sCal.sDac.fFineGain));
            if (iFineLsb > iMaxCvLsb) iMaxCvLsb = iFineLsb;
        }
    }
    assert(iMaxCcLsb <= 1 && iMaxCvLsb <= 1);
    uint16_t u16NextF = 0U;
    assert(bEl15CalTrimFine(2000U, 0.005f, sCal.sDac.fCc2Slope, sCal.sDac.fFineGain, &u16NextF));
    uint32_t u32Rec = u32El15CalRecenterDac((1000UL | (3950UL << 16)), 0.01f, sCal.sDac.fCc2Slope, sCal.sDac.fFineGain);
    assert((u32Rec >> 16) >= 1950UL && (u32Rec >> 16) <= 2050UL);

    // 3. Long-duration 100-hour Ah / Wh integration at 200 Hz (72,000,000 ticks, dt = 0.005 s)
    // Plus G-02 non-round / low-current battery cases (10h @ 200 Hz) and sweep (1 mA..12 A)
    const struct { float fV; float fI; uint32_t u32Ticks; } akIntCases[] = {
        {  3.70000f,  0.050000f, 72000000UL }, // 100h low-current nominal
        { 48.00000f, 10.000000f, 72000000UL }, // 100h high-power synthetic endurance
        {  3.71234f,  0.0123456f, 7200000UL }, // 10h non-round fractional uA/uW (G-02)
        {  1.21000f,  0.005100f,  7200000UL }, // 10h NiMH 5.1 mA (G-02)
        {  3.60000f,  0.002100f,  7200000UL }, // 10h 2.1 mA micro-drain (G-02)
        {  0.95000f,  0.001000f,  7200000UL }, // 10h 1.0 mA cell floor (G-02)
        { 12.34500f,  1.234560f,  7200000UL }, // 10h mid-range non-round (G-02)
        {  0.95000f, 10.555000f,  7200000UL }, // 10h high-current low-V (G-02)
        { 12.34567f, 12.000000f,  7200000UL }, // 10h max rated current (G-02)
    };
    double dMaxAhPpm = 0.0, dMaxWhPpm = 0.0;
    for (size_t c = 0U; c < sizeof(akIntCases) / sizeof(akIntCases[0]); c++) {
        el15_ctrl_t sC;
        vEl15CtrlInit(&sC, mock_gate_off);
        sC.sSafety.sCfg.fOvp_V = 62.0f;
        sC.sSafety.sCfg.fOcp_A = 12.5f;
        sC.sSafety.sCfg.fOpp_W = 500.0f; // Synthetic 480 W headroom for 48V x 10A case
        sC.bLoadOn = true;
        uint32_t u32PrevAh = 0U, u32PrevUAh = 0U;
        uint64_t u64PrevQRem = 0ULL;
        uint32_t u32N = akIntCases[c].u32Ticks;
        for (uint32_t t = 0U; t < u32N; t++) {
            if (t == u32N - 1U) {
                u32PrevAh = sC.sMeas.u32Charge_Ah;
                u32PrevUAh = sC.sMeas.u32Charge_uAh;
                u64PrevQRem = sC.sMeas.u64ChargeRem_pAs;
            }
            u16El15CtrlUpdateMeas(&sC, akIntCases[c].fV, akIntCases[c].fI, 30.0f, 0.005f, 0U);
        }
        assert(sC.bLoadOn && !bEl15SafetyIsTripped(&sC.sSafety));
        assert(sC.sMeas.u32Charge_Ah > u32PrevAh || sC.sMeas.u32Charge_uAh > u32PrevUAh ||
               sC.sMeas.u64ChargeRem_pAs > u64PrevQRem); // Zero accumulator stall!
        long double ldT_s = (long double)u32N * 0.005L;
        long double ldRefAh = (long double)akIntCases[c].fI * ldT_s / 3600.0L;
        long double ldRefWh = (long double)akIntCases[c].fV * (long double)akIntCases[c].fI * ldT_s / 3600.0L;
        long double ldGotAh = (long double)sC.sMeas.u32Charge_Ah +
                              ((long double)sC.sMeas.u32Charge_uAh +
                               (long double)sC.sMeas.u64ChargeRem_pAs / 3.6e9L) * 1.0e-6L;
        long double ldGotWh = (long double)sC.sMeas.u32Energy_Wh +
                              ((long double)sC.sMeas.u32Energy_uWh +
                               (long double)sC.sMeas.u64EnergyRem_100pWs / 3.6e7L) * 1.0e-6L;
        double dAhPpm = (double)(fabsl(ldGotAh - ldRefAh) / ldRefAh * 1.0e6L);
        double dWhPpm = (double)(fabsl(ldGotWh - ldRefWh) / ldRefWh * 1.0e6L);
        if (dAhPpm > dMaxAhPpm) dMaxAhPpm = dAhPpm;
        if (dWhPpm > dMaxWhPpm) dMaxWhPpm = dWhPpm;
        assert(dAhPpm < 10.0 && dWhPpm < 10.0);
        assert(sC.sMeas.u32Elapsed_s == u32N / 200U && sC.sMeas.u32Elapsed_us == 0U);
    }

    // G-05: Negative / extreme current & NaN dt must never trigger float->uint32 UB
    {
        el15_ctrl_t sCl;
        vEl15CtrlInit(&sCl, mock_gate_off);
        sCl.bLoadOn = true;
        u16El15CtrlUpdateMeas(&sCl, 0.0f, -1.0e12f, 25.0f, 0.005f, 0U);
        assert(sCl.sMeas.u32Charge_Ah == 0U && sCl.sMeas.u32Charge_uAh == 0U && sCl.sMeas.u64ChargeRem_pAs == 0ULL);
        u16El15CtrlUpdateMeas(&sCl, 12.0f, 1.0f, 25.0f, NAN, 0U);
        assert(sCl.sMeas.u32Elapsed_s == 0U);
    }

    // G-03: Exact integer SCPI replies for MEAS:AHO?, WHO?, ETIM? (no FP32 rounding > 2^24)
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    g_ctrl.sMeas.u32Charge_Ah = 20U; g_ctrl.sMeas.u32Charge_uAh = 123456U;
    g_ctrl.sMeas.u32Energy_Wh = 48000U; g_ctrl.sMeas.u32Energy_uWh = 987654U;
    g_ctrl.sMeas.u32Elapsed_s = 359999U; g_ctrl.sMeas.u32Elapsed_us = 990000U;
    assert(strcmp(exec_scpi("MEAS:AHO?"), "20.123456") == 0);
    assert(strcmp(exec_scpi("MEAS:WHO?"), "48000.987654") == 0);
    assert(strcmp(exec_scpi("MEAS:ETIM?"), "359999.99") == 0);

    // 4. SCPI Setpoint & Unit Scaling Round-Trip + G-01 SI-prefix MIN/MAX boundaries
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    double dMaxScpiIErr = 0.0, dMaxScpiVErr = 0.0, dMaxScpiRErr = 0.0, dMaxScpiPErr = 0.0;
    const double adI[] = { 0.0001, 0.0125, 0.2500, 1.2345, 5.5555, 12.0000 };
    const double adV[] = { 0.100, 1.250, 3.700, 12.345, 48.000, 60.000 };
    const double adR[] = { 0.1, 1.25, 10.5, 470.25, 2500.0, 7500.0 };
    const double adP[] = { 0.001, 0.500, 12.345, 75.125, 150.000 };
    char acCmd[64];
    for (size_t i = 0U; i < sizeof(adI) / sizeof(adI[0]); i++) {
        snprintf(acCmd, sizeof(acCmd), "CURR %.4f", adI[i]);
        exec_scpi(acCmd);
        double dGot = strtod(exec_scpi("CURR?"), NULL);
        double dErr = fabs(dGot - adI[i]);
        if (dErr > dMaxScpiIErr) dMaxScpiIErr = dErr;
        assert(dErr <= 1e-4);
    }
    for (size_t i = 0U; i < sizeof(adV) / sizeof(adV[0]); i++) {
        snprintf(acCmd, sizeof(acCmd), "VOLT %.3f", adV[i]);
        exec_scpi(acCmd);
        double dGot = strtod(exec_scpi("VOLT?"), NULL);
        double dErr = fabs(dGot - adV[i]);
        if (dErr > dMaxScpiVErr) dMaxScpiVErr = dErr;
        assert(dErr <= 1e-3);
    }
    for (size_t i = 0U; i < sizeof(adR) / sizeof(adR[0]); i++) {
        snprintf(acCmd, sizeof(acCmd), "RES %.2f", adR[i]);
        exec_scpi(acCmd);
        double dGot = strtod(exec_scpi("RES?"), NULL);
        double dErr = fabs(dGot - adR[i]);
        if (dErr > dMaxScpiRErr) dMaxScpiRErr = dErr;
        assert(dErr <= 1e-2);
    }
    exec_scpi("RES 7499.1");
    assert(strcmp(exec_scpi("RES?"), "7499.10") == 0);
    for (size_t i = 0U; i < sizeof(adP) / sizeof(adP[0]); i++) {
        snprintf(acCmd, sizeof(acCmd), "POW %.3f", adP[i]);
        exec_scpi(acCmd);
        double dGot = strtod(exec_scpi("POW?"), NULL);
        double dErr = fabs(dGot - adP[i]);
        if (dErr > dMaxScpiPErr) dMaxScpiPErr = dErr;
        assert(dErr <= 1e-3);
    }
    // G-01: Every scpiPF_MMD REAL parameter at MIN & MAX in base unit and m/u/k SI prefixes
    const char *akSiBounds[] = {
        "VOLT 0.1V",       "VOLT 100mV",       "VOLT 60V",          "VOLT 60000mV",
        "CURR 0A",         "CURR 12A",         "CURR 12000mA",      "CURR 12000000uA",
        "CURR:PROT 0.1A",  "CURR:PROT 100mA",  "CURR:PROT 12.5A",   "CURR:PROT 12500mA",
        "VOLT:PROT 0.5V",  "VOLT:PROT 500mV",  "VOLT:PROT 62V",     "VOLT:PROT 62000mV",
        "POW 0W",          "POW 150W",         "POW 150000mW",
        "POW:PROT 0.5W",   "POW:PROT 500mW",   "POW:PROT 153W",     "POW:PROT 153000mW",
        "RES 0.1OHM",      "RES 7500OHM",      "RES 7.5kOhm",
        "BATT:LEV 0.05A",  "BATT:LEV 50mA",    "BATT:LEV 12000mA",
        "BATT:CUT 0.1V",   "BATT:CUT 100mV",   "BATT:CUT 60000mV",
        "DCR:I1 50mA",     "DCR:I1 12000mA",   "DCR:I2 50mA",       "DCR:I2 12000mA",
        "VOLT:OFF 0mV",    "VOLT:OFF 60000mV",
    };
    exec_scpi("*CLS");
    for (size_t i = 0U; i < sizeof(akSiBounds) / sizeof(akSiBounds[0]); i++) {
        exec_scpi(akSiBounds[i]);
        assert(strncmp(exec_scpi("SYST:ERR?"), "0,", 2) == 0);
    }
    // SI prefixes + MIN/MAX/DEF
    exec_scpi("VOLT 500mV");   assert(fabs(strtod(exec_scpi("VOLT?"), NULL) - 0.5) <= 1e-3);
    exec_scpi("CURR 250mA");   assert(fabs(strtod(exec_scpi("CURR?"), NULL) - 0.25) <= 1e-4);
    exec_scpi("CURR 50000uA"); assert(fabs(strtod(exec_scpi("CURR?"), NULL) - 0.05) <= 1e-4);
    exec_scpi("RES 2.5kOhm");  assert(fabs(strtod(exec_scpi("RES?"), NULL) - 2500.0) <= 1e-2);
    exec_scpi("CURR MIN");     assert(fabs(strtod(exec_scpi("CURR?"), NULL) - 0.0) <= 1e-4);
    exec_scpi("CURR MAX");     assert(fabs(strtod(exec_scpi("CURR?"), NULL) - 12.0) <= 1e-4);
    exec_scpi("CURR DEF");     assert(fabs(strtod(exec_scpi("CURR?"), NULL) - 0.0) <= 1e-4);
    exec_scpi("VOLT MIN");     assert(fabs(strtod(exec_scpi("VOLT?"), NULL) - 0.1) <= 1e-3);
    exec_scpi("VOLT MAX");     assert(fabs(strtod(exec_scpi("VOLT?"), NULL) - 60.0) <= 1e-3);
    exec_scpi("VOLT DEF");     assert(fabs(strtod(exec_scpi("VOLT?"), NULL) - 60.0) <= 1e-3);
    exec_scpi("RES MIN");      assert(fabs(strtod(exec_scpi("RES?"), NULL) - 0.1) <= 1e-2);
    exec_scpi("RES MAX");      assert(fabs(strtod(exec_scpi("RES?"), NULL) - 7500.0) <= 1e-2);
    exec_scpi("RES DEF");      assert(fabs(strtod(exec_scpi("RES?"), NULL) - 7500.0) <= 1e-2);
    exec_scpi("POW MAX");      assert(fabs(strtod(exec_scpi("POW?"), NULL) - 150.0) <= 1e-3);

    // G-05: scpiT_INT rejects values beyond exact FP32 integer ceiling (2^24) cleanly
    exec_scpi("SYST:DIAG ON");
    exec_scpi("DIAG:KEY 20000000");
    assert(strncmp(exec_scpi("SYST:ERR?"), "-222,", 5) == 0);
    exec_scpi("SYST:DIAG OFF");

    // G-04: Host test of target freestanding el15_libc_min.c strtof & vsnprintf %f guard
    double dMaxStrtofV = 0.0, dMaxStrtofI = 0.0;
    for (int k = 0; k <= 1200; k++) {
        char acNum[24], *pcEnd = NULL;
        snprintf(acNum, sizeof(acNum), "%.4f", (double)k * 0.01);
        float fGot = fEl15TargetStrtof(acNum, &pcEnd);
        assert(pcEnd && *pcEnd == '\0');
        double dErr = fabs((double)fGot - (double)k * 0.01);
        if (dErr > dMaxStrtofI) dMaxStrtofI = dErr;
        assert(dErr <= 2.0e-6);
    }
    for (int k = 0; k <= 1200; k++) {
        char acNum[24], *pcEnd = NULL;
        snprintf(acNum, sizeof(acNum), "%.3f", (double)k * 0.05);
        float fGot = fEl15TargetStrtof(acNum, &pcEnd);
        assert(pcEnd && *pcEnd == '\0');
        double dErr = fabs((double)fGot - (double)k * 0.05);
        if (dErr > dMaxStrtofV) dMaxStrtofV = dErr;
        assert(dErr <= 6.0e-6);
    }
    const char *akLits[] = { "0.05", "0.1", "12.0", "12.5", "60.0", "62.0", "150.0", "153.0", "7500.0" };
    for (size_t i = 0U; i < sizeof(akLits) / sizeof(akLits[0]); i++) {
        char *e1 = NULL, *e2 = NULL;
        float fTgt = fEl15TargetStrtof(akLits[i], &e1);
        float fRef = strtof(akLits[i], &e2);
        assert(fabsf(fTgt - fRef) <= 1e-6f * fmaxf(1.0f, fabsf(fRef)));
    }
    char acFmtGuard[32];
    (void)iEl15TargetSnprintf(acFmtGuard, sizeof(acFmtGuard), "%s:%.2f:%d", "OK", 1.25, 42);
    assert(strcmp(acFmtGuard, "OK:?:42") == 0);

    // 5. Help Text Fidelity (100% exact FNV-1a match across all 9 SCPI topics DIAG OFF/ON + 54 focus cards)
    uint32_t u32ScpiHash = 2166136261UL;
    uint32_t u32ScpiLinesOff = 0U, u32ScpiLinesOn = 0U;
    for (int d = 0; d < 2; d++) {
        bool bDiag = (d != 0);
        for (uint8_t t = 0U; t < u8El15HelpTopicCount(); t++) {
            const el15_help_topic_t *psT = psEl15HelpTopic(t);
            uint8_t u8N = u8El15HelpVisibleCount(t, bDiag);
            if (bDiag) u32ScpiLinesOn += u8N; else u32ScpiLinesOff += u8N;
            for (uint8_t i = 0U; i < u8N; i++) {
                uint8_t u8Sty = 0U;
                char acLine[160], acFmt[192];
                size_t xN = xEl15HelpVisibleLine(t, bDiag, i, &u8Sty, acLine, sizeof(acLine));
                assert(xN > 0U && xN < sizeof(acLine) && acLine[xN] == '\0');
                int iLen = snprintf(acFmt, sizeof(acFmt), "%s:%u:%s\n", psT->pcId, (unsigned)u8Sty, acLine);
                assert(iLen > 0 && (size_t)iLen < sizeof(acFmt));
                u32ScpiHash = u32TestFnv1a(u32ScpiHash, acFmt, (size_t)iLen);
            }
        }
    }
    assert(u32ScpiHash == el15HELP_SCPI_FNV1A && u32ScpiHash == 0x581AEC85UL);
    assert(u32ScpiLinesOn > u32ScpiLinesOff); // DIAG commands hidden when DIAG OFF

    uint32_t u32FocusHash = 2166136261UL;
    assert(u8El15HelpFocusCardCount() == 55U);
    for (uint8_t c = 0U; c < u8El15HelpFocusCardCount(); c++) {
        char acCard[256];
        const char *pcBody = NULL;
        size_t xN = xEl15HelpFocusCard(c, acCard, sizeof(acCard), &pcBody);
        assert(xN > 0U && xN < sizeof(acCard) && pcBody != NULL && pcBody > acCard);
        size_t xTitleLen = (size_t)(pcBody - acCard - 1);
        size_t xBodyLen  = strlen(pcBody);
        u32FocusHash = u32TestFnv1a(u32FocusHash, acCard, xTitleLen);
        uint8_t u8Tab = (uint8_t)'\t';
        u32FocusHash = u32TestFnv1a(u32FocusHash, &u8Tab, 1U);
        u32FocusHash = u32TestFnv1a(u32FocusHash, pcBody, xBodyLen);
        uint8_t u8Nl = (uint8_t)'\n';
        u32FocusHash = u32TestFnv1a(u32FocusHash, &u8Nl, 1U);
    }
    assert(u32FocusHash == el15HELP_FOCUS_FNV1A && u32FocusHash == 0x90A9B1C5UL);
    // Tiny-buffer truncation guard under ASan/UBSan
    char acTiny[5];
    const char *pcTinyBody = NULL;
    assert(xEl15HelpVisibleLine(0U, true, 0U, NULL, acTiny, sizeof(acTiny)) == 4U && acTiny[4] == '\0');
    assert(xEl15HelpFocusCard(0U, acTiny, sizeof(acTiny), &pcTinyBody) == 4U && acTiny[4] == '\0');

    // 6. Legacy ELS2 (double) -> ELS3 (float) Settings Migration on strict NOR Flash simulator
    typedef struct {
        uint32_t u32Magic;
        uint32_t u32Reserved;
        double   dOvp_V, dOcp_A, dOpp_W, dOtp_degC, dUvp_V;
        double   dCurr_A, dVolt_V, dRes_Ohm, dPow_W, dBatt_A, dBattCut_V, dDcrI1_A, dDcrI2_A;
        uint32_t u32DimDelay_ms, u32SleepDelay_ms;
        char     acBleName[12];
        uint8_t  u8UvpEnabled, u8ActiveLvl, u8DimLvl, u8BtEnabled;
        uint8_t  u8RemoteSense, u8BuzzerLvl, u8BootMode, u8BtFailsafeOff;
        uint32_t u32Crc32;
    } legacy_els2_t;
    assert(sizeof(legacy_els2_t) == 144U);

    static mock_nor_t sMigNor;
    memset(sMigNor.au8Mem, 0xFF, sizeof(sMigNor.au8Mem));
    el15_blkdev_t sMigDev = { xNorRd, xNorWr, xNorEr, &sMigNor, 2048U, 64U };
    el15_storage_t sMigSt;
    assert(xEl15StorageMount(&sMigSt, &sMigDev, true) == 0);

    legacy_els2_t sV2;
    memset(&sV2, 0, sizeof(sV2));
    sV2.u32Magic = el15SETTINGS_MAGIC_V2;
    sV2.dOvp_V = 42.5; sV2.dOcp_A = 8.75; sV2.dOpp_W = 125.0; sV2.dOtp_degC = 72.5; sV2.dUvp_V = 2.85;
    sV2.dCurr_A = 1.2345; sV2.dVolt_V = 12.345; sV2.dRes_Ohm = 47.25; sV2.dPow_W = 35.5;
    sV2.dBatt_A = 0.75; sV2.dBattCut_V = 3.05; sV2.dDcrI1_A = 0.5; sV2.dDcrI2_A = 2.5;
    sV2.u32DimDelay_ms = 45000U; sV2.u32SleepDelay_ms = 300000U;
    strcpy(sV2.acBleName, "EL15-BENCH");
    sV2.u8UvpEnabled = 1U; sV2.u8ActiveLvl = 8U; sV2.u8DimLvl = 2U; sV2.u8BtEnabled = 1U;
    sV2.u8RemoteSense = 1U; sV2.u8BuzzerLvl = 1U; sV2.u8BootMode = 2U; sV2.u8BtFailsafeOff = 0U;
    sV2.u32Crc32 = u32El15Crc32(&sV2, offsetof(legacy_els2_t, u32Crc32));

    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = sMigSt.au8FileBuf;
    assert(lfs_file_opencfg(&sMigSt.sLfs, &sFile, "/cfg/settings.bin",
                            LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &sFc) == LFS_ERR_OK);
    assert(lfs_file_write(&sMigSt.sLfs, &sFile, &sV2, sizeof(sV2)) == (lfs_ssize_t)sizeof(sV2));
    assert(lfs_file_close(&sMigSt.sLfs, &sFile) == LFS_ERR_OK);

    vEl15StorageUnmount(&sMigSt);
    assert(xEl15StorageMount(&sMigSt, &sMigDev, false) == 0);
    el15_settings_t sLoaded;
    assert(xEl15StorageLoadSettings(&sMigSt, &sLoaded) == 0);
    assert(sLoaded.u32Magic == el15SETTINGS_MAGIC);
    assert(fabsf(sLoaded.fOvp_V - 42.5f) < 1e-4f && fabsf(sLoaded.fOcp_A - 8.75f) < 1e-4f);
    assert(fabsf(sLoaded.fOpp_W - 125.0f) < 1e-4f && fabsf(sLoaded.fOtp_degC - 72.5f) < 1e-4f);
    assert(fabsf(sLoaded.fUvp_V - 2.85f) < 1e-4f && fabsf(sLoaded.fCurr_A - 1.2345f) < 1e-4f);
    assert(fabsf(sLoaded.fVolt_V - 12.345f) < 1e-4f && fabsf(sLoaded.fRes_Ohm - 47.25f) < 1e-4f);
    assert(fabsf(sLoaded.fPow_W - 35.5f) < 1e-4f && fabsf(sLoaded.fBatt_A - 0.75f) < 1e-4f);
    assert(fabsf(sLoaded.fBattCut_V - 3.05f) < 1e-4f && fabsf(sLoaded.fDcrI1_A - 0.5f) < 1e-4f);
    assert(fabsf(sLoaded.fDcrI2_A - 2.5f) < 1e-4f);
    assert(sLoaded.u32DimDelay_ms == 45000U && sLoaded.u32SleepDelay_ms == 300000U);
    assert(strcmp(sLoaded.acBleName, "EL15-BENCH") == 0);
    assert(sLoaded.u8UvpEnabled == 1U && sLoaded.u8ActiveLvl == 8U && sLoaded.u8DimLvl == 2U &&
           sLoaded.u8BtEnabled == 1U && sLoaded.u8RemoteSense == 1U && sLoaded.u8BuzzerLvl == 1U &&
           sLoaded.u8BootMode == 2U && sLoaded.u8BtFailsafeOff == 0U);

    // Re-save as ELS3 and verify clean reload
    assert(xEl15StorageSaveSettings(&sMigSt, &sLoaded) == 0);
    vEl15StorageUnmount(&sMigSt);
    assert(xEl15StorageMount(&sMigSt, &sMigDev, false) == 0);
    el15_settings_t sV3Reload;
    assert(xEl15StorageLoadSettings(&sMigSt, &sV3Reload) == 0);
    assert(sV3Reload.u32Magic == el15SETTINGS_MAGIC && fabsf(sV3Reload.fCurr_A - 1.2345f) < 1e-4f);

    // Corrupted ELS2 CRC32 must be rejected (-4)
    sV2.u32Crc32 ^= 0x00000001UL;
    assert(lfs_file_opencfg(&sMigSt.sLfs, &sFile, "/cfg/settings.bin",
                            LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &sFc) == LFS_ERR_OK);
    assert(lfs_file_write(&sMigSt.sLfs, &sFile, &sV2, sizeof(sV2)) == (lfs_ssize_t)sizeof(sV2));
    assert(lfs_file_close(&sMigSt.sLfs, &sFile) == LFS_ERR_OK);
    assert(xEl15StorageLoadSettings(&sMigSt, &sV3Reload) == -4);
    // G-03: Verify exact 1-LSB integer formatting in DATA:LOG:SESS? above 2^24 uAh/uWh & negative signed fields
    el15_sess_rec_t sBigRec = { 9999U, -12345, 20000, 20123456U, 98765432U, -525, 0x05U, 0U };
    assert(xEl15StorageAppendSession(&sMigSt, sBigRec) == 0);
    el15_ota_t sMigOta;
    vEl15OtaInit(&sMigOta, &sMigSt);
    vEl15ScpiBindStorage(&sMigSt, &sMigOta);
    assert(strcmp(exec_scpi("DATA:LOG:SESS? 0"),
                  "9999,-1.2345,2.0000,20.123456,98.765432,-5.25,0x05") == 0);
    vEl15StorageUnmount(&sMigSt);

    printf("[PASS] test_group_a_accuracy_and_migration "
           "(ADC maxV=%.6fV maxI=%.7fA | DAC maxLsb=%d/%d | 9-case Ah=%.3fppm Wh=%.3fppm | "
           "SCPI max=%.6fA/%.5fV/%.4fOhm/%.5fW | strtof=%.2fuV/%.2fuA | Help FNV=0x%08X/0x%08X)\n",
           (dMaxV2Err > dMaxV4Err ? dMaxV2Err : dMaxV4Err),
           (dMaxI1Err > dMaxI2Err ? dMaxI1Err : dMaxI2Err),
           iMaxCcLsb, iMaxCvLsb, dMaxAhPpm, dMaxWhPpm,
           dMaxScpiIErr, dMaxScpiVErr, dMaxScpiRErr, dMaxScpiPErr,
           dMaxStrtofV * 1e6, dMaxStrtofI * 1e6,
           (unsigned)u32ScpiHash, (unsigned)u32FocusHash);
}

// P1-guarded 152-sector (304 KiB, matching AT32F403A el15FLASH_LFS_SECTORS) NOR simulator
// Asserts !psGuardCtrl->load_on on EVERY Flash program/erase call and counts exact ops.
typedef struct {
    uint8_t            au8Mem[152U * 2048U];
    uint32_t           u32ProgCnt;
    uint32_t           u32EraseCnt;
    int32_t            i32FailProgAfter; // < 0: disabled; >= 0: fail pfProg when countdown reaches 0
    const el15_ctrl_t *psGuardCtrl;
} guarded_nor_t;

static int xGuardNorRd(uint32_t u32Blk, uint32_t u32Off, void *pvBuf, uint32_t u32Len, void *pvCtx)
{
    guarded_nor_t *psN = (guarded_nor_t *)pvCtx;
    assert(u32Blk < 152U && u32Off + u32Len <= 2048U);
    memcpy(pvBuf, &psN->au8Mem[u32Blk * 2048U + u32Off], u32Len);
    return 0;
}

static int xGuardNorWr(uint32_t u32Blk, uint32_t u32Off, const void *pvBuf, uint32_t u32Len, void *pvCtx)
{
    guarded_nor_t *psN = (guarded_nor_t *)pvCtx;
    assert(psN->psGuardCtrl == NULL || !psN->psGuardCtrl->bLoadOn); // P1 HARD INVARIANT
    assert(u32Blk < 152U && u32Off + u32Len <= 2048U);
    if (psN->i32FailProgAfter == 0) {
        return -1; // Injected NOR write error (P3-F3 test)
    }
    if (psN->i32FailProgAfter > 0) {
        psN->i32FailProgAfter--;
    }
    const uint8_t *pu8Src = (const uint8_t *)pvBuf;
    uint8_t *pu8Dst = &psN->au8Mem[u32Blk * 2048U + u32Off];
    for (uint32_t i = 0U; i < u32Len; i++) {
        assert((pu8Src[i] & ~pu8Dst[i]) == 0U);
        pu8Dst[i] &= pu8Src[i];
    }
    psN->u32ProgCnt++;
    return 0;
}

static int xGuardNorEr(uint32_t u32Blk, void *pvCtx)
{
    guarded_nor_t *psN = (guarded_nor_t *)pvCtx;
    assert(psN->psGuardCtrl == NULL || !psN->psGuardCtrl->bLoadOn); // P1 HARD INVARIANT
    assert(u32Blk < 152U);
    memset(&psN->au8Mem[u32Blk * 2048U], 0xFF, 2048U);
    psN->u32EraseCnt++;
    return 0;
}

static void test_session_log_producer(void)
{
    static guarded_nor_t sNor;
    static el15_sess_log_t sLog;
    el15_storage_t sSt;
    el15_ota_t sOta;

    memset(sNor.au8Mem, 0xFF, sizeof(sNor.au8Mem));
    sNor.u32ProgCnt       = 0U;
    sNor.u32EraseCnt      = 0U;
    sNor.i32FailProgAfter = -1;
    sNor.psGuardCtrl      = &g_ctrl;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    el15_blkdev_t sDev = { xGuardNorRd, xGuardNorWr, xGuardNorEr, &sNor, 2048U, 152U };
    assert(xEl15StorageMount(&sSt, &sDev, true) == 0);
    vEl15OtaInit(&sOta, &sSt);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    vEl15ScpiBindStorage(&sSt, &sOta);
    vEl15SessLogInit(&sLog);

    // 1. P1 hard gate: ZERO pfProg / pfErase while load_on == true + direct flush refusal
    uint32_t u32Er0 = sNor.u32EraseCnt, u32Pr0 = sNor.u32ProgCnt;
    g_ctrl.fCurr_A = 1.0f;
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    for (uint32_t s = 0U; s < 60U; s++) {
        for (uint32_t k = 0U; k < 200U; k++) {
            u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 35.0f, 0.005f, 0U);
        }
        vEl15SessLogTick(&sLog, &g_ctrl, 1000U + s * 1000U);
    }
    // Force flush attempt while load_on == true -> MUST return 0 and perform 0 Flash ops
    sLog.bFlushPending = true;
    assert(xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 0);
    sLog.bFlushPending = false;
    // P3-F2: DATA:LOG:CLE while load_on == true MUST return -221 and perform 0 NOR ops
    exec_scpi("*CLS");
    exec_scpi("DATA:LOG:CLE");
    assert(strncmp(exec_scpi("SYST:ERR?"), "-221,", 5) == 0);
    assert(sNor.u32EraseCnt == u32Er0 && sNor.u32ProgCnt == u32Pr0);
    assert(sLog.u16Count == 60U && sSt.u32SessCount == 0U);

    // End 60 s run via INP OFF -> flush 61 records (60 periodic + 1 exact summary)
    exec_scpi("INP OFF");
    assert(!g_ctrl.bLoadOn);
    vEl15SessLogTick(&sLog, &g_ctrl, 61000U);
    assert(sLog.bFlushPending && sLog.u16Count == 61U);
    u32Er0 = sNor.u32EraseCnt; u32Pr0 = sNor.u32ProgCnt;
    int iFlushed60 = xEl15SessLogFlush(&sLog, &g_ctrl, &sSt);
    uint32_t u32Er60 = sNor.u32EraseCnt - u32Er0;
    uint32_t u32Pr60 = sNor.u32ProgCnt  - u32Pr0;
    assert(iFlushed60 == 61 && sSt.u32SessCount == 61U && !sLog.bFlushPending);

    // Verify exact summary record from integer counters via storage API & DATA:LOG:SESS?
    el15_sess_rec_t sRec;
    assert(xEl15StorageReadSession(&sSt, 60U, &sRec) == 0);
    assert((sRec.u8Flags & el15SESS_FLG_SUMMARY) != 0U && (sRec.u8Flags & el15SESS_FLG_LOAD_ON) == 0U);
    assert(sRec.u32Ah_uAh == (g_ctrl.sMeas.u32Charge_Ah * 1000000UL + g_ctrl.sMeas.u32Charge_uAh));
    assert(sRec.u32Wh_uWh == (g_ctrl.sMeas.u32Energy_Wh * 1000000UL + g_ctrl.sMeas.u32Energy_uWh));
    assert(sRec.u32Ah_uAh == 16666U && sRec.u32Wh_uWh == 200000U); // 1A*60s/3600 = 16666.67 uAh, 12W*60s/3600 = 200000 uWh
    assert(strcmp(exec_scpi("DATA:LOG:SESS? 60"), "61000,12.0000,1.0000,0.016666,0.200000,35.00,0x08") == 0);

    // 2. Adaptive 2:1 decimation over a 10-hour (36,000 s) run with bounded RAM (<= 256 recs) & 0 Flash writes during run
    assert(xEl15StorageClearSession(&sSt) == 0);
    vEl15CtrlReset(&g_ctrl);
    vEl15CtrlSetOpMode(&g_ctrl, EL15_OPMODE_BATT);
    g_ctrl.fBatt_A = 1.0f;
    g_ctrl.fBattCutoff_V = 3.0f;
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    u32Er0 = sNor.u32EraseCnt; u32Pr0 = sNor.u32ProgCnt;
    for (uint32_t s = 0U; s <= 36000U; s++) {
        // 1 s step integration into exact integer counters
        u16El15CtrlUpdateMeas(&g_ctrl, 3.7f, 0.1f, 32.0f, 1.0f, 0U);
        vEl15SessLogTick(&sLog, &g_ctrl, s * 1000U);
        assert(sLog.u16Count < el15SESS_BUF_CAP); // Final slot always reserved for summary!
    }
    assert(sNor.u32EraseCnt == u32Er0 && sNor.u32ProgCnt == u32Pr0); // ZERO Flash I/O over 10 hours!
    assert(sLog.u32Period_ms == 256000U); // 1s -> 2s -> 4s -> 8s -> 16s -> 32s -> 64s -> 128s -> 256s
    // Trigger (a): BATT cutoff completion (< 3.0 V -> load_on = false)
    u16El15CtrlUpdateMeas(&g_ctrl, 2.95f, 0.1f, 32.0f, 0.005f, 0U);
    assert(!g_ctrl.bLoadOn && g_ctrl.bBattCutoffEvent);
    vEl15SessLogTick(&sLog, &g_ctrl, 36001000U);
    assert(sLog.bFlushPending && sLog.u16Count <= el15SESS_BUF_CAP);
    uint16_t u16DecN = sLog.u16Count;
    u32Er0 = sNor.u32EraseCnt; u32Pr0 = sNor.u32ProgCnt;
    int iFlushed10h = xEl15SessLogFlush(&sLog, &g_ctrl, &sSt);
    uint32_t u32Er10h = sNor.u32EraseCnt - u32Er0;
    uint32_t u32Pr10h = sNor.u32ProgCnt  - u32Pr0;
    assert(iFlushed10h == (int)u16DecN && sSt.u32SessCount == (uint32_t)u16DecN);
    // Verify monotonic timestamps from start (0 ms) to end (36,001,000 ms) & exact uniform stride
    el15_sess_rec_t sPrev, sCur;
    assert(xEl15StorageReadSession(&sSt, 0U, &sPrev) == 0 && sPrev.u32Time_ms == 0U);
    for (uint32_t i = 1U; i < sSt.u32SessCount; i++) {
        assert(xEl15StorageReadSession(&sSt, i, &sCur) == 0);
        assert(sCur.u32Time_ms > sPrev.u32Time_ms);
        if (i + 1U < sSt.u32SessCount) {
            assert((sCur.u32Time_ms - sPrev.u32Time_ms) == 256000U);
        } else {
            assert((sCur.u8Flags & el15SESS_FLG_SUMMARY) != 0U && sCur.u32Time_ms == 36001000U);
        }
        sPrev = sCur;
    }

    // 3. UINT32_MAX saturation edge case (no modulo-2^32 wraparound)
    assert(xEl15StorageClearSession(&sSt) == 0);
    vEl15CtrlReset(&g_ctrl);
    g_ctrl.sMeas.fVolt_V = 0.0f; g_ctrl.sMeas.fCurr_A = 0.0f; g_ctrl.sMeas.fTemp_degC = 25.0f;
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    g_ctrl.sMeas.u32Charge_Ah = 4294U; g_ctrl.sMeas.u32Charge_uAh = 967295U; // Exact UINT32_MAX boundary
    g_ctrl.sMeas.u32Energy_Wh = 5000U; g_ctrl.sMeas.u32Energy_uWh = 123456U; // Overflow > UINT32_MAX
    vEl15SessLogTick(&sLog, &g_ctrl, 1000U);
    g_ctrl.sMeas.u32Charge_Ah = 4295U; g_ctrl.sMeas.u32Charge_uAh = 0U;      // Overflow by +1 uAh -> saturates!
    xEl15CtrlSetLoad(&g_ctrl, false);
    vEl15SessLogTick(&sLog, &g_ctrl, 1500U);
    u32Er0 = sNor.u32EraseCnt; u32Pr0 = sNor.u32ProgCnt;
    assert(xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 2);
    uint32_t u32Er2 = sNor.u32EraseCnt - u32Er0;
    uint32_t u32Pr2 = sNor.u32ProgCnt  - u32Pr0;
    assert(xEl15StorageReadSession(&sSt, 0U, &sRec) == 0 && sRec.u32Ah_uAh == UINT32_MAX && sRec.u32Wh_uWh == UINT32_MAX);
    assert(xEl15StorageReadSession(&sSt, 1U, &sRec) == 0 && sRec.u32Ah_uAh == UINT32_MAX && sRec.u32Wh_uWh == UINT32_MAX);
    assert(strcmp(exec_scpi("DATA:LOG:SESS? 1"), "1500,0.0000,0.0000,4294.967295,4294.967295,25.00,0x08") == 0);

    // 4. All remaining flush triggers (b) DCR completion, (c) Fault trip, (d) INP OFF (tested above), (e) *RST, (f) Failsafe drop
    // Trigger (b): DCR completion (load_on ON -> pulse completes -> gate OFF -> flush)
    vEl15CtrlReset(&g_ctrl);
    vEl15CtrlSetOpMode(&g_ctrl, EL15_OPMODE_DCR);
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    vEl15SessLogTick(&sLog, &g_ctrl, 2000U);
    u16El15CtrlUpdateMeas(&g_ctrl, 3.65f, 1.0f, 30.0f, 0.25f, 0U);
    mock_gate_off(); // DCR phase 2 auto-OFF
    vEl15SessLogTick(&sLog, &g_ctrl, 2520U);
    assert(sLog.bFlushPending && xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 2);

    // Trigger (c): Protection fault (OVP -> gate_off_cb forces load_on=false FIRST -> flush with FAULT|SUMMARY)
    vEl15CtrlReset(&g_ctrl);
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    vEl15SessLogTick(&sLog, &g_ctrl, 3000U);
    assert((u16El15CtrlUpdateMeas(&g_ctrl, 65.0f, 1.0f, 30.0f, 0.005f, 0U) & EL15_FLT_OVP) != 0U);
    assert(!g_ctrl.bLoadOn); // P1: load forced OFF before flush!
    vEl15SessLogTick(&sLog, &g_ctrl, 3005U);
    assert(sLog.bFlushPending && xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 2);
    assert(xEl15StorageReadSession(&sSt, sSt.u32SessCount - 1U, &sRec) == 0);
    assert((sRec.u8Flags & (el15SESS_FLG_FAULT | el15SESS_FLG_SUMMARY)) == (el15SESS_FLG_FAULT | el15SESS_FLG_SUMMARY));
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 0.0f, 30.0f, 0.005f, 0U);
    vEl15SafetyClear(&g_ctrl.sSafety);

    // Trigger (e): *RST preserves pre-*RST exact Ah/Wh in run-end summary!
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    g_ctrl.sMeas.u32Charge_Ah = 1U; g_ctrl.sMeas.u32Charge_uAh = 234567U;
    g_ctrl.sMeas.u32Energy_Wh = 12U; g_ctrl.sMeas.u32Energy_uWh = 345678U;
    vEl15SessLogTick(&sLog, &g_ctrl, 4000U);
    exec_scpi("*RST");
    assert(!g_ctrl.bLoadOn && g_ctrl.sMeas.u32Charge_Ah == 0U && g_ctrl.sMeas.u32Charge_uAh == 0U);
    vEl15SessLogTick(&sLog, &g_ctrl, 4010U);
    assert(sLog.bFlushPending && xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 2);
    assert(xEl15StorageReadSession(&sSt, sSt.u32SessCount - 1U, &sRec) == 0);
    assert(sRec.u32Ah_uAh == 1234567U && sRec.u32Wh_uWh == 12345678U && (sRec.u8Flags & el15SESS_FLG_SUMMARY));

    // Trigger (f): Remote USB/BT failsafe drop
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn && g_ctrl.bLoadStartedRemote);
    vEl15SessLogTick(&sLog, &g_ctrl, 5000U);
    if (g_ctrl.bLoadOn && g_ctrl.bBtFailsafeOff && g_ctrl.bLoadStartedRemote) mock_gate_off();
    assert(!g_ctrl.bLoadOn);
    vEl15SessLogTick(&sLog, &g_ctrl, 5050U);
    assert(sLog.bFlushPending && xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 2);

    // 5. Circular rotation across el15LOG_MAX_SESSION_REC (2048) + full-buffer 256-rec wear check + CRC-8 readback
    assert(xEl15StorageClearSession(&sSt) == 0);
    uint32_t u32Er256 = 0U, u32Pr256 = 0U;
    for (uint32_t b = 0U; b < 9U; b++) { // 9 * 256 = 2304 > 2048 -> rotates once to /log/session.old!
        vEl15CtrlReset(&g_ctrl);
        assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
        for (uint32_t s = 0U; s < 255U; s++) {
            g_ctrl.sMeas.fVolt_V = 10.0f + (float)b;
            g_ctrl.sMeas.fCurr_A = 0.5f;
            vEl15SessLogTick(&sLog, &g_ctrl, b * 300000U + s * 1000U);
        }
        xEl15CtrlSetLoad(&g_ctrl, false);
        vEl15SessLogTick(&sLog, &g_ctrl, b * 300000U + 255000U);
        assert(sLog.u16Count == 256U);
        u32Er0 = sNor.u32EraseCnt; u32Pr0 = sNor.u32ProgCnt;
        assert(xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) == 256);
        if (b == 1U) { // Steady-state non-rotating full 256-record batch
            u32Er256 = sNor.u32EraseCnt - u32Er0;
            u32Pr256 = sNor.u32ProgCnt  - u32Pr0;
        }
    }
    assert(sSt.u32SessCount == 256U); // 8 * 256 = 2048 rotated to .old; 9th batch = 256 recs in session.bin
    assert(strcmp(exec_scpi("DATA:LOG:COUN?"), "256,0") == 0);
    struct lfs_info sOldInfo;
    assert(lfs_stat(&sSt.sLfs, "/log/session.old", &sOldInfo) == LFS_ERR_OK &&
           sOldInfo.size == (lfs_size_t)(el15LOG_MAX_SESSION_REC * sizeof(el15_sess_rec_t)));
    // Verify CRC-8 & data integrity on EVERY single readback record in rotated /log/session.bin
    for (uint32_t i = 0U; i < sSt.u32SessCount; i++) {
        assert(xEl15StorageReadSession(&sSt, i, &sRec) == 0);
        assert(sRec.i32Volt_100uV == 180000); // Batch 8 -> 10 + 8 = 18.0 V
    }
    // Also verify partial-boundary split rotation (batch crossing 2048 mid-batch: 2040 + 20 -> 2048 in .old + 12 in .bin)
    assert(xEl15StorageClearSession(&sSt) == 0);
    el15_sess_rec_t asBatch[256];
    memset(asBatch, 0, sizeof(asBatch));
    for (uint32_t i = 0U; i < 256U; i++) { asBatch[i].u32Time_ms = i; asBatch[i].i32Volt_100uV = 50000; }
    for (uint32_t b = 0U; b < 7U; b++) assert(xEl15StorageAppendSessionBatch(&sSt, asBatch, 256U) == 0);
    assert(xEl15StorageAppendSessionBatch(&sSt, asBatch, 248U) == 0); // 7*256 + 248 = 2040
    assert(sSt.u32SessCount == 2040U);
    assert(xEl15StorageAppendSessionBatch(&sSt, asBatch, 20U) == 0);  // 8 fill to 2048 -> rotate -> 12 in new file
    assert(sSt.u32SessCount == 12U);
    for (uint32_t i = 0U; i < 12U; i++) {
        assert(xEl15StorageReadSession(&sSt, i, &sRec) == 0 && sRec.u32Time_ms == (8U + i));
    }

    // P3-F3: Mid-batch NOR pfProg failure must resync u32SessCount to actual Flash record count
    uint32_t u32BeforeFail = sSt.u32SessCount;
    sNor.i32FailProgAfter  = 2; // Allow 2 program calls, then fail mid-batch
    assert(xEl15StorageAppendSessionBatch(&sSt, asBatch, 200U) == -3);
    sNor.i32FailProgAfter  = -1;
    struct lfs_info sFInfo;
    assert(lfs_stat(&sSt.sLfs, "/log/session.bin", &sFInfo) == LFS_ERR_OK);
    uint32_t u32ActualRecs = (uint32_t)(sFInfo.size / sizeof(el15_sess_rec_t));
    assert(sSt.u32SessCount == u32ActualRecs && sSt.u32SessCount == u32BeforeFail);
    for (uint32_t i = 0U; i < sSt.u32SessCount; i++) {
        assert(xEl15StorageReadSession(&sSt, i, &sRec) == 0);
    }

    // P3-F3: Rotation lfs_rename failure at 2048 must NOT zero u32SessCount
    assert(xEl15StorageClearSession(&sSt) == 0);
    for (uint32_t b = 0U; b < 8U; b++) assert(xEl15StorageAppendSessionBatch(&sSt, asBatch, 256U) == 0);
    assert(sSt.u32SessCount == el15LOG_MAX_SESSION_REC);
    sNor.i32FailProgAfter = 0; // Fail immediately on rotation rename
    assert(xEl15StorageAppendSessionBatch(&sSt, asBatch, 4U) == -3);
    sNor.i32FailProgAfter = -1;
    assert(sSt.u32SessCount == el15LOG_MAX_SESSION_REC);
    assert(xEl15StorageReadSession(&sSt, el15LOG_MAX_SESSION_REC - 1U, &sRec) == 0);

    // P3-F2: DATA:LOG:CLE succeeds when load_on == false
    assert(!g_ctrl.bLoadOn);
    exec_scpi("DATA:LOG:CLE");
    assert(strncmp(exec_scpi("SYST:ERR?"), "0,", 2) == 0 && sSt.u32SessCount == 0U);
    vEl15StorageUnmount(&sSt);

    printf("[PASS] test_session_log_producer "
           "(152-sec NOR wear/flush: 2rec=%uE/%uP | 61rec=%uE/%uP | %urec(10h)=%uE/%uP | 256rec=%uE/%uP)\n",
           (unsigned)u32Er2, (unsigned)u32Pr2,
           (unsigned)u32Er60, (unsigned)u32Pr60,
           (unsigned)u16DecN, (unsigned)u32Er10h, (unsigned)u32Pr10h,
           (unsigned)u32Er256, (unsigned)u32Pr256);
}

static void test_ui_strip_sliced_parity_and_preemption(void)
{
    static uint16_t au16FbRef[el15LCD_W * el15LCD_H];
    static uint16_t au16FbSlice[el15LCD_W * el15LCD_H];
    static uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    static el15_hist_t sH;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sH);
    assert(xEl15CtrlSetLoad(&g_ctrl, true) == 0);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.345f, 2.500f, 38.0f, 1.0f, 0U);
    assert(!bEl15SafetyIsTripped(&g_ctrl.sSafety));
    for (uint32_t i = 0U; i < 600U; i++) {
        vEl15HistPush(&sH, (i == 300U) ? 240000 : 123450, 25000);
    }

    // 1. Bit-exact pixel & CRC32 parity across all 18 screens (exact 11 strips each)
    for (uint8_t s = 0U; s <= (uint8_t)el15SCR_LIST; s++) {
        el15_ui_state_t sUi = { (el15_screen_e)s, 1U, NULL, 0U, {0}, {0}, {0}, 0U, NULL, false };
        memset(au16FbRef,   0, sizeof(au16FbRef));
        memset(au16FbSlice, 0, sizeof(au16FbSlice));
        vEl15UiRenderFrame(&sUi, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);

        el15_ui_frame_ctx_t sCtx;
        vEl15UiFrameBegin(&sCtx, &sUi, &g_ctrl, &sH, false);
        uint32_t u32Strips = 0U;
        while (sCtx.bActive) {
            (void)bEl15UiFrameStep(&sCtx, &sUi, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
            u32Strips++;
        }
        assert(u32Strips == 11U);
        assert(u32El15Crc32(au16FbSlice, sizeof(au16FbSlice)) == u32El15Crc32(au16FbRef, sizeof(au16FbRef)));
        assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
    }

    // 1b. Active inline-stepper draft parity across SYSTEM, COMM, and PROF_EDIT (E5)
    {
        const struct { el15_screen_e eScr; uint8_t u8Row; int32_t i32Draft; } k_asInlineCases[3] = {
            { el15SCR_SYSTEM,    2U, 2 },
            { el15SCR_COMM,      4U, 0 },
            { el15SCR_PROF_EDIT, 1U, 4 },
        };
        for (uint8_t c = 0U; c < 3U; c++) {
            el15_ui_state_t sInl = {
                k_asInlineCases[c].eScr, k_asInlineCases[c].u8Row, NULL, 0U, {0}, {0},
                { true, k_asInlineCases[c].u8Row, k_asInlineCases[c].i32Draft },
                0U, NULL, false
            };
            memset(au16FbRef,   0, sizeof(au16FbRef));
            memset(au16FbSlice, 0, sizeof(au16FbSlice));
            vEl15UiRenderFrame(&sInl, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);

            el15_ui_frame_ctx_t sCtx;
            vEl15UiFrameBegin(&sCtx, &sInl, &g_ctrl, &sH, false);
            uint32_t u32Strips = 0U;
            while (sCtx.bActive) {
                (void)bEl15UiFrameStep(&sCtx, &sInl, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
                u32Strips++;
            }
            assert(u32Strips == 11U);
            assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
        }

        // 1c. Full-height 7-row SCPI topic view parity (SYN topic, u8SubAction=8)
        el15_ui_state_t sSyn = { el15SCR_SCPI_TOPIC, 0U, NULL, 8U, {0}, {0}, {0}, 0U, NULL, false };
        memset(au16FbRef,   0, sizeof(au16FbRef));
        memset(au16FbSlice, 0, sizeof(au16FbSlice));
        vEl15UiRenderFrame(&sSyn, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);
        el15_ui_frame_ctx_t sSynCtx;
        vEl15UiFrameBegin(&sSynCtx, &sSyn, &g_ctrl, &sH, false);
        uint32_t u32SynStrips = 0U;
        while (sSynCtx.bActive) {
            (void)bEl15UiFrameStep(&sSynCtx, &sSyn, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
            u32SynStrips++;
        }
        assert(u32SynStrips == 11U);
        assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);

        // 1d. E6 LIST running-state, per-step conflict + STEP # footer, and MODE scrollbar parity
        el15_ctrl_t sListCtrl = g_ctrl;
        sListCtrl.eOpMode = EL15_OPMODE_LIST;
        sListCtrl.sList.u8Count = 3U;
        sListCtrl.sList.asSteps[0] = (el15_list_step_t){ EL15_FUNC_CURR, 0.5f, 1000U };
        sListCtrl.sList.asSteps[1] = (el15_list_step_t){ EL15_FUNC_VOLT, 11.5f, 1500U };
        sListCtrl.sList.asSteps[2] = (el15_list_step_t){ EL15_FUNC_CURR, 12.0f, 500U };
        sListCtrl.sSafety.sCfg.fOcp_A = 5.0f; // Step 3 conflicts (>OCP), Step 1 valid!
        const struct { el15_screen_e eScr; uint8_t u8Foc; uint8_t u8Sub; bool bRun; } k_asE6Cases[5] = {
            { el15SCR_LIST, 3U, 0U, false }, // Conflict on S3 while viewing valid S1 + STEP # HoldOK footer
            { el15SCR_LIST, 4U, 2U, false }, // Viewing conflicting S3 (>OxP! red LEVEL card)
            { el15SCR_LIST, 0U, 0U, true  }, // Running LIST tracking active_step=1 live
            { el15SCR_MODE, 0U, 0U, false }, // MODE scrollbar top (u8First=0)
            { el15SCR_MODE, 7U, 0U, false }, // MODE scrollbar bottom (u8First=2)
        };
        for (uint8_t c = 0U; c < 5U; c++) {
            sListCtrl.sList.bRunning     = k_asE6Cases[c].bRun;
            sListCtrl.sList.u8ActiveStep = 1U;
            sListCtrl.sList.u16ActiveCyc  = 1U;
            sListCtrl.sList.u32StepRem_ms = 1200U;
            el15_ui_state_t sE6 = { k_asE6Cases[c].eScr, k_asE6Cases[c].u8Foc, NULL, k_asE6Cases[c].u8Sub,
                                    {0}, {0}, {0}, 0U, NULL, false };
            memset(au16FbRef,   0, sizeof(au16FbRef));
            memset(au16FbSlice, 0, sizeof(au16FbSlice));
            vEl15UiRenderFrame(&sE6, &sListCtrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);
            el15_ui_frame_ctx_t sE6Ctx;
            vEl15UiFrameBegin(&sE6Ctx, &sE6, &sListCtrl, &sH, false);
            uint32_t u32E6Strips = 0U;
            while (sE6Ctx.bActive) {
                (void)bEl15UiFrameStep(&sE6Ctx, &sE6, &sListCtrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
                u32E6Strips++;
            }
            assert(u32E6Strips == 11U);
            assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
        }
    }

    // 2. Bit-exact parity on MENU + HELP overlay (Page 1 & Page 2) and TopBarOnly (exact 2 strips)
    for (uint8_t pg = 1U; pg <= 2U; pg++) {
        el15_ui_state_t sHelp = { el15SCR_MENU, 2U, NULL, 0U, {0}, {0}, {0}, pg, NULL, false };
        memset(au16FbRef,   0, sizeof(au16FbRef));
        memset(au16FbSlice, 0, sizeof(au16FbSlice));
        vEl15UiRenderFrame(&sHelp, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);

        el15_ui_frame_ctx_t sCtx;
        vEl15UiFrameBegin(&sCtx, &sHelp, &g_ctrl, &sH, false);
        uint32_t u32Strips = 0U;
        while (sCtx.bActive) {
            (void)bEl15UiFrameStep(&sCtx, &sHelp, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
            u32Strips++;
        }
        assert(u32Strips == 11U);
        assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
    }

    el15_ui_state_t sTop = { el15SCR_SCPI_TOPIC, 0U, NULL, 0U, {0}, {0}, {0}, 0U, NULL, false };
    memset(au16FbRef,   0x5AU, sizeof(au16FbRef));
    memset(au16FbSlice, 0x5AU, sizeof(au16FbSlice));
    vEl15UiRenderTopBarOnly(&sTop, &g_ctrl, au16Strip, vHostFlushFb, au16FbRef);
    el15_ui_frame_ctx_t sTopCtx;
    vEl15UiFrameBegin(&sTopCtx, &sTop, &g_ctrl, &sH, true);
    uint32_t u32TopStrips = 0U;
    while (sTopCtx.bActive) {
        (void)bEl15UiFrameStep(&sTopCtx, &sTop, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
        u32TopStrips++;
    }
    assert(u32TopStrips == 2U);
    assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);

    // 3. Mid-frame P1 fault preemption: step 4 strips on LOAD, trip OVP, restart from y=0 -> matches FAULT bit-exact
    el15_ui_state_t sLoad = { el15SCR_LOAD, 0U, NULL, 0U, {0}, {0}, {0}, 0U, NULL, false };
    memset(au16FbSlice, 0, sizeof(au16FbSlice));
    el15_ui_frame_ctx_t sPreCtx;
    vEl15UiFrameBegin(&sPreCtx, &sLoad, &g_ctrl, &sH, false);
    for (int k = 0; k < 4; k++) {
        assert(bEl15UiFrameStep(&sPreCtx, &sLoad, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice));
    }
    assert(sPreCtx.bActive && sPreCtx.eScr == el15SCR_LOAD);
    // Trip OVP fault mid-frame -> preempt immediately from y=0
    assert((u16El15CtrlUpdateMeas(&g_ctrl, 65.0f, 0.0f, 38.0f, 0.005f, 0U) & EL15_FLT_OVP) != 0U);
    assert(bEl15SafetyIsTripped(&g_ctrl.sSafety));
    vEl15UiFrameBegin(&sPreCtx, &sLoad, &g_ctrl, &sH, false);
    assert(sPreCtx.eScr == el15SCR_FAULT && sPreCtx.i16Y == 0);
    uint32_t u32FltStrips = 0U;
    while (sPreCtx.bActive) {
        (void)bEl15UiFrameStep(&sPreCtx, &sLoad, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
        u32FltStrips++;
    }
    assert(u32FltStrips == 11U);

    memset(au16FbRef, 0, sizeof(au16FbRef));
    vEl15UiRenderFrame(&sLoad, &g_ctrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);
    assert(u32El15Crc32(au16FbSlice, sizeof(au16FbSlice)) == u32El15Crc32(au16FbRef, sizeof(au16FbRef)));
    assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
    printf("[PASS] test_ui_strip_sliced_parity_and_preemption (18 screens + HELP + TopBar + P1 fault preempt)\n");
}

static void test_trace_data_export(void)
{
    static el15_hist_t sLive;
    static el15_hist_t sFreeze;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;
    bool bPlotPaused = false;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sLive);
    vEl15HistInit(&sFreeze);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.3.2-HW2.0") == 0);
    vEl15ScpiBindEnv(&sP, &sDp, &sLive);
    vEl15ScpiBindTraceFreeze(&sFreeze, &bPlotPaused);

    // 1. Empty ring behavior
    assert(strcmp(exec_scpi("TRAC:FREE?"), "0") == 0);
    assert(strcmp(exec_scpi("TRAC:POIN?"), "0,0,200,10") == 0);
    assert(strcmp(exec_scpi("TRAC:POIN? 1"), "0") == 0);
    assert(strcmp(exec_scpi("TRAC:POIN? 2"), "0") == 0);
    assert(strcmp(exec_scpi("TRAC:DATA?"), "1,0,0,0") == 0);
    assert(strcmp(exec_scpi("TRAC:DATA? 2,0,16"), "2,0,0,0") == 0);
    assert(strncmp(exec_scpi("SYST:ERR?"), "0,", 2) == 0);

    // 2. Partially filled ring (< 3000): verify oldest-first ordering for T1 & T2
    for (uint32_t k = 0U; k < 45U; k++) {
        // Volt = (10000 + k*100) * 0.1 mV = 1.0000 V + k*0.0100 V; Curr = (500 + k*10) * 0.1 mA
        vEl15HistPush(&sLive, (int32_t)(10000U + k * 100U), (int32_t)(500U + k * 10U));
    }
    el15_hist_t1_t s1;
    el15_hist_t2_t s2;
    assert(bEl15HistReadT1(&sLive, 0U, &s1) && s1.i32Volt_100uV == 10000 && s1.i32Curr_100uA == 500);
    assert(bEl15HistReadT1(&sLive, 44U, &s1) && s1.i32Volt_100uV == 14400 && s1.i32Curr_100uA == 940);
    assert(!bEl15HistReadT1(&sLive, 45U, &s1));
    assert(bEl15HistReadT2(&sLive, 0U, &s2) && s2.u16VMin_mV == 1000U && s2.u16VMax_mV == 1190U);
    assert(bEl15HistReadT2(&sLive, 1U, &s2) && s2.u16VMin_mV == 1200U && s2.u16VMax_mV == 1390U);
    assert(!bEl15HistReadT2(&sLive, 2U, &s2));

    assert(strcmp(exec_scpi("TRAC:POIN?"), "45,2,200,10") == 0);
    assert(strcmp(exec_scpi("TRAC:DATA? 1,0,2"), "1,0,2,45|1.0000,0.0500;1.0100,0.0510") == 0);
    assert(strcmp(exec_scpi("TRAC:DATA? 2,0,2"),
                  "2,0,2,2|1.000,1.190,1.095,0.050,0.069,0.060;1.200,1.390,1.295,0.070,0.089,0.080") == 0);

    // 3. Wrapped Tier 1 (> 3000 pushes -> 3050 total): oldest sample must be push #50
    for (uint32_t k = 45U; k < 3050U; k++) {
        vEl15HistPush(&sLive, (int32_t)(10000U + k * 100U), (int32_t)(500U + k * 10U));
    }
    assert(sLive.sRing.u32T1Count == 3000U && sLive.sRing.u32T2Count == 152U);
    assert(bEl15HistReadT1(&sLive, 0U, &s1) && s1.i32Volt_100uV == (int32_t)(10000U + 50U * 100U));
    assert(bEl15HistReadT1(&sLive, 2999U, &s1) && s1.i32Volt_100uV == (int32_t)(10000U + 3049U * 100U));
    assert(!bEl15HistReadT1(&sLive, 3000U, &s1));

    // 4. TRAC:FREEze ON mutual exclusion with front-panel PLOT HOLD, isolation while live advances, and OFF
    int iCode = 0; char acMsg[64];
    bPlotPaused = true;
    exec_scpi("TRAC:FREE ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert(strcmp(exec_scpi("TRAC:FREE?"), "0") == 0);
    bPlotPaused = false;

    exec_scpi("TRAC:FREE ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    assert(strcmp(exec_scpi("TRAC:FREE?"), "1") == 0);
    assert(strcmp(exec_scpi("TRAC:POIN?"), "3000,152,200,10") == 0);

    // Push 100 new distinct samples into live ring while frozen -> frozen snapshot must stay unchanged
    for (uint32_t k = 0U; k < 100U; k++) {
        vEl15HistPush(&sLive, 600000, 125000);
    }
    assert(strcmp(exec_scpi("TRAC:POIN?"), "3000,152,200,10") == 0);
    assert(strncmp(exec_scpi("TRAC:DATA? 1,0,1"), "1,0,1,3000|1.5000,0.1000", 24) == 0);

    // Turning freeze OFF immediately exposes live ring (T2 grew to 157, newest T1 is 60.0000,12.5000)
    exec_scpi("TRAC:FREE OFF");
    assert(strcmp(exec_scpi("TRAC:FREE?"), "0") == 0);
    assert(strcmp(exec_scpi("TRAC:POIN? 2"), "157") == 0);
    assert(strcmp(exec_scpi("TRAC:DATA? 1,2999,1"), "1,2999,1,3000|60.0000,12.5000") == 0);

    // 5. Wrapped Tier 2 (> 60,000 pushes -> 3000 T2 buckets) & max-width full pages < scpiREPLY_MAX
    vEl15HistInit(&sLive);
    for (uint32_t k = 0U; k < 60200U; k++) {
        int32_t v = (int32_t)(590000 + (k % 100U) * 100); // ~59.0000 .. 59.9900 V
        int32_t i = (int32_t)(120000 + (k % 50U) * 100);  // ~12.0000 .. 12.4900 A
        vEl15HistPush(&sLive, v, i);
    }
    assert(sLive.sRing.u32T1Count == 3000U && sLive.sRing.u32T2Count == 3000U);
    assert(bEl15HistReadT2(&sLive, 0U, &s2) && s2.u16VMin_mV == 59000U && s2.u16VMax_mV == 59190U);
    assert(bEl15HistReadT2(&sLive, 2999U, &s2) && s2.u16VMin_mV == 59800U && s2.u16VMax_mV == 59990U);
    assert(!bEl15HistReadT2(&sLive, 3000U, &s2));

    const char *pcT1Full = exec_scpi("TRAC:DATA? 1,0,32");
    size_t xT1Len = strlen(pcT1Full);
    assert(strncmp(pcT1Full, "1,0,32,3000|", 12) == 0 && xT1Len < scpiREPLY_MAX - 16U);
    int iT1Semi = 0;
    for (const char *p = pcT1Full; *p; p++) { if (*p == ';') iT1Semi++; }
    assert(iT1Semi == 31);

    const char *pcT2Full = exec_scpi("TRAC:DATA? 2,0,16");
    size_t xT2Len = strlen(pcT2Full);
    assert(strncmp(pcT2Full, "2,0,16,3000|", 12) == 0 && xT2Len < scpiREPLY_MAX - 16U);
    int iT2Semi = 0;
    for (const char *p = pcT2Full; *p; p++) { if (*p == ';') iT2Semi++; }
    assert(iT2Semi == 15);

    // EOF boundary (start == total) returns ret=0 with no error; *RST clears freeze
    assert(strcmp(exec_scpi("TRAC:DATA? 1,3000,32"), "1,3000,0,3000") == 0);
    assert(strcmp(exec_scpi("TRAC:DATA? 2,3000,16"), "2,3000,0,3000") == 0);
    exec_scpi("TRAC:FREE ON");
    assert(strcmp(exec_scpi("TRAC:FREE?"), "1") == 0);
    exec_scpi("*RST");
    assert(strcmp(exec_scpi("TRAC:FREE?"), "0") == 0);
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);

    // 6. Error handling (-222 on invalid tier / count / start > total)
    const char *apcBad[] = {
        "TRAC:POIN? 0",
        "TRAC:POIN? 3",
        "TRAC:DATA? 0,0,1",
        "TRAC:DATA? 3,0,1",
        "TRAC:DATA? 1,0,0",
        "TRAC:DATA? 1,0,33",
        "TRAC:DATA? 2,0,17",
        "TRAC:DATA? 1,3001,1",
    };
    for (size_t k = 0U; k < sizeof(apcBad) / sizeof(apcBad[0]); k++) {
        exec_scpi("*CLS");
        (void)exec_scpi(apcBad[k]);
        assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);
    }
    exec_scpi("*CLS");
    // Also verify start > total on partial ring (total=10, start=11 -> -222)
    vEl15HistInit(&sLive);
    for (uint32_t k = 0U; k < 10U; k++) vEl15HistPush(&sLive, 120000, 10000);
    (void)exec_scpi("TRAC:DATA? 1,11,1");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);

    printf("[PASS] test_trace_data_export (T1 max-page=%zu B, T2 max-page=%zu B, wrapped T1/T2 + freeze)\n",
           xT1Len, xT2Len);
}

typedef struct {
    el15_tran_rt_t *psRt;
    el15_cal_t     *psCal;
    uint32_t        u32LastDac;
    uint16_t        u16LastPr;
    bool            bTimerRunning;
    uint32_t        u32TrigCount;
} mock_tran_hw_t;

static bool bMockTranTrig(void *pvUd)
{
    mock_tran_hw_t *psHw = (mock_tran_hw_t *)pvUd;
    if (!psHw->psRt->bArmed || bEl15TranConfigChanged(psHw->psRt, &g_ctrl)) {
        uint32_t u32InitDac = el15DAC_HARD_OFF;
        uint16_t u16FirstPr = 0U;
        if (!bEl15TranArm(psHw->psRt, &g_ctrl, psHw->psCal, &u32InitDac, &u16FirstPr)) {
            return false;
        }
        psHw->u32LastDac    = u32InitDac;
        psHw->u16LastPr     = u16FirstPr;
        psHw->bTimerRunning = (u16FirstPr > 0U);
    }
    uint32_t u32Dac = el15DAC_HARD_OFF;
    uint16_t u16Pr  = 0U;
    if (!bEl15TranTrigger(psHw->psRt, &g_ctrl, &u32Dac, &u16Pr)) {
        return false;
    }
    psHw->u32LastDac    = u32Dac;
    psHw->u16LastPr     = u16Pr;
    psHw->bTimerRunning = (u16Pr > 0U);
    psHw->u32TrigCount++;
    return true;
}

static void test_transient_mode_and_safety(void)
{
    el15_cal_t sCal;
    el15_tran_rt_t sRt;
    mock_tran_hw_t sHw = { &sRt, &sCal, el15DAC_HARD_OFF, 0U, false, 0U };
    int iCode = 0;
    char acMsg[64];

    vEl15CalInitDefaults(&sCal);
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15TranDisarm(&sRt, &g_ctrl);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.3.2-HW2.0") == 0);
    vEl15ScpiBindTranTrigCb(bMockTranTrig, &sHw);

    // 1. *RST defaults & SCPI get/set/SI/MIN/MAX/DEF
    assert(strcmp(exec_scpi("FUNC:MODE?"), "FIX") == 0);
    assert(strcmp(exec_scpi("TRAN:MODE?"), "CONT") == 0);
    assert(fabs(strtod(exec_scpi("TRAN:ALEV?"), NULL) - 0.1) < 1e-4);
    assert(fabs(strtod(exec_scpi("TRAN:BLEV?"), NULL) - 1.0) < 1e-4);
    assert(fabs(strtod(exec_scpi("TRAN:FREQ?"), NULL) - 10.0) < 1e-2);
    assert(fabs(strtod(exec_scpi("TRAN:DCYC?"), NULL) - 50.0) < 1e-2);
    assert(fabs(strtod(exec_scpi("TRAN:PWID?"), NULL) - 0.05) < 1e-4);
    assert(strcmp(exec_scpi("TRAN:STAT?"), "OFF") == 0);
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);

    exec_scpi("FUNC:MODE TRAN");
    assert(strcmp(exec_scpi("FUNC:MODE?"), "TRAN") == 0);
    exec_scpi("TRAN:ALEV 250mA");
    exec_scpi("TRAN:BLEV 1500mA");
    exec_scpi("TRAN:FREQ 250Hz");
    exec_scpi("TRAN:DCYC 35");
    exec_scpi("TRAN:PWID 25ms");
    assert(fabs(strtod(exec_scpi("TRAN:ALEV?"), NULL) - 0.25) < 1e-4);
    assert(fabs(strtod(exec_scpi("TRAN:BLEV?"), NULL) - 1.50) < 1e-4);
    assert(fabs(strtod(exec_scpi("TRAN:FREQ?"), NULL) - 250.0) < 1e-2);
    assert(fabs(strtod(exec_scpi("TRAN:DCYC?"), NULL) - 35.0) < 1e-2);
    assert(fabs(strtod(exec_scpi("TRAN:PWID?"), NULL) - 0.025) < 1e-4);

    // MIN / MAX / DEF bounds
    exec_scpi("TRAN:FREQ MIN"); assert(fabs(strtod(exec_scpi("TRAN:FREQ?"), NULL) - 0.1) < 1e-3);
    exec_scpi("TRAN:FREQ MAX"); assert(fabs(strtod(exec_scpi("TRAN:FREQ?"), NULL) - 500.0) < 1e-2);
    exec_scpi("TRAN:FREQ DEF"); assert(fabs(strtod(exec_scpi("TRAN:FREQ?"), NULL) - 10.0) < 1e-2);
    exec_scpi("TRAN:DCYC MIN"); assert(fabs(strtod(exec_scpi("TRAN:DCYC?"), NULL) - 1.0) < 1e-2);
    exec_scpi("TRAN:DCYC MAX"); assert(fabs(strtod(exec_scpi("TRAN:DCYC?"), NULL) - 99.0) < 1e-2);
    exec_scpi("TRAN:DCYC DEF"); assert(fabs(strtod(exec_scpi("TRAN:DCYC?"), NULL) - 50.0) < 1e-2);
    exec_scpi("TRAN:PWID MIN"); assert(fabs(strtod(exec_scpi("TRAN:PWID?"), NULL) - 0.001) < 1e-4);
    exec_scpi("TRAN:PWID MAX"); assert(fabs(strtod(exec_scpi("TRAN:PWID?"), NULL) - 10.0) < 1e-3);
    exec_scpi("TRAN:PWID DEF"); assert(fabs(strtod(exec_scpi("TRAN:PWID?"), NULL) - 0.05) < 1e-4);
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);

    // Out-of-range (-222) and illegal keyword (-224)
    const char *apcOor[] = {
        "TRAN:ALEV -0.1", "TRAN:ALEV 12.1", "TRAN:BLEV 13.0",
        "TRAN:FREQ 0.05", "TRAN:FREQ 500.5",
        "TRAN:DCYC 0.5",  "TRAN:DCYC 99.5",
        "TRAN:PWID 0.0005", "TRAN:PWID 10.1"
    };
    for (size_t k = 0U; k < sizeof(apcOor) / sizeof(apcOor[0]); k++) {
        exec_scpi("*CLS");
        exec_scpi(apcOor[k]);
        assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);
    }
    exec_scpi("*CLS");
    exec_scpi("TRAN:MODE BOGUS");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -224);

    // 2. P1 Conflict Checks: TRAN I=0! and TRAN > OCP! block INP ON (-221)
    exec_scpi("*CLS");
    exec_scpi("TRAN:ALEV 0; TRAN:BLEV 0");
    const char *pcMsg = NULL;
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, &pcMsg) && strcmp(pcMsg, "TRAN I=0!") == 0);
    exec_scpi("INP ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert(!g_ctrl.bLoadOn);

    exec_scpi("CURR:PROT 2.0; TRAN:ALEV 0.5; TRAN:BLEV 2.5");
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, &pcMsg) && strcmp(pcMsg, "TRAN > OCP!") == 0);
    exec_scpi("INP ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert(!g_ctrl.bLoadOn);

    exec_scpi("TRAN:ALEV 2.5; TRAN:BLEV 0.5");
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, &pcMsg) && strcmp(pcMsg, "TRAN > OCP!") == 0);
    exec_scpi("CURR:PROT 12.5");

    // 3. Dual-Bank Precomputation Rule (ISR never toggles PA1 mid-pulse!)
    // Case A: Both <= 1.2 A -> Bank 1 locked for both A and B
    exec_scpi("TRAN:MODE CONT; TRAN:ALEV 0.2; TRAN:BLEV 1.0; TRAN:FREQ 500; TRAN:DCYC 1");
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn);
    uint32_t u32InitDac = 0U, u32OutDac = 0U;
    uint16_t u16Pr = 0U;
    bool bWr = false;
    assert(bEl15TranArm(&sRt, &g_ctrl, &sCal, &u32InitDac, &u16Pr));
    assert(!sRt.bBank2);
    assert(sRt.u32DacA == u32El15CalCcDacForBank(&sCal, 0.2f, false));
    assert(sRt.u32DacB == u32El15CalCcDacForBank(&sCal, 1.0f, false));
    assert(u32InitDac == sRt.u32DacA && !bEl15TranConfigChanged(&sRt, &g_ctrl));
    assert(strcmp(exec_scpi("TRAN:STAT?"), "A") == 0);
    // 500 Hz @ 1% duty -> 200 ticks total: B = 2 ticks (PR=1), A = 198 ticks (PR=197)
    assert(sRt.u32TicksA == 198UL && sRt.u32TicksB == 2UL && u16Pr == 197U);
    assert(bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr));
    assert(bWr && u32OutDac == sRt.u32DacB && u16Pr == 1U && strcmp(exec_scpi("TRAN:STAT?"), "B") == 0);
    assert(bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr));
    assert(bWr && u32OutDac == sRt.u32DacA && u16Pr == 197U && strcmp(exec_scpi("TRAN:STAT?"), "A") == 0);

    // Case B: Straddling 0.5 A / 2.0 A -> Bank 2 locked for BOTH levels
    exec_scpi("TRAN:ALEV 0.5; TRAN:BLEV 2.0; TRAN:FREQ 0.1; TRAN:DCYC 50");
    assert(bEl15TranConfigChanged(&sRt, &g_ctrl));
    assert(bEl15TranArm(&sRt, &g_ctrl, &sCal, &u32InitDac, &u16Pr));
    assert(sRt.bBank2);
    assert(sRt.u32DacA == u32El15CalCcDacForBank(&sCal, 0.5f, true));
    assert(sRt.u32DacB == u32El15CalCcDacForBank(&sCal, 2.0f, true));
    assert(sRt.u32DacA != u32El15CalCcDacForBank(&sCal, 0.5f, false)); // Distinct Bank-2 code for 0.5 A

    // 4. Multi-chunk 0.1 Hz / 50% CONT timing (500,000 ticks per half-cycle, exact sum, PR >= 1)
    uint32_t u32SumTicksA = (uint32_t)u16Pr + 1UL;
    uint32_t u32ChunksA = 1U;
    assert(u16Pr >= 1U);
    for (;;) {
        assert(bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr));
        assert(u16Pr >= 1U);
        if (bWr) break;
        u32SumTicksA += (uint32_t)u16Pr + 1UL;
        u32ChunksA++;
    }
    assert(u32SumTicksA == 500000UL && u32ChunksA == 9U); // 8*60,000 + 20,000
    assert(u32OutDac == sRt.u32DacB && strcmp(exec_scpi("TRAN:STAT?"), "B") == 0);
    // *TRG must be rejected (-221) in CONT mode
    exec_scpi("*CLS");
    exec_scpi("*TRG");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);

    // 5. Mid-pulse P1 OVP fault preemption -> disarms engine, writes HARD-OFF, stops timer, cannot re-enable
    assert((u16El15CtrlUpdateMeas(&g_ctrl, 65.0f, 2.0f, 35.0f, 0.005f, 0U) & EL15_FLT_OVP) != 0U);
    assert(!g_ctrl.bLoadOn);
    assert(!bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr));
    assert(bWr && u32OutDac == el15DAC_HARD_OFF && u16Pr == 0U && !sRt.bArmed);
    assert(strcmp(exec_scpi("TRAN:STAT?"), "OFF") == 0);
    // Repeated ISR tick after fault cannot re-enable DAC
    assert(!bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr));
    assert(bWr && u32OutDac == el15DAC_HARD_OFF && !sRt.bArmed);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 0.0f, 35.0f, 0.005f, 0U);
    exec_scpi("INP:PROT:CLE");

    // 6. PULS mode: Level A=0.0 A (HARD-OFF), B=1.0 A, 0.60001 s (60,001-tick chunk edge) + 10.0 s max pulse
    exec_scpi("TRAN:MODE PULS; TRAN:ALEV 0; TRAN:BLEV 1.0; TRAN:PWID 0.60001");
    exec_scpi("*CLS");
    exec_scpi("*TRG"); // Load OFF -> rejected -221
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn);
    // Compound immediate *TRG auto-arms inside callback and launches pulse to Level B
    exec_scpi("*TRG");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    assert(sRt.bArmed && !sRt.bBank2 && sRt.u32DacA == el15DAC_HARD_OFF);
    assert(sHw.bTimerRunning && sHw.u32LastDac == sRt.u32DacB && sHw.u16LastPr >= 1U);
    assert(strcmp(exec_scpi("TRAN:STAT?"), "B") == 0);
    // Step 60,001 ticks -> chunk 1 (59,998 -> PR=59997) + chunk 2 (3 -> PR=2), then return to A & stop timer
    uint32_t u32PwSum = (uint32_t)sHw.u16LastPr + 1UL;
    assert(bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr) && !bWr && u16Pr >= 1U);
    u32PwSum += (uint32_t)u16Pr + 1UL;
    assert(u32PwSum == 60001UL);
    assert(!bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr));
    assert(bWr && u32OutDac == el15DAC_HARD_OFF && u16Pr == 0U && strcmp(exec_scpi("TRAN:STAT?"), "A") == 0);

    // 10.0 s max pulse via TRIGger[:IMMediate]
    exec_scpi("TRAN:PWID 10.0");
    exec_scpi("TRIG");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    uint32_t u32MaxSum = (uint32_t)sHw.u16LastPr + 1UL;
    while (bEl15TranIsrTick(&sRt, &g_ctrl, &u32OutDac, &u16Pr, &bWr)) {
        assert(!bWr && u16Pr >= 1U);
        u32MaxSum += (uint32_t)u16Pr + 1UL;
    }
    assert(u32MaxSum == 1000000UL && bWr && u32OutDac == sRt.u32DacA && strcmp(exec_scpi("TRAN:STAT?"), "A") == 0);

    // 7. TOGG mode: switching TRAN:MODE while Load ON forces Load OFF (P1), then A <-> B on *TRG/TRIG
    assert(g_ctrl.bLoadOn);
    exec_scpi("TRAN:MODE TOGG");
    assert(!g_ctrl.bLoadOn);
    vEl15TranDisarm(&sRt, &g_ctrl);
    exec_scpi("TRAN:ALEV 0.2; TRAN:BLEV 0.8; INP ON");
    assert(bEl15TranArm(&sRt, &g_ctrl, &sCal, &u32InitDac, &u16Pr) && u16Pr == 0U);
    assert(strcmp(exec_scpi("TRAN:STAT?"), "A") == 0);
    exec_scpi("*TRG");
    assert(!sHw.bTimerRunning && sHw.u32LastDac == sRt.u32DacB && strcmp(exec_scpi("TRAN:STAT?"), "B") == 0);
    exec_scpi("TRIG:IMM");
    assert(!sHw.bTimerRunning && sHw.u32LastDac == sRt.u32DacA && strcmp(exec_scpi("TRAN:STAT?"), "A") == 0);

    // 8. INP OFF, non-TRAN mode *TRG rejection (-221), and *RST reset
    exec_scpi("INP OFF");
    vEl15TranDisarm(&sRt, &g_ctrl);
    assert(!g_ctrl.bLoadOn && strcmp(exec_scpi("TRAN:STAT?"), "OFF") == 0);
    exec_scpi("FUNC:MODE FIX; INP ON");
    exec_scpi("*CLS");
    exec_scpi("*TRG");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi("*RST");
    assert(!g_ctrl.bLoadOn && g_ctrl.eOpMode == EL15_OPMODE_FIXED && g_ctrl.sTran.eMode == EL15_TRAN_CONT);
    assert(strcmp(exec_scpi("TRAN:STAT?"), "OFF") == 0);

    printf("[PASS] test_transient_mode_and_safety (CONT/PULS/TOGG, dual-bank lock, 60001/1M chunks, P1 fault preempt)\n");
}

static void test_list_and_timer_mode(void)
{
    static guarded_nor_t sNor;
    static el15_sess_log_t sLog;
    el15_storage_t sSt;
    el15_ota_t sOta;
    int iCode = 0;
    char acMsg[64];

    memset(sNor.au8Mem, 0xFF, sizeof(sNor.au8Mem));
    sNor.u32ProgCnt = sNor.u32EraseCnt = 0U;
    sNor.i32FailProgAfter = -1;
    sNor.psGuardCtrl = &g_ctrl;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    el15_blkdev_t sDev = { xGuardNorRd, xGuardNorWr, xGuardNorEr, &sNor, 2048U, 152U };
    assert(xEl15StorageMount(&sSt, &sDev, true) == 0);
    vEl15OtaInit(&sOta, &sSt);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.3.2-HW2.0") == 0);
    vEl15ScpiBindStorage(&sSt, &sOta);
    vEl15SessLogInit(&sLog);

    // 1. SOURce:TIMer defaults, bounds, countdown expiry, G-07 flush, TIM 0 disable, *RST
    assert(strcmp(exec_scpi("TIM?"), "0") == 0);
    assert(strcmp(exec_scpi("TIM:REM?"), "0.00") == 0);
    exec_scpi("TIM MAX"); assert(strcmp(exec_scpi("TIM?"), "86400") == 0);
    exec_scpi("TIM MIN"); assert(strcmp(exec_scpi("TIM?"), "0") == 0);
    exec_scpi("TIM DEF"); assert(strcmp(exec_scpi("TIM?"), "0") == 0);
    exec_scpi("*CLS");
    exec_scpi("TIM -1");    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);
    exec_scpi("TIM 86401"); assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);

    exec_scpi("CURR 1.0; TIM 1; INP ON");
    assert(g_ctrl.bLoadOn && strcmp(exec_scpi("TIM:REM?"), "1.00") == 0);
    // Reject TIM mutation while load is active (-221)
    exec_scpi("TIM 5");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);

    uint32_t u32Er0 = sNor.u32EraseCnt, u32Pr0 = sNor.u32ProgCnt;
    for (uint32_t k = 0U; k < 100U; k++) { // 500 ms
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 32.0f, 0.005f, 0U);
        vEl15SessLogTick(&sLog, &g_ctrl, k * 5U);
    }
    assert(g_ctrl.bLoadOn && !g_ctrl.bTimerDoneEvent && strcmp(exec_scpi("TIM:REM?"), "0.50") == 0);
    // E3-F1: Duplicate idempotent INP ON mid-countdown must NOT reset timer_rem_ms
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn && strcmp(exec_scpi("TIM:REM?"), "0.50") == 0);
    assert(sNor.u32EraseCnt == u32Er0 && sNor.u32ProgCnt == u32Pr0); // Zero Flash I/O while load ON
    for (uint32_t k = 100U; k < 200U; k++) { // Reach exact 1,000 ms
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 32.0f, 0.005f, 0U);
        vEl15SessLogTick(&sLog, &g_ctrl, k * 5U);
    }
    assert(!g_ctrl.bLoadOn && g_ctrl.bTimerDoneEvent && strcmp(exec_scpi("TIM:REM?"), "0.00") == 0);
    vEl15SessLogTick(&sLog, &g_ctrl, 1005U);
    assert(sLog.bFlushPending && xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) >= 1);

    // TIM works in BATT and TRAN modes too
    exec_scpi("FUNC:MODE BATT; BATT:LEV 0.5; BATT:CUT 3.0; TIM 1; INP ON");
    for (uint32_t k = 0U; k < 200U; k++) u16El15CtrlUpdateMeas(&g_ctrl, 4.0f, 0.5f, 30.0f, 0.005f, 0U);
    assert(!g_ctrl.bLoadOn && g_ctrl.bTimerDoneEvent);
    exec_scpi("FUNC:MODE TRAN; TRAN:ALEV 0.2; TRAN:BLEV 0.8; TIM 1; INP ON");
    for (uint32_t k = 0U; k < 200U; k++) u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 0.5f, 30.0f, 0.005f, 0U);
    assert(!g_ctrl.bLoadOn && g_ctrl.bTimerDoneEvent);

    // TIM 0 disables timer; *RST resets timer
    exec_scpi("FUNC:MODE FIX; TIM 0; INP ON");
    for (uint32_t k = 0U; k < 400U; k++) u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 30.0f, 0.005f, 0U);
    assert(g_ctrl.bLoadOn && !g_ctrl.bTimerDoneEvent);
    exec_scpi("INP OFF; TIM 10; *RST");
    assert(strcmp(exec_scpi("TIM?"), "0") == 0 && !g_ctrl.bTimerDoneEvent);

    // 2. LIST:* defaults, mixed CC/CV/CR/CP steps, finite repeat=2 auto-stop & G-07 flush
    assert(strcmp(exec_scpi("LIST:COUN?"), "2") == 0);
    assert(strcmp(exec_scpi("LIST:REP?"), "1") == 0);
    assert(strcmp(exec_scpi("LIST:STEP? 1"), "1,CURR,0.500,2.000") == 0);
    assert(strcmp(exec_scpi("LIST:STEP? 2"), "2,CURR,1.500,2.000") == 0);
    assert(strcmp(exec_scpi("LIST:STAT?"), "0,0,0,0.00") == 0);

    exec_scpi("FUNC:MODE LIST");
    assert(strcmp(exec_scpi("FUNC:MODE?"), "LIST") == 0);
    exec_scpi("LIST:COUN 4; LIST:REP 2");
    exec_scpi("LIST:STEP 1,CURR,1.0,0.10");
    exec_scpi("LIST:STEP 2,VOLT,12.0,0.10");
    exec_scpi("LIST:STEP 3,RES,50.0,0.10");
    exec_scpi("LIST:STEP 4,POW,20.0,0.10");
    assert(strcmp(exec_scpi("LIST:STEP? 2"), "2,VOLT,12.000,0.100") == 0);
    assert(strcmp(exec_scpi("LIST:STEP? 3"), "3,RES,50.000,0.100") == 0);
    assert(strcmp(exec_scpi("LIST:STEP? 4"), "4,POW,20.000,0.100") == 0);
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);

    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn && g_ctrl.sList.bRunning);
    assert(strcmp(exec_scpi("LIST:STAT?"), "1,1,1,0.10") == 0);
    // Reject LIST mutations while running (-221)
    exec_scpi("LIST:COUN 2");          assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi("LIST:REP 3");           assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi("LIST:STEP 1,CURR,2,1"); assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);

    // Step through 2 full cycles (8 steps * 20 ticks = 160 ticks @ 5 ms = 800 ms)
    vEl15SessLogInit(&sLog);
    for (uint32_t k = 0U; k < 20U; k++) { // Step 1 -> Step 2 (cyc 1)
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 32.0f, 0.005f, 0U);
        vEl15SessLogTick(&sLog, &g_ctrl, 2000U + k * 5U);
    }
    assert(g_ctrl.sList.bRunning && g_ctrl.sList.u8ActiveStep == 1U && g_ctrl.sList.u16ActiveCyc == 1U);
    assert(strcmp(exec_scpi("LIST:STAT?"), "1,2,1,0.10") == 0);
    // E3-F1: Duplicate idempotent INP ON mid-LIST must NOT restart Step 1 / Cycle 1
    exec_scpi("INP ON");
    assert(g_ctrl.sList.bRunning && strcmp(exec_scpi("LIST:STAT?"), "1,2,1,0.10") == 0);
    for (uint32_t k = 20U; k < 80U; k++) { // Step 2, 3, 4 -> Cycle 2 Step 1
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 32.0f, 0.005f, 0U);
        vEl15SessLogTick(&sLog, &g_ctrl, 2000U + k * 5U);
    }
    assert(g_ctrl.sList.bRunning && g_ctrl.sList.u8ActiveStep == 0U && g_ctrl.sList.u16ActiveCyc == 2U);
    assert(strcmp(exec_scpi("LIST:STAT?"), "1,1,2,0.10") == 0);
    for (uint32_t k = 80U; k < 160U; k++) { // Finish Cycle 2 -> auto-stop!
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 1.0f, 32.0f, 0.005f, 0U);
        vEl15SessLogTick(&sLog, &g_ctrl, 2000U + k * 5U);
    }
    assert(!g_ctrl.bLoadOn && !g_ctrl.sList.bRunning && g_ctrl.bListDoneEvent);
    assert(strcmp(exec_scpi("LIST:STAT?"), "0,0,0,0.00") == 0);
    vEl15SessLogTick(&sLog, &g_ctrl, 3000U);
    assert(sLog.bFlushPending && xEl15SessLogFlush(&sLog, &g_ctrl, &sSt) >= 1);

    // 3. Infinite repeat (REP 0) wraps cleanly across 5 full cycles
    exec_scpi("LIST:COUN 2; LIST:REP 0; LIST:STEP 1,CURR,0.5,0.05; LIST:STEP 2,CURR,1.0,0.05; INP ON");
    for (uint32_t k = 0U; k < 100U; k++) { // 500 ms = 5 full 2-step cycles
        u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 0.8f, 32.0f, 0.005f, 0U);
    }
    assert(g_ctrl.bLoadOn && g_ctrl.sList.bRunning && g_ctrl.sList.u16ActiveCyc == 6U && !g_ctrl.bListDoneEvent);
    exec_scpi("INP OFF");
    assert(!g_ctrl.bLoadOn && !g_ctrl.sList.bRunning);

    // 4. P1 pre-flight atomic validation rejects ANY step > OxP before gate turns ON
    const char *pcMsg = NULL;
    exec_scpi("LIST:COUN 4; LIST:REP 1");
    exec_scpi("LIST:STEP 1,CURR,0.5,0.1; LIST:STEP 2,VOLT,10.0,0.1; LIST:STEP 3,CURR,5.0,0.1; LIST:STEP 4,POW,10.0,0.1");
    exec_scpi("CURR:PROT 2.0");
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, &pcMsg) && strcmp(pcMsg, "LIST > OxP!") == 0);
    exec_scpi("*CLS");
    exec_scpi("INP ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221 && !g_ctrl.bLoadOn && !g_ctrl.sList.bRunning);
    exec_scpi("CURR:PROT 12.5");

    exec_scpi("VOLT:PROT 8.0"); // Step 2 VOLT 10 V > 8 V OVP
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, &pcMsg) && strcmp(pcMsg, "LIST > OxP!") == 0);
    exec_scpi("INP ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221 && !g_ctrl.bLoadOn);
    exec_scpi("VOLT:PROT 62.0");

    exec_scpi("POW:PROT 5.0"); // Step 4 POW 10 W > 5 W OPP
    assert(bEl15CtrlHasLimitConflict(&g_ctrl, &pcMsg) && strcmp(pcMsg, "LIST > OxP!") == 0);
    exec_scpi("INP ON");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221 && !g_ctrl.bLoadOn);
    exec_scpi("POW:PROT 153.0");

    // 5. Mid-sequence protection fault aborts immediately + *RST aborts cleanly
    exec_scpi("INP ON");
    assert(g_ctrl.bLoadOn && g_ctrl.sList.bRunning);
    assert((u16El15CtrlUpdateMeas(&g_ctrl, 65.0f, 1.0f, 32.0f, 0.005f, 0U) & EL15_FLT_OVP) != 0U);
    assert(!g_ctrl.bLoadOn && !g_ctrl.sList.bRunning && strcmp(exec_scpi("LIST:STAT?"), "0,0,0,0.00") == 0);
    u16El15CtrlUpdateMeas(&g_ctrl, 12.0f, 0.0f, 32.0f, 0.005f, 0U);
    exec_scpi("INP:PROT:CLE; INP ON");
    assert(g_ctrl.bLoadOn && g_ctrl.sList.bRunning);
    exec_scpi("*RST");
    assert(!g_ctrl.bLoadOn && !g_ctrl.sList.bRunning && g_ctrl.eOpMode == EL15_OPMODE_FIXED);

    // 6. SCPI -222 / -224 bounds validation
    const char *apcBad222[] = {
        "LIST:COUN 0", "LIST:COUN 17", "LIST:REP -1", "LIST:REP 10000",
        "LIST:STEP 0,CURR,1,1", "LIST:STEP 17,CURR,1,1",
        "LIST:STEP 1,CURR,12.5,1", "LIST:STEP 1,VOLT,0.05,1", "LIST:STEP 1,VOLT,61.0,1",
        "LIST:STEP 1,RES,0.05,1", "LIST:STEP 1,POW,155.0,1",
        "LIST:STEP 1,CURR,1.0,0.01", "LIST:STEP? 17"
    };
    for (size_t k = 0U; k < sizeof(apcBad222) / sizeof(apcBad222[0]); k++) {
        exec_scpi("*CLS");
        (void)exec_scpi(apcBad222[k]);
        assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);
    }
    exec_scpi("*CLS");
    exec_scpi("LIST:STEP 1,BOGUS,1,1");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -224);

    vEl15StorageUnmount(&sSt);
    printf("[PASS] test_list_and_timer_mode (TIM countdown+flush, 4-mode LIST, REP 0/2, pre-flight OxP, fault abort)\n");
}

static void test_web_bundle_hosting(void)
{
    static guarded_nor_t sNor;
    el15_storage_t sSt;
    el15_ota_t sOta;
    int iCode = 0;
    char acMsg[64];

    memset(sNor.au8Mem, 0xFF, sizeof(sNor.au8Mem));
    sNor.u32ProgCnt = sNor.u32EraseCnt = 0U;
    sNor.i32FailProgAfter = -1;
    sNor.psGuardCtrl = &g_ctrl;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    el15_blkdev_t sDev = { xGuardNorRd, xGuardNorWr, xGuardNorEr, &sNor, 2048U, 152U };
    assert(xEl15StorageMount(&sSt, &sDev, true) == 0);
    vEl15OtaInit(&sOta, &sSt);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.3.2-HW2.0") == 0);
    vEl15ScpiBindStorage(&sSt, &sOta);

    // 1. Empty state on USB (ch0) and BLE (ch1); READ? returns -222
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), "0,00000000," EL15_FW_VERSION) == 0);
    assert(strcmp(exec_scpi_ch(1, "SYST:WEB:INFO?"), "0,00000000," EL15_FW_VERSION) == 0);
    exec_scpi_ch(0, "*CLS");
    exec_scpi_ch(0, "SYST:WEB:READ? 0,16");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);

    // 2. P1 Security & Safety Gates: BLE write -> -200, DIAG OFF -> -221, Load ON -> -221, > 64 KiB -> -222
    exec_scpi_ch(1, "*CLS");
    exec_scpi_ch(1, "SYST:WEB:BEG 16,\"12345678\"");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -200);
    exec_scpi_ch(1, "SYST:WEB:DATA \"AABB\"");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -200);
    exec_scpi_ch(1, "SYST:WEB:FIN");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -200);

    exec_scpi_ch(0, "*CLS");
    exec_scpi_ch(0, "SYST:WEB:BEG 16,\"12345678\""); // DIAG OFF -> -221
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);

    exec_scpi_ch(0, "SYST:DIAG ON; CURR 1.0; INP ON");
    assert(g_ctrl.bLoadOn);
    exec_scpi_ch(0, "SYST:WEB:BEG 16,\"12345678\""); // Load ON -> -221
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(0, "INP OFF");

    exec_scpi_ch(0, "SYST:WEB:BEG 65537,\"12345678\""); // > 64 KiB -> -222
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -222);

    // 3. Valid multi-chunk upload (2048 B) -> commit -> INFO? -> full USB & BLE paged READ?
    uint8_t au8Payload[2048];
    for (size_t i = 0U; i < sizeof(au8Payload); i++) {
        au8Payload[i] = (uint8_t)((i * 73U + 19U) & 0xFFU);
    }
    uint32_t u32Crc = u32El15Crc32(au8Payload, sizeof(au8Payload));
    char acCmd[512];
    snprintf(acCmd, sizeof(acCmd), "SYST:WEB:BEG %u,\"%08lX\"", (unsigned)sizeof(au8Payload), (unsigned long)u32Crc);
    exec_scpi_ch(0, acCmd);
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);

    static const char kHex[] = "0123456789ABCDEF";
    for (size_t off = 0U; off < sizeof(au8Payload); off += 160U) {
        size_t chunk = (sizeof(au8Payload) - off > 160U) ? 160U : (sizeof(au8Payload) - off);
        int k = snprintf(acCmd, sizeof(acCmd), "SYST:WEB:DATA \"");
        for (size_t j = 0U; j < chunk; j++) {
            acCmd[k++] = kHex[au8Payload[off + j] >> 4];
            acCmd[k++] = kHex[au8Payload[off + j] & 0x0FU];
        }
        acCmd[k++] = '"';
        acCmd[k] = '\0';
        exec_scpi_ch(0, acCmd);
        assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    }
    exec_scpi_ch(0, "SYST:WEB:FIN");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);

    char acExpInfo[64];
    snprintf(acExpInfo, sizeof(acExpInfo), "%u,%08lX,%s", (unsigned)sizeof(au8Payload), (unsigned long)u32Crc, EL15_FW_VERSION);
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), acExpInfo) == 0);
    assert(strcmp(exec_scpi_ch(1, "SYST:WEB:INFO?"), acExpInfo) == 0);

    // Full read-back over BLE (ch1) while Load is ON (verifies P1 zero-Flash-write read-only path!)
    exec_scpi_ch(0, "INP ON");
    assert(g_ctrl.bLoadOn);
    uint32_t u32PrBefore = sNor.u32ProgCnt, u32ErBefore = sNor.u32EraseCnt;
    uint8_t au8ReadBack[sizeof(au8Payload)];
    for (size_t off = 0U; off < sizeof(au8Payload); off += 256U) {
        snprintf(acCmd, sizeof(acCmd), "SYST:WEB:READ? %u,256", (unsigned)off);
        const char *pcHex = exec_scpi_ch(1, acCmd);
        int iDec = xEl15HexDecode(pcHex, au8ReadBack + off, 256U);
        assert(iDec == 256);
    }
    assert(memcmp(au8ReadBack, au8Payload, sizeof(au8Payload)) == 0);
    // Tail clamp check: offset=2000, len=256 -> returns 48 B (96 hex chars)
    const char *pcTail = exec_scpi_ch(1, "SYST:WEB:READ? 2000,256");
    assert(strlen(pcTail) == 96U);
    assert(sNor.u32ProgCnt == u32PrBefore && sNor.u32EraseCnt == u32ErBefore);
    exec_scpi_ch(0, "INP OFF");

    // 4. OTA-active conflict rejection (R2-01 isolation of psStorage->au8FileBuf)
    snprintf(acCmd, sizeof(acCmd), "SYST:OTA:BEG 1024,\"%08lX\"", (unsigned long)u32Crc);
    exec_scpi_ch(0, acCmd);
    assert(sOta.eState == el15OTA_STAGING);
    exec_scpi_ch(0, "SYST:WEB:READ? 0,16");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(0, "SYST:WEB:BEG 16,\"12345678\"");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(0, "SYST:OTA:ABOR");
    assert(sOta.eState == el15OTA_IDLE);

    // 5. CRC mismatch on FINish -> -200 AND preserves previously committed /web/app.gz untouched!
    exec_scpi_ch(0, "SYST:WEB:BEG 4,\"DEADBEEF\"");
    exec_scpi_ch(0, "SYST:WEB:DATA \"01020304\"");
    exec_scpi_ch(0, "SYST:WEB:FIN");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -200);
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), acExpInfo) == 0);

    // 6. Power-loss mid-upload orphan /web/app.tmp cleaned on remount; committed bundle survives!
    exec_scpi_ch(0, "SYST:WEB:BEG 32,\"11223344\"");
    exec_scpi_ch(0, "SYST:WEB:DATA \"AABBCCDD\"");
    assert(sSt.bWebStaging);
    vEl15StorageUnmount(&sSt);
    assert(xEl15StorageMount(&sSt, &sDev, false) == 0);
    struct lfs_info sInf;
    assert(lfs_stat(&sSt.sLfs, "/web/app.tmp", &sInf) != LFS_ERR_OK);
    assert(!sSt.bWebStaging && sSt.u32WebSize == sizeof(au8Payload) && sSt.u32WebCrc32 == u32Crc);
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), acExpInfo) == 0);

    // 6b. W-F5: SYST:DIAG OFF and 5-min DIAG timeout both clean orphan /web/app.tmp & reset bWebStaging
    exec_scpi_ch(0, "SYST:WEB:BEG 32,\"11223344\"");
    exec_scpi_ch(0, "SYST:WEB:DATA \"AABBCCDD\"");
    assert(sSt.bWebStaging && lfs_stat(&sSt.sLfs, "/web/app.tmp", &sInf) == LFS_ERR_OK);
    exec_scpi_ch(0, "SYST:DIAG OFF");
    assert(!sSt.bWebStaging && lfs_stat(&sSt.sLfs, "/web/app.tmp", &sInf) != LFS_ERR_OK);
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), acExpInfo) == 0);

    exec_scpi_ch(0, "SYST:DIAG ON");
    vEl15ScpiTick(5000U);
    exec_scpi_ch(0, "SYST:WEB:BEG 32,\"11223344\"");
    exec_scpi_ch(0, "SYST:WEB:DATA \"AABBCCDD\"");
    assert(sSt.bWebStaging && lfs_stat(&sSt.sLfs, "/web/app.tmp", &sInf) == LFS_ERR_OK);
    vEl15ScpiTick(6000U);
    vEl15ScpiTick(306000U);
    assert(!g_ctrl.bDiagUnlocked && !sSt.bWebStaging);
    assert(lfs_stat(&sSt.sLfs, "/web/app.tmp", &sInf) != LFS_ERR_OK);
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), acExpInfo) == 0);
    exec_scpi_ch(0, "SYST:DIAG ON");

    // 7. Clear via SYST:WEB:BEG 0,"0"
    exec_scpi_ch(0, "SYST:WEB:BEG 0,\"0\"");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    assert(strcmp(exec_scpi_ch(0, "SYST:WEB:INFO?"), "0,00000000," EL15_FW_VERSION) == 0);
    exec_scpi_ch(0, "SYST:DIAG OFF");

    vEl15StorageUnmount(&sSt);
    printf("[PASS] test_web_bundle_hosting (2048 B upload, BLE Load-ON read, CRC/OTA/orphan/gate proofs)\n");
}

static int16_t i16MeasureFooterSpec(const char *pcSpec)
{
    char acBuf[80];
    strncpy(acBuf, pcSpec, sizeof(acBuf) - 1U);
    acBuf[sizeof(acBuf) - 1U] = '\0';
    int16_t i16Sum = 0;
    int iPairs = 0;
    char *p = acBuf;
    while (*p && iPairs < 4) {
        char *pcK = p;
        while (*p && *p != '\t') p++;
        char *pcL = NULL;
        if (*p == '\t') {
            *p++ = '\0';
            pcL = p;
            while (*p && *p != '\t') p++;
            if (*p == '\t') *p++ = '\0';
        }
        int16_t i16Kw = i16El15StripMeasureAa(pcK, el15FONT_MD);
        int16_t i16Lw = (pcL && pcL[0]) ? i16El15StripMeasureAa(pcL, el15FONT_MD) : 0;
        i16Sum = (int16_t)(i16Sum + i16Kw + (i16Lw > 0 ? (5 + i16Lw) : 0));
        iPairs++;
    }
    if (iPairs > 1) i16Sum = (int16_t)(i16Sum + 6 * (iPairs - 1)); // Minimum 6 px gap
    return i16Sum;
}

static void test_stage_f1_seq_boot_and_list_ui(void)
{
    static guarded_nor_t sNor;
    static uint16_t au16FbRef[el15LCD_W * el15LCD_H];
    static uint16_t au16FbSlice[el15LCD_W * el15LCD_H];
    static uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    static el15_hist_t sH;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;
    el15_storage_t sSt;
    el15_ota_t sOta;
    int iCode = 0;
    char acMsg[64];

    memset(sNor.au8Mem, 0xFF, sizeof(sNor.au8Mem));
    sNor.u32ProgCnt = sNor.u32EraseCnt = 0U;
    sNor.i32FailProgAfter = -1;
    sNor.psGuardCtrl = &g_ctrl;

    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15HistInit(&sH);
    el15_blkdev_t sDev = { xGuardNorRd, xGuardNorWr, xGuardNorEr, &sNor, 2048U, 152U };
    assert(xEl15StorageMount(&sSt, &sDev, true) == 0);
    vEl15OtaInit(&sOta, &sSt);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.3.2-HW2.0") == 0);
    vEl15ScpiBindStorage(&sSt, &sOta);

    // 1. #8: SCPI TRAN & LIST edits auto-persist to /cfg/seq.bin when load_on == false; TIM stays volatile
    exec_scpi("TRAN:MODE PULS; TRAN:ALEV 0.25; TRAN:BLEV 2.50; TRAN:FREQ 125; TRAN:DCYC 35; TRAN:PWID 0.075");
    exec_scpi("LIST:COUN 4; LIST:REP 3; TIM 120");
    exec_scpi("LIST:STEP 1,CURR,0.75,0.50");
    exec_scpi("LIST:STEP 2,VOLT,12.5,1.25");
    exec_scpi("LIST:STEP 3,RES,40.0,2.50");
    exec_scpi("LIST:STEP 4,POW,25.0,0.20");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    assert(g_ctrl.u32TimerDur_ms == 120000UL);

    // Simulate clean power cycle: unmount/remount + fresh ctrl init + load /cfg/seq.bin
    vEl15StorageUnmount(&sSt);
    assert(xEl15StorageMount(&sSt, &sDev, false) == 0);
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15StorageLoadSeqCtrl(&sSt, &g_ctrl) == 0);
    assert(!g_ctrl.bLoadOn && g_ctrl.u32TimerDur_ms == 0UL);
    assert(g_ctrl.sTran.eMode == EL15_TRAN_PULS && g_ctrl.sTran.u8ActiveLvl == (uint8_t)EL15_TRAN_LVL_OFF);
    assert(fabsf(g_ctrl.sTran.fLevelA_A - 0.25f) < 1e-5f && fabsf(g_ctrl.sTran.fLevelB_A - 2.50f) < 1e-5f);
    assert(fabsf(g_ctrl.sTran.fFreq_Hz - 125.0f) < 1e-3f && fabsf(g_ctrl.sTran.fDuty_pct - 35.0f) < 1e-3f);
    assert(fabsf(g_ctrl.sTran.fPwidth_s - 0.075f) < 1e-5f);
    assert(g_ctrl.sList.u8Count == 4U && g_ctrl.sList.u16Repeat == 3U && !g_ctrl.sList.bRunning);
    assert(g_ctrl.sList.asSteps[0].eFunc == EL15_FUNC_CURR && fabsf(g_ctrl.sList.asSteps[0].fLevel - 0.75f) < 1e-5f && g_ctrl.sList.asSteps[0].u32Dwell_ms == 500UL);
    assert(g_ctrl.sList.asSteps[1].eFunc == EL15_FUNC_VOLT && fabsf(g_ctrl.sList.asSteps[1].fLevel - 12.5f) < 1e-4f && g_ctrl.sList.asSteps[1].u32Dwell_ms == 1250UL);
    assert(g_ctrl.sList.asSteps[2].eFunc == EL15_FUNC_RES  && fabsf(g_ctrl.sList.asSteps[2].fLevel - 40.0f) < 1e-4f && g_ctrl.sList.asSteps[2].u32Dwell_ms == 2500UL);
    assert(g_ctrl.sList.asSteps[3].eFunc == EL15_FUNC_POW  && fabsf(g_ctrl.sList.asSteps[3].fLevel - 25.0f) < 1e-4f && g_ctrl.sList.asSteps[3].u32Dwell_ms == 200UL);

    // 2. #8: *RST resets volatile working TRAN & LIST without deleting /cfg/seq.bin
    exec_scpi("*RST");
    assert(g_ctrl.sTran.eMode == EL15_TRAN_CONT && g_ctrl.sList.u8Count == 2U && g_ctrl.sList.u16Repeat == 1U);
    assert(xEl15StorageLoadSeqCtrl(&sSt, &g_ctrl) == 0);
    assert(g_ctrl.sTran.eMode == EL15_TRAN_PULS && g_ctrl.sList.u8Count == 4U && g_ctrl.sList.u16Repeat == 3U);

    // 3. #8 P1 Hard Invariant: ZERO Flash writes when load_on == true (both SCPI and direct API)
    exec_scpi("FUNC:MODE FIX; CURR 1.0; INP ON");
    assert(g_ctrl.bLoadOn);
    uint32_t u32Pr0 = sNor.u32ProgCnt, u32Er0 = sNor.u32EraseCnt;
    exec_scpi("TRAN:ALEV 0.5; TRAN:BLEV 3.0; TRAN:FREQ 200; TRAN:DCYC 60; TRAN:PWID 0.02");
    exec_scpi("LIST:COUN 5; LIST:REP 2; LIST:STEP 1,CURR,2.0,1.0");
    assert(xEl15StorageSaveSeqCtrl(&sSt, &g_ctrl) == -1);
    assert(sNor.u32ProgCnt == u32Pr0 && sNor.u32EraseCnt == u32Er0);
    exec_scpi("INP OFF");

    // 4. #8: CRC32 corruption rejected (-4) and safe defaults preserved
    el15_seq_cfg_t sRaw;
    assert(xEl15StorageLoadSeq(&sSt, &sRaw) == 0);
    sRaw.u32Crc32 ^= 0x00010000UL;
    lfs_file_t sF;
    assert(lfs_file_opencfg(&sSt.sLfs, &sF, "/cfg/seq.bin", LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &sSt.sFileCfg) == LFS_ERR_OK);
    assert(lfs_file_write(&sSt.sLfs, &sF, &sRaw, sizeof(sRaw)) == (lfs_ssize_t)sizeof(sRaw));
    assert(lfs_file_close(&sSt.sLfs, &sF) == LFS_ERR_OK);
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15StorageLoadSeq(&sSt, &sRaw) == -4);
    assert(xEl15StorageLoadSeqCtrl(&sSt, &g_ctrl) == -4);
    assert(g_ctrl.sTran.eMode == EL15_TRAN_CONT && g_ctrl.sList.u8Count == 2U);

    // 5. #8: Valid CRC32 with out-of-range / NaN fields falls back safely per field
    memset(&sRaw, 0, sizeof(sRaw));
    sRaw.u8TranMode    = 9U;      // Invalid -> keep default CONT
    sRaw.u8ListCount   = 99U;     // Invalid -> keep default 2
    sRaw.u16ListRepeat = 20000U;  // Invalid -> keep default 1
    sRaw.fTranA_A      = NAN;     // Invalid -> keep default 0.1 A
    sRaw.fTranB_A      = 99.0f;   // Invalid -> keep default 1.0 A
    sRaw.fTranFreq_Hz  = 50.0f;   // Valid -> apply 50 Hz
    sRaw.fTranDuty_pct = 150.0f;  // Invalid -> keep default 50%
    sRaw.fTranPw_s     = -1.0f;   // Invalid -> keep default 0.05 s
    sRaw.asSteps[0]    = (el15_seq_step_t){ (uint8_t)EL15_FUNC_VOLT, {0}, 15.0f, 500UL }; // Valid
    sRaw.asSteps[1]    = (el15_seq_step_t){ 9U,                      {0}, 999.0f, 10UL }; // Invalid -> default
    assert(xEl15StorageSaveSeq(&sSt, &sRaw) == 0);
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15StorageLoadSeqCtrl(&sSt, &g_ctrl) == 0);
    assert(g_ctrl.sTran.eMode == EL15_TRAN_CONT && fabsf(g_ctrl.sTran.fLevelA_A - 0.1f) < 1e-5f);
    assert(fabsf(g_ctrl.sTran.fLevelB_A - 1.0f) < 1e-5f && fabsf(g_ctrl.sTran.fFreq_Hz - 50.0f) < 1e-3f);
    assert(fabsf(g_ctrl.sTran.fDuty_pct - 50.0f) < 1e-3f && fabsf(g_ctrl.sTran.fPwidth_s - 0.05f) < 1e-5f);
    assert(g_ctrl.sList.u8Count == 2U && g_ctrl.sList.u16Repeat == 1U);
    assert(g_ctrl.sList.asSteps[0].eFunc == EL15_FUNC_VOLT && fabsf(g_ctrl.sList.asSteps[0].fLevel - 15.0f) < 1e-4f);
    assert(g_ctrl.sList.asSteps[1].eFunc == EL15_FUNC_CURR && fabsf(g_ctrl.sList.asSteps[1].fLevel - 1.5f) < 1e-4f);

    // 6. #11: SYST:BOOT:MODE TRAN (7) & LIST (8) SCPI + LittleFS settings persistence (Load always OFF)
    exec_scpi("SYST:BOOT:MODE TRAN");
    assert(strcmp(exec_scpi("SYST:BOOT:MODE?"), "TRAN") == 0 && g_ctrl.u8BootMode == 7U);
    exec_scpi("SYST:BOOT:MODE TRANsient");
    assert(strcmp(exec_scpi("SYST:BOOT:MODE?"), "TRAN") == 0 && g_ctrl.u8BootMode == 7U);
    exec_scpi("SYST:BOOT:MODE LIST");
    assert(strcmp(exec_scpi("SYST:BOOT:MODE?"), "LIST") == 0 && g_ctrl.u8BootMode == 8U);
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    exec_scpi("SYST:BOOT:MODE BOGUS");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -224);

    el15_settings_t sSetOut, sSetIn;
    memset(&sSetOut, 0, sizeof(sSetOut));
    sSetOut.u8BootMode = g_ctrl.u8BootMode;
    assert(xEl15StorageSaveSettings(&sSt, &sSetOut) == 0);
    assert(xEl15StorageLoadSettings(&sSt, &sSetIn) == 0 && sSetIn.u8BootMode == 8U);
    sSetOut.u8BootMode = 7U;
    assert(xEl15StorageSaveSettings(&sSt, &sSetOut) == 0);
    assert(xEl15StorageLoadSettings(&sSt, &sSetIn) == 0 && sSetIn.u8BootMode == 7U);
    assert(!g_ctrl.bLoadOn);

    // 7. #9: Exact pixel-width checks (footers <= 308 px; Card 3 inline <= 94 px) + strip parity
    static const char *const kFooters[] = {
        "◀▶\tStep\t▲▼\tMode\tOK\tSet\t↩\tEsc",
        "OK\tProt\tHoldOK\tPlot\t↩\tMode",
        "OK\tPlot\tHoldOK\tProt\t↩\tMode",
        "OK\tStep\tHoldOK\tCC-CP\t↩\tMode\t⏻\tRun",
    };
    int16_t i16MaxFootW = 0;
    for (size_t k = 0U; k < sizeof(kFooters) / sizeof(kFooters[0]); k++) {
        int16_t w = i16MeasureFooterSpec(kFooters[k]);
        assert(w <= 308);
        if (w > i16MaxFootW) i16MaxFootW = w;
    }
    static const char *const kStepLbls[] = { "◀ S16 CC ▶", "◀ S16 CV ▶", "◀ S16 CR ▶", "◀ S16 CP ▶" };
    int16_t i16MaxStepW = 0;
    for (size_t k = 0U; k < 4U; k++) {
        int16_t w = i16El15StripMeasureAa(kStepLbls[k], el15FONT_MD);
        assert(w <= 94);
        if (w > i16MaxStepW) i16MaxStepW = w;
    }

    el15_ctrl_t sUiCtrl = g_ctrl;
    sUiCtrl.eOpMode = EL15_OPMODE_LIST;
    sUiCtrl.sList.u8Count = 16U;
    sUiCtrl.sList.asSteps[15] = (el15_list_step_t){ EL15_FUNC_VOLT, 12.0f, 1000UL };
    sUiCtrl.sList.asSteps[2]  = (el15_list_step_t){ EL15_FUNC_CURR, 10.0f, 500UL };
    const struct { el15_screen_e eScr; uint8_t u8Foc; el15_inline_edit_t sInl; float fOcp; uint8_t u8Bm; } kUiCases[] = {
        { el15SCR_LIST,   3U, { true,  3U, (15 | (1 << 4)) }, 12.5f, 0U }, // Inline ◀S16 CV▶
        { el15SCR_LIST,   6U, { false, 0U, 0 },               12.5f, 0U }, // STATE IDLE Focus Ring
        { el15SCR_LIST,   6U, { false, 0U, 0 },                5.0f, 0U }, // CHECK S3 OxP Focus Ring
        { el15SCR_SYSTEM, 4U, { false, 0U, 0 },               12.5f, 7U }, // Boot Screen = TRAN
        { el15SCR_SYSTEM, 4U, { false, 0U, 0 },               12.5f, 8U }, // Boot Screen = LIST
    };
    for (size_t k = 0U; k < sizeof(kUiCases) / sizeof(kUiCases[0]); k++) {
        sUiCtrl.sSafety.sCfg.fOcp_A = kUiCases[k].fOcp;
        sUiCtrl.u8BootMode        = kUiCases[k].u8Bm;
        el15_ui_state_t sUi = { kUiCases[k].eScr, kUiCases[k].u8Foc, NULL, 0U, {0}, {0}, kUiCases[k].sInl, 0U, NULL, false };
        memset(au16FbRef,   0, sizeof(au16FbRef));
        memset(au16FbSlice, 0, sizeof(au16FbSlice));
        vEl15UiRenderFrame(&sUi, &sUiCtrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);
        el15_ui_frame_ctx_t sCtx;
        vEl15UiFrameBegin(&sCtx, &sUi, &sUiCtrl, &sH, false);
        uint32_t u32Strips = 0U;
        while (sCtx.bActive) {
            (void)bEl15UiFrameStep(&sCtx, &sUi, &sUiCtrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
            u32Strips++;
        }
        assert(u32Strips == 11U && memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
    }

    vEl15StorageUnmount(&sSt);
    printf("[PASS] test_stage_f1_seq_boot_and_list_ui "
           "(seq.bin RT/CRC/OOR/P1-zero-wr, boot TRAN/LIST, maxFoot=%dpx/308, maxStep=%dpx/94)\n",
           (int)i16MaxFootW, (int)i16MaxStepW);
}

static void test_stage_f3_dwell_timer_and_eco(void)
{
    // 1. #7: Exact integer dwell conversion at 86400.00 s (zero FP32 rounding loss) + 7-digit popover bounds
    int32_t i32DwellCs = 8640000; // 86400.00 s in centiseconds
    uint32_t u32Dwell_ms = (uint32_t)i32DwellCs * 10UL;
    assert(u32Dwell_ms == EL15_LIST_DWELL_MAX_MS && u32Dwell_ms == 86400000UL);
    assert(bEl15ListStepValidHw(EL15_FUNC_CURR, 1.0f, u32Dwell_ms));
    int32_t i32OddCs = 8639995; // 86399.95 s (would round in float*1000 above 16777 s)
    assert(((uint32_t)i32OddCs * 10UL) == 86399950UL);
    assert((int32_t)((86399950UL + 5UL) / 10UL) == i32OddCs);

    int16_t i16UnitW = i16El15StripMeasureAa("s", el15FONT_MD);
    int16_t i16PopW  = (int16_t)(7 * 23 + 12 + 8 + i16UnitW);
    int16_t i16TitleW = i16El15StripMeasureAa("Step Dwell", el15FONT_MD);
    int16_t i16RngW   = i16El15StripMeasureAa("0.1-86400.0s", el15FONT_MD);
    assert(i16PopW <= 280); // Fits inside 300 px popover with >= 10 px per side
    assert(i16TitleW + i16RngW + 16 <= 282); // Title + range inside 300 px header

    // 2. #6: Worst-case timer display widths on LOAD/BATT ("T24:00:00") and TRAN ("T86400s") + SYSTEM 7-row render
    int16_t i16PlotW = i16El15StripMeasureAa("PLOT▶", el15FONT_MD);
    int16_t i16HmsW  = i16El15StripMeasureAa("T24:00:00", el15FONT_MD);
    int16_t i16SecW  = i16El15StripMeasureAa("T86400s", el15FONT_MD);
    assert(i16PlotW + i16HmsW + 4 <= 133); // Fits inside 144 px LOAD Row 2 Right (x=178..311)
    assert(i16SecW <= 64);                 // Fits inside 68 px TRAN top-right hero box

    static uint16_t au16FbRef[el15LCD_W * el15LCD_H];
    static uint16_t au16FbSlice[el15LCD_W * el15LCD_H];
    static uint16_t au16Strip[el15LCD_W * el15STRIP_H];
    static el15_hist_t sH;
    el15_ctrl_t sUiCtrl;
    el15_prof_store_t sP;
    el15_disp_pwr_t sDp;
    el15_plot_ctrl_t sPlot;
    vEl15CtrlInit(&sUiCtrl, mock_gate_off);
    vEl15ProfInit(&sP);
    vEl15HistInit(&sH);
    vEl15DispPwrInit(&sDp, 0U);
    vEl15PlotInit(&sPlot, &sH, el15PLOT_DEFAULT_COLS);

    sUiCtrl.u32TimerDur_ms = 86400000UL;
    sUiCtrl.u32TimerRem_ms = 86400000UL;
    sUiCtrl.sList.asSteps[0].u32Dwell_ms = 86400000UL;

    // Render LIST + 7-digit EDIT_LIST_DWELL popover, SYSTEM rows 0..6, LOAD/BATT/TRAN with active timer
    const struct { el15_screen_e eScr; uint8_t u8F; bool bPop; } akCases[] = {
        { el15SCR_LIST,   5U, true  },
        { el15SCR_SYSTEM, 5U, false },
        { el15SCR_SYSTEM, 6U, false },
        { el15SCR_LOAD,   0U, false },
        { el15SCR_BATT,   0U, false },
        { el15SCR_TRAN,   0U, false },
    };
    for (size_t i = 0U; i < sizeof(akCases) / sizeof(akCases[0]); i++) {
        el15_ui_state_t sUi;
        memset(&sUi, 0, sizeof(sUi));
        sUi.eScreen = akCases[i].eScr;
        sUi.u8Focus = akCases[i].u8F;
        sUi.psPlot  = &sPlot;
        if (akCases[i].bPop) {
            sUi.sEdit.bActive     = true;
            sUi.sEdit.pcTitle     = "Step Dwell";
            sUi.sEdit.pcUnit      = "s";
            sUi.sEdit.i32Val      = 8640000;
            sUi.sEdit.i32Min      = 5;
            sUi.sEdit.i32Max      = 8640000;
            sUi.sEdit.u8TotalDigs = 7U;
            sUi.sEdit.u8FracDigs  = 2U;
            sUi.sEdit.u8CursorPos = 6U;
        }
        memset(au16FbRef, 0, sizeof(au16FbRef));
        memset(au16FbSlice, 0, sizeof(au16FbSlice));
        vEl15UiRenderFrame(&sUi, &sUiCtrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbRef);
        el15_ui_frame_ctx_t sCtx;
        vEl15UiFrameBegin(&sCtx, &sUi, &sUiCtrl, &sH, false);
        while (sCtx.bActive) {
            (void)bEl15UiFrameStep(&sCtx, &sUi, &sUiCtrl, &sP, &sH, &sDp, au16Strip, vHostFlushFb, au16FbSlice);
        }
        assert(memcmp(au16FbSlice, au16FbRef, sizeof(au16FbRef)) == 0);
    }

    // 3. #2: SYST:POW:ECO SCPI control (default 1, volatile, reset to 1 on *RST) + RX ring idle helper
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(g_ctrl.bEcoEnabled == true);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    assert(strcmp(exec_scpi("SYST:POW:ECO?"), "1") == 0);
    exec_scpi("SYST:POW:ECO OFF");
    assert(strcmp(exec_scpi("SYST:POW:ECO?"), "0") == 0 && !g_ctrl.bEcoEnabled);
    exec_scpi("SYST:POW:ECO 1");
    assert(strcmp(exec_scpi("SYST:POW:ECO?"), "1") == 0 && g_ctrl.bEcoEnabled);
    exec_scpi("SYST:POW:ECO 0");
    assert(!g_ctrl.bEcoEnabled);
    exec_scpi("*RST");
    assert(g_ctrl.bEcoEnabled && strcmp(exec_scpi("SYST:POW:ECO?"), "1") == 0);

    // 3b. P2-SCPI-01: Explicit SOUR:/SOURCE: prefixes on [SOURce:] commands (used by web/console.html)
    exec_scpi("SOUR:TIM 120");
    assert(strcmp(exec_scpi("SOUR:TIM?"), "120") == 0);
    assert(strcmp(exec_scpi("SOURCE:TIMER:REM?"), "0.00") == 0);
    assert(strcmp(exec_scpi("TIM?"), "120") == 0);
    exec_scpi("SOUR:TIM 0");
    assert(strcmp(exec_scpi("SOUR:TIM?"), "0") == 0);
    exec_scpi("SOUR:CURR 1.25");
    assert(strcmp(exec_scpi("SOUR:CURR?"), "1.25000") == 0);
    assert(strcmp(exec_scpi("SOURCE:FUNCTION:MODE?"), "FIX") == 0);
    assert(strcmp(exec_scpi("SOUR:LIST:COUN?"), "2") == 0);
    assert(strcmp(exec_scpi("SOUR:TRAN:MODE?"), "CONT") == 0);
    assert(strncmp(exec_scpi("SYST:ERR?"), "0,", 2) == 0);

    uint8_t au8RingBuf[32];
    el15_rx_ring_t sR;
    assert(xEl15RxRingInit(&sR, au8RingBuf, 32U) == 0);
    assert(bEl15RxRingIdle(&sR));
    uint8_t u8B = 'A';
    assert(xEl15RxRingPush(&sR, &u8B, 1U) == 1U);
    assert(!bEl15RxRingIdle(&sR));
    assert(eEl15RxRingPop(&sR, &u8B) == EL15_RX_POP_BYTE && bEl15RxRingIdle(&sR));

    // 4. #2: Progressive fan soft-start slew + P1 thermal safety floor immediate 100% bypass
    // 0 -> 100% with ECO ON: kick-start 25%, then +5% per 50 ms step -> 100% in 16 steps (800 ms)
    uint8_t u8Fan = 0U;
    uint8_t u8Steps = 0U;
    u8Fan = u8El15FanSlewStep(u8Fan, 100U, true, false);
    assert(u8Fan == 25U);
    u8Steps++;
    while (u8Fan < 100U) {
        uint8_t u8Prev = u8Fan;
        u8Fan = u8El15FanSlewStep(u8Fan, 100U, true, false);
        assert(u8Fan == u8Prev + 5U);
        u8Steps++;
    }
    assert(u8Fan == 100U && u8Steps == 16U);
    // Low target kick-start cap: 0 -> 20% stops at 20% (no overshoot to 25%)
    assert(u8El15FanSlewStep(0U, 20U, true, false) == 20U);
    // Step-downs apply immediately
    assert(u8El15FanSlewStep(100U, 40U, true, false) == 40U);
    assert(u8El15FanSlewStep(40U, 0U, true, false) == 0U);
    // ECO OFF jumps directly without ramp
    assert(u8El15FanSlewStep(0U, 80U, false, false) == 80U);
    // P1 Thermal Safety Floor Bypass: immediate 100% from 0% or mid-ramp even when target == 0%
    assert(u8El15FanSlewStep(0U, 0U, true, true) == 100U);
    assert(u8El15FanSlewStep(25U, 40U, true, true) == 100U);

    printf("[PASS] test_stage_f3_dwell_timer_and_eco "
           "(dwell=86400000ms popW=%dpx/280, T24=%dpx T86400s=%dpx/64, fanRamp=%u steps/800ms, P1 thermal bypass)\n",
           (int)i16PopW, (int)i16HmsW, (int)i16SecW, (unsigned)u8Steps);
}

#if EL15_ENABLE_PERF
static void test_dwt_perf_probe(void)
{
    vEl15CtrlInit(&g_ctrl, mock_gate_off);
    assert(xEl15ScpiInit(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);
    vEl15PerfReset();

    // 1. Bucket min/max/count + 32-bit CYCCNT wraparound subtraction (0xFFFFFFF0 -> 0x00000030 = 64 cycles)
    vEl15PerfRecordSpan(el15PERF_CTRL_200HZ, 0xFFFFFFF0UL, 0x00000030UL);
    vEl15PerfRecordSpan(el15PERF_CTRL_200HZ, 1000UL, 1500UL);
    vEl15PerfRecordSpan(el15PERF_CTRL_200HZ, 2000UL, 2032UL);
    const el15_perf_bucket_t *psB0 = psEl15PerfGet(el15PERF_CTRL_200HZ);
    assert(psB0 && psB0->u32Count == 3U && psB0->u32MinCyc == 32U && psB0->u32MaxCyc == 500U);
    assert(psB0->u32SumHi == 0U && psB0->u32SumLo == (64U + 500U + 32U));

    // 2. 32-bit -> 64-bit sum_hi:sum_lo carry across UINT32_MAX boundary
    vEl15PerfRecordSpan(el15PERF_UI_FRAME, 0UL, 0xA0000000UL);
    vEl15PerfRecordSpan(el15PERF_UI_FRAME, 0UL, 0x80000000UL);
    const el15_perf_bucket_t *psB2 = psEl15PerfGet(el15PERF_UI_FRAME);
    assert(psB2 && psB2->u32Count == 2U && psB2->u32SumHi == 1U && psB2->u32SumLo == 0x20000000UL);

    // 3. Populate all 6 buckets with max-width values to prove DIAG:PERF? never truncates
    for (uint8_t i = 0U; i < (uint8_t)el15PERF_COUNT; i++) {
        vEl15PerfRecordSpan((el15_perf_id_e)i, 0UL, 0xFFFFFFF0UL);
    }
    const char *pcAll = exec_scpi_ch(0, "DIAG:PERF?");
    size_t xAllLen = strlen(pcAll);
    assert(xAllLen > 100U && xAllLen < scpiREPLY_MAX - 16U);
    // Verify all 6 buckets present (5 ';' separators) and bucket 2 hex sum matches 0x000000021ffffff0
    int iSemi = 0;
    for (const char *p = pcAll; *p; p++) { if (*p == ';') iSemi++; }
    assert(iSemi == (int)el15PERF_COUNT - 1);
    const char *pcSingle = exec_scpi_ch(0, "DIAG:PERF? 2");
    assert(strcmp(pcSingle, "2,ui_frame,3,2147483648,4294967280,000000021ffffff0") == 0);

    // 4. Channel & DIAG gating: BT (ch1) blocked on DIAG:PERF? and DIAG:PERF:RES; USB requires SYST:DIAG ON for RES
    int iCode = 0; char acMsg[64];
    exec_scpi_ch(1, "*CLS");
    exec_scpi_ch(1, "DIAG:PERF?");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    exec_scpi_ch(1, "DIAG:PERF:RES");
    assert(xScpiErrPop(1, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);

    exec_scpi_ch(0, "SYST:DIAG OFF");
    exec_scpi_ch(0, "*CLS");
    exec_scpi_ch(0, "DIAG:PERF:RES");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 1 && iCode == -221);
    assert(psEl15PerfGet(el15PERF_CTRL_200HZ)->u32Count > 0U);

    exec_scpi_ch(0, "SYST:DIAG ON");
    exec_scpi_ch(0, "DIAG:PERF:RES");
    assert(xScpiErrPop(0, &iCode, acMsg, sizeof(acMsg)) == 0);
    assert(strcmp(exec_scpi_ch(0, "DIAG:PERF? 0"), "0,ctrl_200hz,0,0,0,0000000000000000") == 0);
    exec_scpi_ch(0, "SYST:DIAG OFF");
    printf("[PASS] test_dwt_perf_probe (all-bucket reply len=%zu/%u B)\n",
           xAllLen, (unsigned)scpiREPLY_MAX);
}
#endif

int main(void)
{
    test_safety_all_faults();
    test_battery_and_integration();
    test_scpi_full_surface();
    test_rx_ring_overflow_and_reset();
    test_profiles_and_disp_pwr();
    test_hist_non_clearing_and_spikes();
    test_adc_autodetect_and_strip_and_new_scpi();
    test_ui_all_screens_strip_render();
    test_littlefs_storage_and_scpi_ota();
#if EL15_ENABLE_ATK_PROTO
    test_atk_proto_and_scpi_coexistence();
#endif
    test_plot_pause_zoom_pan_and_popup();
    test_oem_factory_cal();
    test_audit_regressions();
    test_group_a_accuracy_and_migration();
    test_session_log_producer();
    test_ui_strip_sliced_parity_and_preemption();
    test_trace_data_export();
    test_transient_mode_and_safety();
    test_list_and_timer_mode();
    test_web_bundle_hosting();
    test_stage_f1_seq_boot_and_list_ui();
    test_stage_f3_dwell_timer_and_eco();
#if EL15_ENABLE_PERF
    test_dwt_perf_probe();
#endif
    printf("ALL C TESTS PASSED!\n");
    return 0;
}
