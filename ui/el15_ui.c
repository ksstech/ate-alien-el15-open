// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap multi-screen strip UI renderer (320x170 RGB565)
#include "el15_ui.h"

#include <stdio.h>

// RGB565 palette matching docs/ui/*.svg mockups
#define COL_BG      0x0861U // #0A0E12
#define COL_CARD    0x10A3U // #131B24
#define COL_HDR     0x18E5U // #1A2430
#define COL_BORDER  0x2968U // #2A3A48
#define COL_TEXT    0xFFFFU // #FFFFFF
#define COL_MUTED   0x8430U // #8898A8
#define COL_VOLT    0x07DFU // #00F8FF cyan
#define COL_CURR    0xFD20U // #FFA400 amber
#define COL_POW     0x07EAU // #00FC50 green
#define COL_RES     0xB41FU // #B480FF purple
#define COL_ON      0x05A6U // #00B430 green pill
#define COL_OFF     0x4228U // #424442 grey pill
#define COL_FAULT   0xD800U // #D80000 red alarm
#define COL_SEL     0x1B9FU // #1C73FF highlight

static const char *pcFuncTag(el15_func_e eFunc)
{
    switch (eFunc) {
    case EL15_FUNC_CURR: return "CC";
    case EL15_FUNC_VOLT: return "CV";
    case EL15_FUNC_RES:  return "CR";
    case EL15_FUNC_POW:  return "CP";
    default:             return "--";
    }
}

static void vDrawHeader(el15_strip_t *psSt, const char *pcTitle, const el15_ctrl_t *psCtrl, const el15_disp_pwr_t *psDisp)
{
    char acTmp[32];
    vEl15StripRect(psSt, 0, 0, 320, 22, COL_HDR);
    vEl15StripRect(psSt, 0, 22, 320, 1, COL_BORDER);
    vEl15StripText(psSt, 6, 7, pcTitle, COL_TEXT, 1U);

    // Status badges: USB/BT, 4W/2W, T_HS, Load ON/OFF
    snprintf(acTmp, sizeof(acTmp), "%s %s %.0fC",
             psCtrl->bt_enabled ? "USB+BT" : "USB",
             psCtrl->remote_sense ? "4W" : "2W",
             psCtrl->meas.temp_c);
    vEl15StripText(psSt, 128, 7, acTmp, COL_MUTED, 1U);

    bool bFault = el15_safety_is_tripped(&psCtrl->safety);
    uint16_t u16Pill = bFault ? COL_FAULT : (psCtrl->load_on ? COL_ON : COL_OFF);
    const char *pcState = bFault ? "FAULT" : (psCtrl->load_on ? "ON" : "OFF");
    vEl15StripRect(psSt, 266, 3, 48, 16, u16Pill);
    vEl15StripText(psSt, 274, 7, pcState, COL_TEXT, 1U);
    (void)psDisp;
}

static void vRenderMain(el15_strip_t *psSt, const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    // Passive DUT voltmeter card (boot standby: LOAD OFF, MODE NONE)
    vEl15StripRect(psSt, 8, 30, 304, 62, COL_CARD);
    vEl15StripRectOutline(psSt, 8, 30, 304, 62, COL_BORDER);
    vEl15StripText(psSt, 16, 36, "DUT STANDBY VOLTMETER  MODE: NONE", COL_MUTED, 1U);
    snprintf(acBuf, sizeof(acBuf), "%.3f V", psCtrl->meas.meas_v);
    vEl15StripText(psSt, 16, 54, acBuf, COL_VOLT, 3U);

    // Active/last NVS profile banner
    vEl15StripRect(psSt, 8, 98, 304, 42, COL_CARD);
    vEl15StripRectOutline(psSt, 8, 98, 304, 42, COL_BORDER);
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "PROFILE P%u: %s", (unsigned)u8Idx, psP->acName);
        vEl15StripText(psSt, 16, 105, acBuf, COL_TEXT, 1U);
        snprintf(acBuf, sizeof(acBuf), "SET %.2fA  OVP %.1fV",
                 (double)psP->u32Set_mA / 1000.0, (double)psP->u32Ovp_mV / 1000.0);
        vEl15StripText(psSt, 16, 121, acBuf, COL_CURR, 1U);
    }
    vEl15StripText(psSt, 12, 152, "PRESS [MODE] TO SELECT  [RUN] DISABLED", COL_MUTED, 1U);
}

static void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    static const char *const apcTiles[6] = { "CC LOAD", "CV LOAD", "CR LOAD", "CP LOAD", "BATTERY", "PLOT" };
    char acBuf[44];

    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t x = (int16_t)(8 + (i % 3U) * 104);
        int16_t y = (int16_t)(30 + (i / 3U) * 44);
        bool bSel = (i == psUi->u8ModeCursor);
        vEl15StripRect(psSt, x, y, 96, 36, bSel ? COL_SEL : COL_CARD);
        vEl15StripRectOutline(psSt, x, y, 96, 36, bSel ? COL_TEXT : COL_BORDER);
        vEl15StripText(psSt, (int16_t)(x + 12), (int16_t)(y + 14), apcTiles[i], COL_TEXT, 1U);
    }

    // Persisted NVS profile banner at bottom of MODE screen
    vEl15StripRect(psSt, 8, 122, 304, 40, COL_CARD);
    vEl15StripRectOutline(psSt, 8, 122, 304, 40, COL_CURR);
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "%s P%u: %s",
                 psProf->u8HasLastUsed ? "LAST" : "DEF", (unsigned)u8Idx, psP->acName);
        vEl15StripText(psSt, 14, 129, acBuf, COL_TEXT, 1U);
        snprintf(acBuf, sizeof(acBuf), "%s  %.2fA  OVP %.1fV  OCP %.1fA",
                 pcFuncTag(psP->eFunc),
                 (double)psP->u32Set_mA / 1000.0,
                 (double)psP->u32Ovp_mV / 1000.0,
                 (double)psP->u32Ocp_mA / 1000.0);
        vEl15StripText(psSt, 14, 145, acBuf, COL_CURR, 1U);
    }
}

static void vRenderLoad(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[40];
    // Left primary voltage + current cards
    vEl15StripRect(psSt, 6, 28, 198, 56, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 28, 198, 56, COL_BORDER);
    vEl15StripText(psSt, 12, 33, "VOLTAGE", COL_MUTED, 1U);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripText(psSt, 12, 48, acBuf, COL_VOLT, 3U);

    vEl15StripRect(psSt, 6, 90, 198, 56, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 90, 198, 56, COL_BORDER);
    vEl15StripText(psSt, 12, 95, "CURRENT", COL_MUTED, 1U);
    snprintf(acBuf, sizeof(acBuf), "%.3fA", psCtrl->meas.meas_i);
    vEl15StripText(psSt, 12, 110, acBuf, COL_CURR, 3U);

    // Right cards: Power + Setpoint
    vEl15StripRect(psSt, 210, 28, 104, 56, COL_CARD);
    vEl15StripRectOutline(psSt, 210, 28, 104, 56, COL_BORDER);
    vEl15StripText(psSt, 216, 33, "POWER", COL_MUTED, 1U);
    snprintf(acBuf, sizeof(acBuf), "%.2fW", psCtrl->meas.meas_p);
    vEl15StripText(psSt, 216, 52, acBuf, COL_POW, 2U);

    vEl15StripRect(psSt, 210, 90, 104, 56, COL_CARD);
    vEl15StripRectOutline(psSt, 210, 90, 104, 56, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "SET %s", pcFuncTag(psCtrl->func));
    vEl15StripText(psSt, 216, 95, acBuf, COL_MUTED, 1U);
    double dSet = (psCtrl->func == EL15_FUNC_CURR) ? psCtrl->curr_a :
                  (psCtrl->func == EL15_FUNC_VOLT) ? psCtrl->volt_v :
                  (psCtrl->func == EL15_FUNC_RES)  ? psCtrl->res_ohm : psCtrl->pow_w;
    snprintf(acBuf, sizeof(acBuf), "%.2f", dSet);
    vEl15StripText(psSt, 216, 114, acBuf, COL_TEXT, 2U);

    // Bottom telemetry bar
    snprintf(acBuf, sizeof(acBuf), "AH:%.3f  WH:%.2f  OVP:%.1fV  OCP:%.1fA",
             psCtrl->meas.ah, psCtrl->meas.wh, psCtrl->safety.cfg.ovp_v, psCtrl->safety.cfg.ocp_a);
    vEl15StripText(psSt, 8, 154, acBuf, COL_MUTED, 1U);
}

static void vRenderPlot(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_hist_t *psHist)
{
    char acBuf[56];
    const int16_t x0 = 10, y0 = 30, w = 300, h = 112;
    vEl15StripRect(psSt, x0, y0, w, h, COL_CARD);
    vEl15StripRectOutline(psSt, x0, y0, w, h, COL_BORDER);

    // Horizontal grid lines
    for (int16_t g = 1; g < 4; g++) {
        vEl15StripRect(psSt, x0 + 1, (int16_t)(y0 + (h * g) / 4), w - 2, 1, 0x18E5U);
    }

    const el15_plot_ctrl_t *psPlot = psUi ? psUi->psPlot : NULL;
    const el15_hist_t *psSrc = psPlot ? psEl15PlotSource(psPlot, psHist) : psHist;
    if (!psSrc) return;

    uint32_t u32Right_ms = (psPlot && psPlot->bPaused) ? psPlot->u32ViewRightAge_ms : 0U;
    uint32_t u32Win_ms   = (psPlot && psPlot->bPaused) ? psPlot->u32Win_ms : ((uint32_t)eEl15HistGetWindow(psSrc) * 1000U);

    // Auto-scale max over visible columns (floor: 5 V, 1 A)
    int32_t i32VTop = 50000;
    int32_t i32ITop = 10000;
    el15_hist_col_t sCol;
    bool bAnyT2 = false;
    for (uint16_t c = 0U; c < (uint16_t)w; c += 4U) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)w, &sCol);
        if (!sCol.bValid) continue;
        if (sCol.bIsTier2) bAnyT2 = true;
        if (sCol.i32VMax_100uV > i32VTop) i32VTop = sCol.i32VMax_100uV;
        if (sCol.i32IMax_100uA > i32ITop) i32ITop = sCol.i32IMax_100uA;
    }

    // Render spike-preserving min/max vertical envelopes for V (cyan) and I (amber)
    for (uint16_t c = 0U; c < (uint16_t)w; c++) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)w, &sCol);
        if (!sCol.bValid) continue;
        int16_t vy0 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32VMax_100uV * (h - 4)) / i32VTop));
        int16_t vy1 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32VMin_100uV * (h - 4)) / i32VTop));
        int16_t iy0 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32IMax_100uA * (h - 4)) / i32ITop));
        int16_t iy1 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32IMin_100uA * (h - 4)) / i32ITop));
        vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), vy0, vy1, COL_VOLT);
        vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), iy0, iy1, COL_CURR);
    }

    // Paused crosshair + auto-flipping exact value popup
    if (psPlot && psPlot->bPaused) {
        int16_t cx = (int16_t)(x0 + (int16_t)psPlot->u16CursorCol);
        vEl15StripRect(psSt, cx, y0 + 1, 1, h - 2, COL_TEXT);

        el15_hist_col_t sCur;
        vEl15PlotQueryCursor(psPlot, psHist, &sCur);

        // Place popup on opposite side of cursor so it never covers the crosshair
        int16_t pw = 132, ph = 52;
        int16_t px = (psPlot->u16CursorCol > 150U) ? (int16_t)(x0 + 6) : (int16_t)(x0 + w - pw - 6);
        int16_t py = (int16_t)(y0 + 6);
        vEl15StripRect(psSt, px, py, pw, ph, COL_HDR);
        vEl15StripRectOutline(psSt, px, py, pw, ph, COL_SEL);

        const char *pcLim = psPlot->bAtStartLimit ? " START" : (psPlot->bAtEndLimit ? " END" : "");
        snprintf(acBuf, sizeof(acBuf), "T:-%.2fS%s", (double)psPlot->u32CursorAge_ms / 1000.0, pcLim);
        vEl15StripText(psSt, (int16_t)(px + 5), (int16_t)(py + 5), acBuf, COL_TEXT, 1U);
        if (sCur.bValid) {
            double dV = (double)sCur.i32VAvg_100uV / 10000.0;
            double dI = (double)sCur.i32IAvg_100uA / 10000.0;
            if (sCur.bIsTier2 && sCur.i32VMax_100uV != sCur.i32VMin_100uV) {
                snprintf(acBuf, sizeof(acBuf), "V:%.2f (%.1f-%.1f)",
                         dV, (double)sCur.i32VMin_100uV / 10000.0, (double)sCur.i32VMax_100uV / 10000.0);
            } else {
                snprintf(acBuf, sizeof(acBuf), "V: %.4f V", dV);
            }
            vEl15StripText(psSt, (int16_t)(px + 5), (int16_t)(py + 17), acBuf, COL_VOLT, 1U);
            snprintf(acBuf, sizeof(acBuf), "I: %.4f A", dI);
            vEl15StripText(psSt, (int16_t)(px + 5), (int16_t)(py + 29), acBuf, COL_CURR, 1U);
            snprintf(acBuf, sizeof(acBuf), "P: %.2f W", dV * dI);
            vEl15StripText(psSt, (int16_t)(px + 5), (int16_t)(py + 41), acBuf, COL_POW, 1U);
        } else {
            vEl15StripText(psSt, (int16_t)(px + 5), (int16_t)(py + 24), "NO SAMPLE", COL_MUTED, 1U);
        }

        snprintf(acBuf, sizeof(acBuf), "HOLD %us %s [<-/->:CUR BACK:LIVE]",
                 (unsigned)(u32Win_ms / 1000U), bAnyT2 ? "T2" : "T1");
        vEl15StripText(psSt, 10, 152, acBuf, COL_CURR, 1U);
    } else {
        snprintf(acBuf, sizeof(acBuf), "LIVE %us V:%.2fV I:%.2fA [OK:HOLD]",
                 (unsigned)(u32Win_ms / 1000U), psCtrl->meas.meas_v, psCtrl->meas.meas_i);
        vEl15StripText(psSt, 10, 152, acBuf, COL_TEXT, 1U);
    }
}

static void vRenderBatt(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[44];
    vEl15StripRect(psSt, 8, 30, 304, 112, COL_CARD);
    vEl15StripRectOutline(psSt, 8, 30, 304, 112, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "V: %.3f V   CUT: %.2f V", psCtrl->meas.meas_v, psCtrl->batt_cutoff_v);
    vEl15StripText(psSt, 16, 40, acBuf, COL_VOLT, 2U);
    snprintf(acBuf, sizeof(acBuf), "I: %.3f A   SET: %.2f A", psCtrl->meas.meas_i, psCtrl->batt_a);
    vEl15StripText(psSt, 16, 68, acBuf, COL_CURR, 2U);
    snprintf(acBuf, sizeof(acBuf), "CAP: %.4f AH   %.3f WH", psCtrl->meas.ah, psCtrl->meas.wh);
    vEl15StripText(psSt, 16, 100, acBuf, COL_POW, 1U);
    snprintf(acBuf, sizeof(acBuf), "TIME: %.0f S", psCtrl->meas.elapsed_s);
    vEl15StripText(psSt, 16, 120, acBuf, COL_MUTED, 1U);
}

static void vRenderFault(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[44];
    vEl15StripRect(psSt, 8, 32, 304, 126, COL_FAULT);
    vEl15StripRectOutline(psSt, 8, 32, 304, 126, COL_TEXT);
    vEl15StripText(psSt, 24, 46, "PROTECTION TRIPPED", COL_TEXT, 2U);
    snprintf(acBuf, sizeof(acBuf), "MASK: 0x%02X   GATE FORCED OFF", (unsigned)psCtrl->safety.latched_faults);
    vEl15StripText(psSt, 24, 82, acBuf, COL_TEXT, 1U);
    vEl15StripText(psSt, 24, 106, "CHECK DUT & CLEAR FAULT TO RESUME", COL_TEXT, 1U);
    vEl15StripText(psSt, 24, 126, "SCPI: INP:PROT:CLE  OR PRESS [OK]", COL_TEXT, 1U);
}

void vEl15UiRenderFrame(const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl,
                        const el15_prof_store_t *psProf,
                        const el15_hist_t *psHist,
                        const el15_disp_pwr_t *psDisp,
                        uint16_t *pu16StripBuf,
                        el15_strip_flush_fn pfFlush,
                        void *pvUd)
{
    if (!psUi || !psCtrl || !pu16StripBuf || !pfFlush) {
        return;
    }
    el15_screen_e eScr = el15_safety_is_tripped(&psCtrl->safety) ? el15SCR_FAULT : psUi->eScreen;
    const char *pcTitle = "EL15-OPEN";
    if (eScr == el15SCR_MAIN)  pcTitle = "EL15 STANDBY";
    else if (eScr == el15SCR_MODE)  pcTitle = "SELECT MODE";
    else if (eScr == el15SCR_LOAD)  pcTitle = pcFuncTag(psCtrl->func);
    else if (eScr == el15SCR_PLOT)  pcTitle = "WAVEFORM PLOT";
    else if (eScr == el15SCR_BATT)  pcTitle = "BATTERY TEST";
    else if (eScr == el15SCR_FAULT) pcTitle = "ALARM / FAULT";

    for (int16_t y = 0; y < (int16_t)el15LCD_H; y = (int16_t)(y + (int16_t)el15STRIP_H)) {
        int16_t sh = (int16_t)el15STRIP_H;
        if (y + sh > (int16_t)el15LCD_H) {
            sh = (int16_t)((int16_t)el15LCD_H - y);
        }
        el15_strip_t sSt = { pu16StripBuf, (int16_t)el15LCD_W, y, sh };
        vEl15StripFill(&sSt, COL_BG);
        vDrawHeader(&sSt, pcTitle, psCtrl, psDisp);

        switch (eScr) {
        case el15SCR_MAIN:  vRenderMain(&sSt, psCtrl, psProf); break;
        case el15SCR_MODE:  vRenderMode(&sSt, psUi, psProf); break;
        case el15SCR_LOAD:  vRenderLoad(&sSt, psCtrl); break;
        case el15SCR_PLOT:  vRenderPlot(&sSt, psUi, psCtrl, psHist); break;
        case el15SCR_BATT:  vRenderBatt(&sSt, psCtrl); break;
        case el15SCR_FAULT: vRenderFault(&sSt, psCtrl); break;
        }
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
}
