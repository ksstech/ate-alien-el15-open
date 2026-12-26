// SPDX-License-Identifier: AGPL-3.0-or-later
// test_el15.c — Comprehensive host C unit & safety tests (ASan + UBSan)
#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_profile.h"
#include "el15_rx_ring.h"
#include "el15_scpi.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_gate_off_calls = 0;
static el15_ctrl_t g_ctrl;
static char g_reply[2048];
static int g_reply_len = 0;

static void mock_gate_off(void)
{
    g_gate_off_calls++;
    g_ctrl.load_on = false;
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
    el15_ctrl_init(&g_ctrl, mock_gate_off);
    assert(!g_ctrl.load_on);
    assert(g_gate_off_calls >= 1);

    // Health-gated WDT
    el15_safety_hb_ctrl(&g_ctrl.safety, 100);
    el15_safety_hb_samp(&g_ctrl.safety, 100);
    assert(el15_safety_can_kick_wdt(&g_ctrl.safety, 200));
    assert(!el15_safety_can_kick_wdt(&g_ctrl.safety, 500));

    // OVP
    assert(el15_ctrl_set_load(&g_ctrl, true) == 0);
    assert(el15_ctrl_update_meas(&g_ctrl, 65.0, 1.0, 30.0, 0.1, 0) & EL15_FLT_OVP);
    assert(!g_ctrl.load_on && el15_ctrl_set_load(&g_ctrl, true) != 0);
    el15_ctrl_update_meas(&g_ctrl, 12.0, 0.0, 30.0, 0.1, 0);
    el15_safety_clear(&g_ctrl.safety);

    // OCP
    assert(el15_ctrl_set_load(&g_ctrl, true) == 0);
    assert(el15_ctrl_update_meas(&g_ctrl, 10.0, 13.0, 30.0, 0.1, 0) & EL15_FLT_OCP);
    assert(!g_ctrl.load_on);
    el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    el15_safety_clear(&g_ctrl.safety);

    // OPP
    assert(el15_ctrl_set_load(&g_ctrl, true) == 0);
    assert(el15_ctrl_update_meas(&g_ctrl, 20.0, 8.0, 30.0, 0.1, 0) & EL15_FLT_OPP); // 160 W > 153 W
    assert(!g_ctrl.load_on);
    el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    el15_safety_clear(&g_ctrl.safety);

    // OTP & NTC open
    assert(el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, 91.0, 0.1, 0) & EL15_FLT_OTP);
    el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, -40.0, 0.1, 0);
    assert(el15_safety_faults(&g_ctrl.safety) & EL15_FLT_NTC);
    el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    el15_safety_clear(&g_ctrl.safety);

    // Reverse polarity
    assert(el15_ctrl_update_meas(&g_ctrl, -1.0, 0.0, 30.0, 0.1, 0) & EL15_FLT_REV);
    el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    el15_safety_clear(&g_ctrl.safety);

    // NaN measurement triggers EXT_IC fault
    assert(el15_ctrl_update_meas(&g_ctrl, NAN, 0.0, 30.0, 0.1, 0) & EL15_FLT_EXT_IC);
    el15_ctrl_update_meas(&g_ctrl, 10.0, 0.0, 30.0, 0.1, 0);
    el15_safety_clear(&g_ctrl.safety);

    // UVP when load ON
    g_ctrl.safety.cfg.uvp_v = 9.0;
    g_ctrl.safety.cfg.uvp_enabled = true;
    assert(el15_ctrl_set_load(&g_ctrl, true) == 0);
    assert(el15_ctrl_update_meas(&g_ctrl, 8.5, 1.0, 30.0, 0.1, 0) & EL15_FLT_UVP);
    assert(!g_ctrl.load_on);
    printf("[PASS] test_safety_all_faults\n");
}

static void test_battery_and_integration(void)
{
    el15_ctrl_init(&g_ctrl, mock_gate_off);
    el15_ctrl_set_opmode(&g_ctrl, EL15_OPMODE_BATT);
    g_ctrl.batt_cutoff_v = 3.2;
    assert(el15_ctrl_set_load(&g_ctrl, true) == 0);

    // 10 seconds at 3.6 V, 1.8 A -> 0.005 Ah, 0.018 Wh
    for (int k = 0; k < 10; k++) {
        el15_ctrl_update_meas(&g_ctrl, 3.6, 1.8, 32.0, 1.0, 0);
    }
    assert(g_ctrl.load_on);
    assert(fabs(g_ctrl.meas.ah - 0.005) < 1e-6);
    assert(fabs(g_ctrl.meas.wh - 0.018) < 1e-6);
    assert(fabs(g_ctrl.meas.elapsed_s - 10.0) < 1e-6);

    // Drop to cutoff -> auto-OFF
    el15_ctrl_update_meas(&g_ctrl, 3.1, 1.8, 32.0, 1.0, 0);
    assert(!g_ctrl.load_on);
    printf("[PASS] test_battery_and_integration\n");
}

static void test_scpi_full_surface(void)
{
    el15_ctrl_init(&g_ctrl, mock_gate_off);
    assert(el15_scpi_init(&g_ctrl, "ALIENTEK,EL15-OPEN,TEST001,0.1.0") == 0);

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
    assert(g_ctrl.dfu_requested);

    // *SAV / *RCL + CRC32 tamper detection
    exec_scpi("CURR 3.75");
    exec_scpi("*SAV 2");
    exec_scpi("CURR 0.5");
    exec_scpi("*RCL 2");
    assert(fabs(atof(exec_scpi("CURR?")) - 3.75) < 1e-4);
    g_ctrl.sav[2].curr_a = 11.9;
    exec_scpi("*RCL 2");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -221);

    // BT name validation
    exec_scpi("SYST:COMM:BLE:NAME \"EL15PRO\"");
    assert(strcmp(exec_scpi("SYST:COMM:BLE:NAME?"), "EL15PRO") == 0);
    exec_scpi("SYST:COMM:BLE:NAME \"TOOLONGNAME123\"");
    assert(xScpiErrPop(0, &c0, msg, sizeof(msg)) == 1 && c0 == -223);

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
    printf("[PASS] test_scpi_full_surface\n");
}

static void test_rx_ring_overflow_and_reset(void)
{
    uint8_t storage[16];
    el15_rx_ring_t r;
    assert(el15_rx_ring_init(&r, storage, sizeof(storage)) == 0);

    const uint8_t s1[] = "CURR 1.0\nCURR 2.5\nVOLT 5.0\n";
    el15_rx_ring_push(&r, s1, strlen((const char *)s1));
    uint8_t b = 0; int got_ovf = 0;
    while (1) {
        el15_rx_pop_t ev = el15_rx_ring_pop(&r, &b);
        if (ev == EL15_RX_POP_EMPTY) break;
        if (ev == EL15_RX_POP_OVERFLOW) got_ovf = 1;
    }
    assert(got_ovf == 1);

    // Reset marker preserves bytes pushed after reset
    el15_rx_ring_push(&r, (const uint8_t *)"OLD\n", 4);
    el15_rx_ring_mark_reset(&r);
    el15_rx_ring_push(&r, (const uint8_t *)"*IDN?\n", 6);
    int got_rst = 0; char out[16]; int oi = 0;
    while (1) {
        el15_rx_pop_t ev = el15_rx_ring_pop(&r, &b);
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
    el15_ctrl_init(&g_ctrl, mock_gate_off);
    vEl15ProfInit(&sStore);
    assert(bEl15ProfVerify(&sStore));

    // Before selection, MODE banner shows default slot 0
    uint8_t u8Idx = 99U;
    const el15_profile_t *psP = psEl15ProfModeBanner(&sStore, &u8Idx);
    assert(psP && u8Idx == 0U && strcmp(psP->acName, "DEFAULT CC") == 0);

    // Select slot 1 -> load forced OFF, MODE banner updates to last-used slot 1
    assert(el15_ctrl_set_load(&g_ctrl, true) == 0);
    assert(xEl15ProfSelect(&sStore, 1U, &g_ctrl) == 0);
    assert(!g_ctrl.load_on);
    assert(g_ctrl.opmode == EL15_OPMODE_BATT);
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

int main(void)
{
    test_safety_all_faults();
    test_battery_and_integration();
    test_scpi_full_surface();
    test_rx_ring_overflow_and_reset();
    test_profiles_and_disp_pwr();
    printf("ALL C TESTS PASSED!\n");
    return 0;
}
