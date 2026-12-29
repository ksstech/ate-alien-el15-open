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

static volatile uint64_t g_sink = 0;

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void dummy_gate_off(void) { g_sink++; }

static void dummy_flush(int16_t y, int16_t h, const uint16_t *px, void *ud)
{
    (void)ud;
    g_sink += (uint64_t)(uint16_t)(y + h) + px[0] + px[(size_t)h * el15LCD_W - 1U];
}

static int dummy_scpi_wr(const void *p, int n, void *ud)
{
    (void)ud;
    if (p && n > 0) g_sink += (uint64_t)n + ((const uint8_t *)p)[0];
    return n;
}

static void pack_oem_key(uint8_t *sec, size_t *off, uint8_t key, const float vals[6])
{
    uint8_t raw[24];
    memcpy(raw, vals, 24U);
    for (size_t i = 0U; i < 24U; i++) {
        sec[(*off)++] = key;
        sec[(*off)++] = raw[i];
    }
}

static void init_sample_cal(el15_cal_t *cal)
{
    uint8_t sec501[el15CAL_OEM_SEC501_LEN];
    memset(sec501, 0xFF, sizeof(sec501));
    sec501[0] = 0xAAU; sec501[1] = 0xAAU;
    size_t off = 2U;
    const float v2[6] = { 323323.6875f, 925236.8125f, 6459963.0f, 0.09992f, 4.997241f, 50.003223f };
    const float v4[6] = { 323708.75f,   931444.1875f, 6521565.0f, 0.102336f, 4.997933f, 50.003819f };
    const float i1[6] = { 487504.1875f, 1074019.25f,  7072776.0f, 0.12934f, 0.586061f, 5.257259f };
    const float i2[6] = { 487855.8125f, 1074415.75f,  7073213.0f, 0.129309f, 0.586231f, 5.257518f };
    pack_oem_key(sec501, &off, 1U, v2);
    pack_oem_key(sec501, &off, 3U, v4);
    pack_oem_key(sec501, &off, 5U, i1);
    pack_oem_key(sec501, &off, 6U, i2);
    (void)bEl15CalLoadOemSector(cal, sec501, sizeof(sec501));

    uint8_t sec502[el15CAL_OEM_SEC502_LEN];
    memset(sec502, 0xFF, sizeof(sec502));
    sec502[0] = 0xAAU; sec502[1] = 0xAAU;
    const float dac[13] = {
        -18.905603f,
        0.12934f, 5.257259f, 590.882935f,
        0.25861f, 10.514575f, 295.437805f,
        1.438737f, 54.987663f, 56.583767f,
        1.423321f, 54.443275f, 57.148296f
    };
    uint8_t raw[52];
    memcpy(raw, dac, sizeof(raw));
    for (size_t i = 0U; i < sizeof(raw); i++) {
        sec502[2U + i * 2U] = 9U;
        sec502[3U + i * 2U] = raw[i];
    }
    (void)bEl15CalLoadOemDacSector(cal, sec502, sizeof(sec502));
}

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a, db = *(const double *)b;
    return (da < db) ? -1 : (da > db);
}

static void report_bench(const char *name, const double *runs, int n)
{
    double sorted[16];
    double sum = 0.0;
    for (int i = 0; i < n; i++) { sorted[i] = runs[i]; sum += runs[i]; }
    qsort(sorted, (size_t)n, sizeof(double), cmp_double);
    printf("  %-34s mean=%8.1f ns/op  median=%8.1f ns/op\n", name, sum / n, sorted[n / 2]);
}

int main(int argc, char **argv)
{
    const char *label = (argc > 1) ? argv[1] : "HEAD";

    static el15_ctrl_t ctrl;
    static el15_cal_t cal;
    static el15_hist_t hist, freeze;
    static el15_plot_ctrl_t plot;
    static el15_prof_store_t prof;
    static el15_disp_pwr_t disp;
    static uint16_t strip[el15LCD_W * el15STRIP_H];

    init_sample_cal(&cal);
    el15_ctrl_init(&ctrl, dummy_gate_off);
    vEl15ProfInit(&prof);
    vEl15DispPwrInit(&disp, 0U);
    vEl15HistInit(&hist);
    vEl15PlotInit(&plot, &freeze, el15PLOT_DEFAULT_COLS);
    for (uint32_t i = 0U; i < 600U; i++) {
        vEl15HistPush(&hist, 123450 + (int32_t)(i % 50U), 25000);
    }

    printf("=== HOST BENCHMARK [%s] (clang -O2, host CPU; silicon timing unverified) ===\n", label);
    const int RUNS = 5;
    double r[5];

    // 1. Control & safety hot path: el15_ctrl_update_meas (200,000 iters, load ON, CC)
    el15_ctrl_reset(&ctrl);
    ctrl.curr_a = 2.5f;
    el15_ctrl_set_load(&ctrl, true);
    for (int w = 0; w < 2; w++) {
        for (int i = 0; i < 50000; i++) {
            g_sink += el15_ctrl_update_meas(&ctrl, 12.345f, 2.500f, 42.3f, 0.005f, 0U);
        }
    }
    for (int run = 0; run < RUNS; run++) {
        el15_ctrl_reset(&ctrl);
        ctrl.curr_a = 2.5f;
        el15_ctrl_set_load(&ctrl, true);
        uint64_t t0 = now_ns();
        for (int i = 0; i < 200000; i++) {
            g_sink += el15_ctrl_update_meas(&ctrl, 12.345f, 2.500f, 42.3f, 0.005f, 0U);
        }
        uint64_t t1 = now_ns();
        r[run] = (double)(t1 - t0) / 200000.0;
    }
    report_bench("el15_ctrl_update_meas (200k)", r, RUNS);

    // 1b. Session log RAM producer tick (200,000 iters, load ON, outside 200 Hz hot path)
    static el15_sess_log_t sBenchLog;
    for (int run = 0; run < RUNS; run++) {
        vEl15SessLogInit(&sBenchLog);
        uint64_t t0 = now_ns();
        for (uint32_t i = 0U; i < 200000U; i++) {
            vEl15SessLogTick(&sBenchLog, &ctrl, i * 5U);
        }
        uint64_t t1 = now_ns();
        g_sink += sBenchLog.u16Count + sBenchLog.u32Period_ms;
        r[run] = (double)(t1 - t0) / 200000.0;
    }
    report_bench("vEl15SessLogTick (200k)", r, RUNS);

    // 2. Calibration & DAC loop (200,000 iters)
    for (int run = 0; run < RUNS; run++) {
        uint64_t t0 = now_ns();
        for (int i = 0; i < 200000; i++) {
            float fv = fEl15CalEval(&cal.sV2Wire, 1500000.0f + (float)(i & 1023));
            bool b2 = false;
            uint32_t dac = u32El15CalCcDac(&cal, 1.5f + (float)(i & 63) * 0.05f, &b2);
            uint16_t fine = 2000U;
            (void)bEl15CalTrimFine(2000U, 0.002f, cal.sDac.fCc2Slope, cal.sDac.fFineGain, &fine);
            g_sink += (uint64_t)dac + fine + (uint64_t)(fv > 0.0f);
        }
        uint64_t t1 = now_ns();
        r[run] = (double)(t1 - t0) / 200000.0;
    }
    report_bench("cal+CcDac+TrimFine (200k)", r, RUNS);

    // 3. UI Rendering (1,000 frames each)
    el15_ui_state_t ui_load  = { el15SCR_LOAD, 0U, &plot, 0U, {0}, {0}, {0}, 0U, NULL, false };
    el15_ui_state_t ui_plot  = { el15SCR_PLOT, 0U, &plot, 0U, {0}, {0}, {0}, 0U, NULL, false };
    el15_ui_state_t ui_help  = { el15SCR_MENU, 2U, &plot, 0U, {0}, {0}, {0}, 1U, NULL, false };
    el15_ui_state_t ui_topic = { el15SCR_SCPI_TOPIC, 0U, &plot, 2U, {0}, {0}, {0}, 0U, NULL, false };

    const char *ui_names[5] = {
        "UI LOAD (1k frames)", "UI PLOT LIVE (1k frames)", "UI PLOT HOLD (1k frames)",
        "UI HELP overlay (1k frames)", "UI SCPI_TOPIC (1k frames)"
    };
    el15_ui_state_t *ui_states[5] = { &ui_load, &ui_plot, &ui_plot, &ui_help, &ui_topic };
    for (int s = 0; s < 5; s++) {
        if (s == 1) plot.bPaused = false;
        if (s == 2) (void)eEl15PlotHandleKey(&plot, &hist, el15PKEY_OK, 1U);
        for (int w = 0; w < 50; w++) {
            vEl15UiRenderFrame(ui_states[s], &ctrl, &prof, &hist, &disp, strip, dummy_flush, NULL);
        }
        for (int run = 0; run < RUNS; run++) {
            uint64_t t0 = now_ns();
            for (int i = 0; i < 1000; i++) {
                vEl15UiRenderFrame(ui_states[s], &ctrl, &prof, &hist, &disp, strip, dummy_flush, NULL);
            }
            uint64_t t1 = now_ns();
            r[run] = (double)(t1 - t0) / 1000.0;
        }
        report_bench(ui_names[s], r, RUNS);
    }

    // 4. SCPI dispatch & formatting (10,000 / 2,000 iters each)
    el15_scpi_init(&ctrl, "ALIENTEK,EL15-OPEN,BENCH001,0.3.1-HW2.0");
    vEl15ScpiBindEnv(&prof, &disp, &hist);
    static scpi_t sctx;
    memset(&sctx, 0, sizeof(sctx));
    sctx.pfWrite = dummy_scpi_wr;
    sctx.Chan = 0;

    const char *cmds[4] = {
        "MEAS:VOLT?", "CURR 1.2345", "SYST:HELP? \"prot\",0", "SYST:HELP:JSON?"
    };
    const char *cnames[4] = {
        "SCPI MEAS:VOLT? (10k)", "SCPI CURR 1.2345 (10k)",
        "SCPI SYST:HELP? (10k)", "SCPI SYST:HELP:JSON? (2k)"
    };
    int citers[4] = { 10000, 10000, 10000, 2000 };
    for (int c = 0; c < 4; c++) {
        char buf[64];
        for (int w = 0; w < 100; w++) {
            strncpy(buf, cmds[c], sizeof(buf) - 1U); buf[sizeof(buf) - 1U] = '\0';
            vScpiExec(&sctx, buf);
        }
        for (int run = 0; run < RUNS; run++) {
            uint64_t t0 = now_ns();
            for (int i = 0; i < citers[c]; i++) {
                strncpy(buf, cmds[c], sizeof(buf) - 1U); buf[sizeof(buf) - 1U] = '\0';
                vScpiExec(&sctx, buf);
            }
            uint64_t t1 = now_ns();
            r[run] = (double)(t1 - t0) / (double)citers[c];
        }
        report_bench(cnames[c], r, RUNS);
    }

    return (g_sink == 0ULL) ? 1 : 0;
}
