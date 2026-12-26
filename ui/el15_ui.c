// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap multi-screen strip UI renderer (320x170 RGB565)
// High-legibility typography: 10x14 (scale 2) body/headers + 22x36 crisp big digits.
#include "el15_ui.h"

#include <stdio.h>

// RGB565 dark-theme palette matching docs/ui/*.svg mockups
#define COL_BG      0x0861U // #0A0E12
#define COL_CARD    0x10A3U // #131B24
#define COL_HDR     0x18E5U // #1A2430
#define COL_BORDER  0x31A9U // #32364A
#define COL_TEXT    0xFFFFU // #FFFFFF
#define COL_MUTED   0x9CD3U // #9CA09C
#define COL_VOLT    0x07DFU // #00F8FF cyan
#define COL_CURR    0xFD20U // #FFA400 amber
#define COL_POW     0x07EAU // #00FC50 green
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

static void vDrawHeader(el15_strip_t *psSt, const char *pcTitle, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_disp_pwr_t *psDisp)
{
    char acTmp[24];
    vEl15StripRect(psSt, 0, 0, 320, 26, COL_HDR);
    vEl15StripRect(psSt, 0, 26, 320, 1, COL_BORDER);
    vEl15StripText(psSt, 6, 6, pcTitle, COL_TEXT, 2U);

    snprintf(acTmp, sizeof(acTmp), "%s %.0f°C", psCtrl->bt_enabled ? "BT" : "USB", psCtrl->meas.temp_c);
    vEl15StripText(psSt, 138, 6, acTmp, psCtrl->bt_enabled ? COL_VOLT : COL_MUTED, 2U);
    (void)psUi;

    bool bFault = el15_safety_is_tripped(&psCtrl->safety);
    uint16_t u16Pill = bFault ? COL_FAULT : (psCtrl->load_on ? COL_ON : COL_OFF);
    const char *pcState = bFault ? "ERR" : (psCtrl->load_on ? "ON" : "OFF");
    vEl15StripRect(psSt, 254, 3, 62, 20, u16Pill);
    vEl15StripText(psSt, 266, 6, pcState, COL_TEXT, 2U);
    (void)psDisp;
}

static void vRenderMain(el15_strip_t *psSt, const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[32];
    // Passive DUT voltmeter card (standby: LOAD OFF, MODE NONE)
    vEl15StripRect(psSt, 6, 32, 308, 70, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 32, 308, 70, COL_BORDER);
    vEl15StripText(psSt, 14, 38, "STANDBY  MODE:NONE", COL_MUTED, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.3f V", psCtrl->meas.meas_v);
    vEl15StripBigNum(psSt, 16, 58, acBuf, COL_VOLT, 38);

    // Persisted NVS profile + color-coded OxP protection limits (P1 safety at-a-glance)
    vEl15StripRect(psSt, 6, 108, 308, 56, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 108, 308, 56, COL_CURR);
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "P%u: %.12s %.1fA", (unsigned)u8Idx, psP->acName,
                 (double)psP->u32Set_mA / 1000.0);
        vEl15StripText(psSt, 14, 115, acBuf, COL_TEXT, 2U);
    }
    vEl15StripText(psSt, 14, 139, "OxP", COL_MUTED, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripText(psSt, 56, 139, acBuf, COL_VOLT, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripText(psSt, 102, 139, acBuf, COL_CURR, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripText(psSt, 172, 139, acBuf, COL_POW, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripText(psSt, 232, 139, acBuf, COL_FAULT, 2U);
}

static void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    static const char *const apcTiles[6] = { "CC", "CV", "CR", "CP", "BATT", "PLOT" };
    char acBuf[32];

    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t x = (int16_t)(6 + (i % 3U) * 104);
        int16_t y = (int16_t)(32 + (i / 3U) * 42);
        bool bSel = (i == psUi->u8ModeCursor);
        vEl15StripRect(psSt, x, y, 98, 36, bSel ? COL_SEL : COL_CARD);
        vEl15StripRectOutline(psSt, x, y, 98, 36, bSel ? COL_TEXT : COL_BORDER);
        vEl15StripText(psSt, (int16_t)(x + 22), (int16_t)(y + 11), apcTiles[i], COL_TEXT, 2U);
    }

    // Persisted NVS profile banner at bottom of MODE screen
    vEl15StripRect(psSt, 6, 120, 308, 44, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 120, 308, 44, COL_CURR);
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "P%u: %.16s", (unsigned)u8Idx, psP->acName);
        vEl15StripText(psSt, 14, 125, acBuf, COL_TEXT, 2U);
        snprintf(acBuf, sizeof(acBuf), "%s %.2fA OVP %.0fV",
                 pcFuncTag(psP->eFunc), (double)psP->u32Set_mA / 1000.0, (double)psP->u32Ovp_mV / 1000.0);
        vEl15StripText(psSt, 14, 144, acBuf, COL_CURR, 2U);
    }
}

static void vRenderLoad(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    // Left primary voltage + current cards with big smooth digits
    vEl15StripRect(psSt, 6, 32, 200, 62, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 32, 200, 62, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripBigNum(psSt, 14, 44, acBuf, COL_VOLT, 38);

    vEl15StripRect(psSt, 6, 100, 200, 62, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 100, 200, 62, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "%.3fA", psCtrl->meas.meas_i);
    vEl15StripBigNum(psSt, 14, 112, acBuf, COL_CURR, 38);

    // Right cards: Power + Setpoint (scale 2 = 10x14 px)
    vEl15StripRect(psSt, 212, 32, 102, 62, COL_CARD);
    vEl15StripRectOutline(psSt, 212, 32, 102, 62, COL_BORDER);
    vEl15StripText(psSt, 220, 38, "POWER", COL_MUTED, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.1fW", psCtrl->meas.meas_p);
    vEl15StripText(psSt, 220, 62, acBuf, COL_POW, 2U);

    vEl15StripRect(psSt, 212, 100, 102, 62, COL_CARD);
    vEl15StripRectOutline(psSt, 212, 100, 102, 62, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "SET %s", pcFuncTag(psCtrl->func));
    vEl15StripText(psSt, 220, 106, acBuf, COL_MUTED, 2U);
    double dSet = (psCtrl->func == EL15_FUNC_CURR) ? psCtrl->curr_a :
                  (psCtrl->func == EL15_FUNC_VOLT) ? psCtrl->volt_v :
                  (psCtrl->func == EL15_FUNC_RES)  ? psCtrl->res_ohm : psCtrl->pow_w;
    const char *pcUnit = (psCtrl->func == EL15_FUNC_CURR) ? "A" :
                         (psCtrl->func == EL15_FUNC_VOLT) ? "V" :
                         (psCtrl->func == EL15_FUNC_RES)  ? "Ω" : "W";
    snprintf(acBuf, sizeof(acBuf), "%.1f%s", dSet, pcUnit);
    vEl15StripText(psSt, 220, 130, acBuf, COL_TEXT, 2U);
}

static void vRenderPlot(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_hist_t *psHist)
{
    char acBuf[40];
    const int16_t x0 = 10, y0 = 32, w = 300, h = 110;
    vEl15StripRect(psSt, x0, y0, w, h, COL_CARD);
    vEl15StripRectOutline(psSt, x0, y0, w, h, COL_BORDER);

    for (int16_t g = 1; g < 4; g++) {
        vEl15StripRect(psSt, x0 + 1, (int16_t)(y0 + (h * g) / 4), w - 2, 1, 0x18E5U);
    }

    const el15_plot_ctrl_t *psPlot = psUi ? psUi->psPlot : NULL;
    const el15_hist_t *psSrc = psPlot ? psEl15PlotSource(psPlot, psHist) : psHist;
    if (!psSrc) return;

    uint32_t u32Right_ms = (psPlot && psPlot->bPaused) ? psPlot->u32ViewRightAge_ms : 0U;
    uint32_t u32Win_ms   = (psPlot && psPlot->bPaused) ? psPlot->u32Win_ms : ((uint32_t)eEl15HistGetWindow(psSrc) * 1000U);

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

    if (psPlot && psPlot->bPaused) {
        int16_t cx = (int16_t)(x0 + (int16_t)psPlot->u16CursorCol);
        vEl15StripRect(psSt, cx, y0 + 1, 2, h - 2, COL_TEXT);

        el15_hist_col_t sCur;
        vEl15PlotQueryCursor(psPlot, psHist, &sCur);

        int16_t pw = 166, ph = 72;
        int16_t px = (psPlot->u16CursorCol > 150U) ? (int16_t)(x0 + 6) : (int16_t)(x0 + w - pw - 6);
        int16_t py = (int16_t)(y0 + 6);
        vEl15StripRect(psSt, px, py, pw, ph, COL_HDR);
        vEl15StripRectOutline(psSt, px, py, pw, ph, COL_SEL);

        const char *pcLim = psPlot->bAtStartLimit ? " ST" : (psPlot->bAtEndLimit ? " EN" : "");
        snprintf(acBuf, sizeof(acBuf), "-%.1fS%s", (double)psPlot->u32CursorAge_ms / 1000.0, pcLim);
        vEl15StripText(psSt, (int16_t)(px + 6), (int16_t)(py + 4), acBuf, COL_TEXT, 2U);
        if (sCur.bValid) {
            double dV = (double)sCur.i32VAvg_100uV / 10000.0;
            double dI = (double)sCur.i32IAvg_100uA / 10000.0;
            snprintf(acBuf, sizeof(acBuf), "V:%.3fV", dV);
            vEl15StripText(psSt, (int16_t)(px + 6), (int16_t)(py + 21), acBuf, COL_VOLT, 2U);
            snprintf(acBuf, sizeof(acBuf), "I:%.3fA", dI);
            vEl15StripText(psSt, (int16_t)(px + 6), (int16_t)(py + 38), acBuf, COL_CURR, 2U);
            snprintf(acBuf, sizeof(acBuf), "P:%.1fW", dV * dI);
            vEl15StripText(psSt, (int16_t)(px + 6), (int16_t)(py + 55), acBuf, COL_POW, 2U);
        }
        snprintf(acBuf, sizeof(acBuf), "HOLD %us %s", (unsigned)(u32Win_ms / 1000U), bAnyT2 ? "T2" : "T1");
        vEl15StripText(psSt, 10, 148, acBuf, COL_CURR, 2U);
    } else {
        snprintf(acBuf, sizeof(acBuf), "%us %.2fV %.2fA",
                 (unsigned)(u32Win_ms / 1000U), psCtrl->meas.meas_v, psCtrl->meas.meas_i);
        vEl15StripText(psSt, 10, 148, acBuf, COL_TEXT, 2U);
    }
}

static void vRenderBatt(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    vEl15StripRect(psSt, 6, 32, 308, 132, COL_CARD);
    vEl15StripRectOutline(psSt, 6, 32, 308, 132, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "V:%.3fV CUT:%.1fV", psCtrl->meas.meas_v, psCtrl->batt_cutoff_v);
    vEl15StripText(psSt, 14, 42, acBuf, COL_VOLT, 2U);
    snprintf(acBuf, sizeof(acBuf), "I:%.3fA SET:%.1fA", psCtrl->meas.meas_i, psCtrl->batt_a);
    vEl15StripText(psSt, 14, 68, acBuf, COL_CURR, 2U);
    snprintf(acBuf, sizeof(acBuf), "%.3fAH  %.2fWH", psCtrl->meas.ah, psCtrl->meas.wh);
    vEl15StripText(psSt, 14, 98, acBuf, COL_POW, 2U);
    snprintf(acBuf, sizeof(acBuf), "TIME: %.0f S", psCtrl->meas.elapsed_s);
    vEl15StripText(psSt, 14, 128, acBuf, COL_MUTED, 2U);
}

static void vRenderFault(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    vEl15StripRect(psSt, 6, 32, 308, 132, COL_FAULT);
    vEl15StripRectOutline(psSt, 6, 32, 308, 132, COL_TEXT);
    vEl15StripText(psSt, 24, 46, "FAULT TRIPPED", COL_TEXT, 2U);
    snprintf(acBuf, sizeof(acBuf), "MASK: 0x%02X OFF", (unsigned)psCtrl->safety.latched_faults);
    vEl15StripText(psSt, 24, 82, acBuf, COL_TEXT, 2U);
    vEl15StripText(psSt, 24, 118, "PRESS OK / CLEAR", COL_TEXT, 2U);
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
    const char *pcTitle = "EL15";
    if (eScr == el15SCR_MAIN)  pcTitle = "STANDBY";
    else if (eScr == el15SCR_MODE)  pcTitle = "MODE";
    else if (eScr == el15SCR_LOAD)  pcTitle = pcFuncTag(psCtrl->func);
    else if (eScr == el15SCR_PLOT)  pcTitle = "GRAPHS";
    else if (eScr == el15SCR_BATT)  pcTitle = "BATTERY";
    else if (eScr == el15SCR_FAULT) pcTitle = "FAULT";

    for (int16_t y = 0; y < (int16_t)el15LCD_H; y = (int16_t)(y + (int16_t)el15STRIP_H)) {
        int16_t sh = (int16_t)el15STRIP_H;
        if (y + sh > (int16_t)el15LCD_H) {
            sh = (int16_t)((int16_t)el15LCD_H - y);
        }
        el15_strip_t sSt = { pu16StripBuf, (int16_t)el15LCD_W, y, sh };
        vEl15StripFill(&sSt, COL_BG);
        vDrawHeader(&sSt, pcTitle, psUi, psCtrl, psDisp);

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
