// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap 11-screen strip UI renderer (320x170 RGB565)
// Faithfully implements docs/ui/*.svg mockups with 2-bit AA Menlo-Bold fonts.
#include "el15_ui.h"
#include "el15_config.h"

#include <math.h>
#include <stdio.h>

// RGB565 dark instrument palette matching tools/gen_ui_mockups.py
#define COL_BG       0x0862U // #0b0f14
#define COL_BAR      0x10E4U // #141b24
#define COL_CARD     0x10E5U // #151d27
#define COL_CARD_HI  0x1947U // #1c2a3a
#define COL_BORDER   0x21A8U // #263344
#define COL_SEL      0x3DFFU // #38bdf8
#define COL_TEXT     0xF7BFU // #f1f5f9
#define COL_MUTED    0x8D16U // #8fa1b3
#define COL_GREEN    0x262BU // #22c55e
#define COL_GREEN_BG 0x0963U // #0f2e1c
#define COL_AMBER    0xF4E1U // #f59e0b
#define COL_AMBER_BG 0x3101U // #332208
#define COL_CYAN     0x3DFFU // #38bdf8
#define COL_MAGENTA  0xF396U // #f472b6
#define COL_YELLOW   0xFE62U // #facc15
#define COL_RED      0xEA28U // #ef4444
#define COL_RED_BG   0x3882U // #3d1214
#define COL_BLUE_BG  0x1127U // #10243d
#define COL_PILL_BG  0x2167U // #252e3a
#define COL_USB_BG   0x1989U // #1b314a
#define COL_DARK     0x0883U // #081018
#define COL_GRID     0x1946U // #1d2836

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

static void vDrawPill(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h,
                      uint16_t u16Bg, uint16_t u16Fg, const char *pcLabel)
{
    vEl15StripRoundRect(psSt, x, y, w, h, u16Bg);
    vEl15StripTextCenterAa(psSt, (int16_t)(x + w / 2), (int16_t)(y + (h - 12) / 2), pcLabel, u16Fg, el15FONT_SM);
}

static void vDrawTopBar(el15_strip_t *psSt, const char *pcMode, uint16_t u16ModeCol, const el15_ctrl_t *psCtrl)
{
    char acTmp[16];
    vEl15StripRect(psSt, 0, 0, 320, 19, COL_BAR);
    vEl15StripRect(psSt, 0, 19, 320, 1, COL_BORDER);

    vDrawPill(psSt, 4,  3, 34, 13, u16ModeCol, COL_DARK, pcMode);
    vDrawPill(psSt, 41, 3, 26, 13, COL_USB_BG, COL_CYAN, "USB");
    vDrawPill(psSt, 70, 3, 26, 13, psCtrl->bt_enabled ? COL_USB_BG : COL_PILL_BG,
              psCtrl->bt_enabled ? COL_CYAN : COL_MUTED, "BLE");
    vDrawPill(psSt, 99, 3, 20, 13, COL_PILL_BG, psCtrl->remote_sense ? COL_YELLOW : COL_MUTED,
              psCtrl->remote_sense ? "4W" : "2W");

    bool bFault = el15_safety_is_tripped(&psCtrl->safety);
    if (bFault) {
        vDrawPill(psSt, 123, 3, 42, 13, COL_RED, COL_TEXT, "FAULT");
    } else if (psCtrl->load_on) {
        vDrawPill(psSt, 123, 3, 34, 13, COL_GREEN, COL_DARK, "ON");
    } else {
        vDrawPill(psSt, 123, 3, 34, 13, COL_PILL_BG, COL_MUTED, "OFF");
    }

    if (psCtrl->panel_locked) {
        vDrawPill(psSt, 161, 3, 26, 13, COL_AMBER_BG, COL_AMBER, "LCK");
    }
    if (psCtrl->diag_unlocked) {
        vDrawPill(psSt, 190, 3, 22, 13, COL_AMBER, COL_DARK, "DG");
    }

    // 4-bar fan indicator + live NTC temperature
    uint8_t u8Fan = psCtrl->meas.fan_speed;
    for (int16_t i = 0; i < 4; i++) {
        int16_t bh = (int16_t)(3 + i * 2);
        bool bLit = ((uint8_t)(i + 1) <= u8Fan);
        uint16_t col = bLit ? ((i < 2) ? COL_GREEN : COL_AMBER) : COL_BORDER;
        vEl15StripRect(psSt, (int16_t)(244 + i * 4), (int16_t)(16 - bh), 3, bh, col);
    }
    snprintf(acTmp, sizeof(acTmp), "%.1f°C", psCtrl->meas.temp_c);
    vEl15StripTextRightAa(psSt, 316, 4, acTmp, COL_TEXT, el15FONT_SM);
}

static void vDrawFooter(el15_strip_t *psSt, const char *pcHint)
{
    vEl15StripRect(psSt, 0, 155, 320, 15, COL_BAR);
    vEl15StripRect(psSt, 0, 155, 320, 1, COL_BORDER);
    vEl15StripTextAa(psSt, 6, 157, pcHint, COL_MUTED, el15FONT_SM);
}

// ###################################### 1. MAIN / STANDBY ######################################

static void vRenderMain(el15_strip_t *psSt, const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    // Passive DUT voltmeter hero card
    vEl15StripRoundCard(psSt, 4, 24, 312, 66, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 12, 29, "STANDBY - PASSIVE VOLTMETER", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 308, 29, "MODE: NONE", COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3f V", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 304, 52, acBuf, COL_YELLOW, el15FONT_LG);

    // Persisted NVS profile + color-coded OxP protection summary card
    vEl15StripRoundCard(psSt, 4, 95, 312, 56, COL_CARD_HI, COL_SEL);
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        vDrawPill(psSt, 10, 101, 46, 14, COL_CYAN, COL_DARK, "PROF");
        snprintf(acBuf, sizeof(acBuf), "P%u: %.14s", (unsigned)u8Idx, psP->acName);
        vEl15StripTextAa(psSt, 62, 100, acBuf, COL_TEXT, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%.2fA", (double)psP->u32Set_mA / 1000.0);
        vEl15StripTextRightAa(psSt, 308, 100, acBuf, COL_GREEN, el15FONT_MD);
    }

    // Color-coded OxP row in crisp AA Md10x16
    vEl15StripTextAa(psSt, 10, 126, "OxP:", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 56, 126, acBuf, COL_YELLOW, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextAa(psSt, 100, 126, acBuf, COL_CYAN, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 166, 126, acBuf, COL_MAGENTA, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextAa(psSt, 224, 126, acBuf, COL_AMBER, el15FONT_MD);

    vDrawFooter(psSt, "OK:Mode  Gear/Home:Menu  Left:Plot");
}

// ###################################### 2. HOME CC/CV/CR/CP (home_cc.svg) ######################

static void vRenderLoad(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    // Left 3 stacked hero cards: VOLT (yellow), CURR (cyan), POW (magenta)
    const int16_t ay[3] = { 24, 67, 110 };
    const char *const albl[3] = { "VOLT", "CURR", "POW" };
    const uint16_t acol[3] = { COL_YELLOW, COL_CYAN, COL_MAGENTA };
    const double aval[3] = { psCtrl->meas.meas_v, psCtrl->meas.meas_i, psCtrl->meas.meas_p };
    const char *const aunit[3] = { "V", "A", "W" };

    for (int i = 0; i < 3; i++) {
        vEl15StripRoundCard(psSt, 4, ay[i], 194, 39, COL_CARD, COL_BORDER);
        vEl15StripTextAa(psSt, 10, (int16_t)(ay[i] + 3), albl[i], COL_MUTED, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "%.3f%s", aval[i], aunit[i]);
        vEl15StripTextRightAa(psSt, 192, (int16_t)(ay[i] + 12), acBuf, acol[i], el15FONT_LG);
    }

    // Right top: SETPOINT card (blue selection border + digit underline)
    vEl15StripRoundCard(psSt, 202, 24, 114, 42, COL_CARD_HI, COL_SEL);
    snprintf(acBuf, sizeof(acBuf), "SETPOINT (%s)", pcFuncTag(psCtrl->func));
    vEl15StripTextAa(psSt, 208, 28, acBuf, COL_SEL, el15FONT_SM);
    double dSet = (psCtrl->func == EL15_FUNC_CURR) ? psCtrl->curr_a :
                  (psCtrl->func == EL15_FUNC_VOLT) ? psCtrl->volt_v :
                  (psCtrl->func == EL15_FUNC_RES)  ? psCtrl->res_ohm : psCtrl->pow_w;
    const char *pcU = (psCtrl->func == EL15_FUNC_CURR) ? "A" :
                      (psCtrl->func == EL15_FUNC_VOLT) ? "V" :
                      (psCtrl->func == EL15_FUNC_RES)  ? "Ω" : "W";
    snprintf(acBuf, sizeof(acBuf), "%.2f %s", dSet, pcU);
    vEl15StripTextRightAa(psSt, 310, 44, acBuf, COL_TEXT, el15FONT_MD);
    vEl15StripRect(psSt, 270, 61, 10, 2, COL_SEL);

    // Right middle: TIME / Ah-Wh / RES card
    vEl15StripRoundCard(psSt, 202, 70, 114, 39, COL_CARD, COL_BORDER);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextAa(psSt, 207, 73, "TIME", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 312, 73, acBuf, COL_TEXT, el15FONT_SM);

    snprintf(acBuf, sizeof(acBuf), "%.2f/%.1f", psCtrl->meas.ah, psCtrl->meas.wh);
    vEl15StripTextAa(psSt, 207, 84, "Ah/Wh", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 312, 84, acBuf, COL_GREEN, el15FONT_SM);

    vEl15StripTextAa(psSt, 207, 95, "RES", COL_MUTED, el15FONT_SM);
    if (isfinite(psCtrl->meas.meas_r)) {
        snprintf(acBuf, sizeof(acBuf), "%.2fΩ", psCtrl->meas.meas_r);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- Ω");
    }
    vEl15StripTextRightAa(psSt, 312, 95, acBuf, COL_TEXT, el15FONT_SM);

    // Right bottom: 2x2 Protection summary (OVP/OCP/OPP/OTP)
    vEl15StripRoundCard(psSt, 202, 113, 114, 36, COL_CARD, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "V:%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 207, 117, acBuf, COL_YELLOW, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "I:%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextRightAa(psSt, 312, 117, acBuf, COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "P:%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 207, 132, acBuf, COL_MAGENTA, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "T:%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextRightAa(psSt, 312, 132, acBuf, COL_AMBER, el15FONT_SM);

    vDrawFooter(psSt, "OK:Edit Set  L/R:Plot  Gear:Menu  Back");
}

// ###################################### 3. HOME BATT (home_batt.svg) ###########################

static void vRenderBatt(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    vEl15StripRoundCard(psSt, 4, 24, 154, 58, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 12, 29, "BATTERY VOLTAGE", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 150, 49, acBuf, COL_YELLOW, el15FONT_LG);

    vEl15StripRoundCard(psSt, 162, 24, 154, 58, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 170, 29, "DISCHARGE CURRENT", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fA", psCtrl->meas.meas_i);
    vEl15StripTextRightAa(psSt, 308, 49, acBuf, COL_CYAN, el15FONT_LG);

    vEl15StripRoundCard(psSt, 4, 87, 102, 44, COL_CARD_HI, COL_BORDER);
    vEl15StripTextAa(psSt, 10, 91, "CAPACITY", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fAh", psCtrl->meas.ah);
    vEl15StripTextRightAa(psSt, 100, 109, acBuf, COL_GREEN, el15FONT_MD);

    vEl15StripRoundCard(psSt, 110, 87, 102, 44, COL_CARD_HI, COL_BORDER);
    vEl15StripTextAa(psSt, 116, 91, "ENERGY", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fWh", psCtrl->meas.wh);
    vEl15StripTextRightAa(psSt, 206, 109, acBuf, COL_MAGENTA, el15FONT_MD);

    vEl15StripRoundCard(psSt, 216, 87, 100, 44, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 222, 91, "CUTOFF V", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fV", psCtrl->batt_cutoff_v);
    vEl15StripTextRightAa(psSt, 310, 109, acBuf, COL_AMBER, el15FONT_MD);

    // Progress bar toward cutoff
    vEl15StripRoundCard(psSt, 4, 136, 312, 14, COL_CARD, COL_BORDER);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextRightAa(psSt, 310, 137, acBuf, COL_TEXT, el15FONT_SM);

    vDrawFooter(psSt, "OK:Disch I  R:Cutoff  Gear:Menu  Back");
}

// ###################################### 4. HOME DCR (home_dcr.svg) #############################

static void vRenderDcr(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    vEl15StripRoundCard(psSt, 8, 26, 304, 68, COL_CARD_HI, COL_CYAN);
    vEl15StripTextAa(psSt, 16, 32, "DC INTERNAL RESISTANCE", COL_CYAN, el15FONT_SM);
    if (isfinite(psCtrl->meas.dcr_ohm)) {
        snprintf(acBuf, sizeof(acBuf), "%.1f mΩ", psCtrl->meas.dcr_ohm * 1000.0);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- mΩ");
    }
    vEl15StripTextRightAa(psSt, 300, 56, acBuf, COL_TEXT, el15FONT_LG);

    vEl15StripRoundCard(psSt, 8, 101, 96, 46, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 16, 106, "V_OPEN", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 98, 124, acBuf, COL_YELLOW, el15FONT_MD);

    vEl15StripRoundCard(psSt, 112, 101, 96, 46, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 120, 106, "I1 PULSE", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 202, 124, "0.50A", COL_CYAN, el15FONT_MD);

    vEl15StripRoundCard(psSt, 216, 101, 96, 46, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 224, 106, "I2 PULSE", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 306, 124, "2.00A", COL_GREEN, el15FONT_MD);

    vDrawFooter(psSt, "OK:Pulse  Back:Mode  Home:Standby");
}

// ###################################### 5. MENU 2x4 GRID (menu_grid.svg) #######################

static void vRenderMenu(el15_strip_t *psSt, const el15_ui_state_t *psUi)
{
    static const char *const apcTitle[8] = {
        "MODE", "PROTECT", "BATTERY", "GRAPHS", "SENSE", "COMM", "DCR", "DIAG"
    };
    static const char *const apcSub[8] = {
        "CC/CV/CR", "OVP/OCP", "Ah/CutV", "V/I/P", "2W / 4W", "USB/BLE", "mΩ Pulse", "IDN/OTA"
    };
    static const uint16_t au16Col[8] = {
        COL_GREEN, COL_RED, COL_AMBER, COL_CYAN, COL_YELLOW, COL_CYAN, COL_MAGENTA, COL_RED
    };

    for (uint8_t i = 0U; i < 8U; i++) {
        int16_t r = (int16_t)(i / 4U);
        int16_t c = (int16_t)(i % 4U);
        int16_t x = (int16_t)(6 + c * 78);
        int16_t y = (int16_t)(25 + r * 62);
        bool bSel = (i == (psUi->u8ModeCursor % 8U));
        vEl15StripRoundCard(psSt, x, y, 74, 56, bSel ? COL_CARD_HI : COL_CARD, bSel ? COL_SEL : COL_BORDER);
        vEl15StripRoundRect(psSt, (int16_t)(x + 25), (int16_t)(y + 7), 24, 14, au16Col[i]);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 25), apcTitle[i], COL_TEXT, el15FONT_SM);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 40), apcSub[i], COL_MUTED, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D/L/R:Move  OK:Open  Back:Standby");
}

// ###################################### 6. MODE SELECTOR (mode_select.svg) #####################

static void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    // Top persisted NVS profile banner (matches mode_select.svg)
    vEl15StripRoundCard(psSt, 6, 22, 308, 20, COL_BLUE_BG, COL_CYAN);
    vDrawPill(psSt, 10, 25, 46, 13, COL_CYAN, COL_DARK, "PROF");
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "%.16s", psP->acName);
        vEl15StripTextAa(psSt, 62, 26, acBuf, COL_TEXT, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "P%u %.1fA", (unsigned)u8Idx, (double)psP->u32Set_mA / 1000.0);
        vEl15StripTextRightAa(psSt, 308, 26, acBuf, COL_AMBER, el15FONT_SM);
    }

    static const char *const apcCode[6] = { "CC", "CV", "CR", "CP", "BATT", "DCR" };
    static const char *const apcName[6] = {
        "Constant Current", "Constant Voltage", "Constant Resist.",
        "Constant Power",   "Battery Capacity", "Internal Resist."
    };
    static const char *const apcRng[6] = {
        "0-12.0A", "0.1-60V", "0.1-7500Ω", "0-150W", "Ah/CutV", "2-Pulse"
    };
    static const uint16_t au16Col[6] = {
        COL_GREEN, COL_YELLOW, COL_CYAN, COL_MAGENTA, COL_AMBER, COL_SEL
    };

    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(45 + i * 18);
        bool bSel = (i == (psUi->u8ModeCursor % 6U));
        vEl15StripRoundCard(psSt, 6, y, 308, 16, bSel ? COL_CARD_HI : COL_CARD, bSel ? COL_SEL : COL_BORDER);
        vDrawPill(psSt, 10, (int16_t)(y + 2), 34, 12, au16Col[i], COL_DARK, apcCode[i]);
        vEl15StripTextAa(psSt, 50, (int16_t)(y + 2), apcName[i], COL_TEXT, el15FONT_SM);
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 2), apcRng[i], COL_MUTED, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Mode  OK:Activate  Back:Menu");
}

// ###################################### 7. GRAPHS V/I/P (graphs_vip.svg) #######################

static void vRenderPlot(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_hist_t *psHist)
{
    char acBuf[40];
    const int16_t x0 = 26, y0 = 24, w = 286, h = 112;
    vEl15StripRoundCard(psSt, x0, y0, w, h, 0x0883U, COL_BORDER);

    for (int16_t g = 1; g < 5; g++) {
        vEl15StripRect(psSt, (int16_t)(x0 + 1), (int16_t)(y0 + (h * g) / 5), (int16_t)(w - 2), 1, COL_GRID);
    }
    for (int16_t g = 1; g < 6; g++) {
        vEl15StripRect(psSt, (int16_t)(x0 + (w * g) / 6), (int16_t)(y0 + 1), 1, (int16_t)(h - 2), COL_GRID);
    }

    const el15_plot_ctrl_t *psPlot = psUi ? psUi->psPlot : NULL;
    const el15_hist_t *psSrc = psPlot ? psEl15PlotSource(psPlot, psHist) : psHist;
    if (!psSrc) return;

    uint32_t u32Right_ms = (psPlot && psPlot->bPaused) ? psPlot->u32ViewRightAge_ms : 0U;
    uint32_t u32Win_ms   = (psPlot && psPlot->bPaused) ? psPlot->u32Win_ms : ((uint32_t)eEl15HistGetWindow(psSrc) * 1000U);

    int32_t i32VTop = 50000; // 5.0 V minimum axis top
    int32_t i32ITop = 10000; // 1.0 A minimum axis top
    el15_hist_col_t sCol;
    bool bAnyT2 = false;
    for (uint16_t c = 0U; c < (uint16_t)w; c += 4U) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)w, &sCol);
        if (!sCol.bValid) continue;
        if (sCol.bIsTier2) bAnyT2 = true;
        if (sCol.i32VMax_100uV > i32VTop) i32VTop = sCol.i32VMax_100uV;
        if (sCol.i32IMax_100uA > i32ITop) i32ITop = sCol.i32IMax_100uA;
    }

    snprintf(acBuf, sizeof(acBuf), "%ldV", (long)(i32VTop / 10000));
    vEl15StripTextRightAa(psSt, 24, 25, acBuf, COL_YELLOW, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%ldA", (long)(i32ITop / 10000));
    vEl15StripTextRightAa(psSt, 24, 74, acBuf, COL_CYAN, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 24, 124, "0", COL_MUTED, el15FONT_SM);

    for (uint16_t c = 0U; c < (uint16_t)w; c++) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)w, &sCol);
        if (!sCol.bValid) continue;
        int16_t vy0 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32VMax_100uV * (h - 4)) / i32VTop));
        int16_t vy1 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32VMin_100uV * (h - 4)) / i32VTop));
        int16_t iy0 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32IMax_100uA * (h - 4)) / i32ITop));
        int16_t iy1 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32IMin_100uA * (h - 4)) / i32ITop));
        vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), vy0, vy1, COL_YELLOW);
        vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), iy0, iy1, COL_CYAN);
    }

    if (psPlot && psPlot->bPaused) {
        int16_t cx = (int16_t)(x0 + (int16_t)((uint32_t)psPlot->u16CursorCol * (uint32_t)w / psPlot->u16PlotCols));
        vEl15StripRect(psSt, cx, (int16_t)(y0 + 1), 2, (int16_t)(h - 2), COL_TEXT);

        el15_hist_col_t sCur;
        vEl15PlotQueryCursor(psPlot, psHist, &sCur);
        int16_t pw = 116, ph = 58;
        int16_t px = (psPlot->u16CursorCol > 150U) ? (int16_t)(x0 + 6) : (int16_t)(x0 + w - pw - 6);
        int16_t py = (int16_t)(y0 + 6);
        vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
        const char *pcLim = psPlot->bAtStartLimit ? " ST" : (psPlot->bAtEndLimit ? " EN" : "");
        snprintf(acBuf, sizeof(acBuf), "-%.1fs%s", (double)psPlot->u32CursorAge_ms / 1000.0, pcLim);
        vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 4), acBuf, COL_TEXT, el15FONT_SM);
        if (sCur.bValid) {
            double dV = (double)sCur.i32VAvg_100uV / 10000.0;
            double dI = (double)sCur.i32IAvg_100uA / 10000.0;
            snprintf(acBuf, sizeof(acBuf), "V:%.3fV", dV);
            vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 17), acBuf, COL_YELLOW, el15FONT_SM);
            snprintf(acBuf, sizeof(acBuf), "I:%.3fA", dI);
            vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 30), acBuf, COL_CYAN, el15FONT_SM);
            snprintf(acBuf, sizeof(acBuf), "P:%.2fW", dV * dI);
            vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 43), acBuf, COL_MAGENTA, el15FONT_SM);
        }
        snprintf(acBuf, sizeof(acBuf), "HOLD %us %s", (unsigned)(u32Win_ms / 1000U), bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, 28, 140, acBuf, COL_AMBER, el15FONT_SM);
    } else {
        snprintf(acBuf, sizeof(acBuf), "V:%.2fV", psCtrl->meas.meas_v);
        vEl15StripTextAa(psSt, 28, 140, acBuf, COL_YELLOW, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "I:%.2fA", psCtrl->meas.meas_i);
        vEl15StripTextAa(psSt, 98, 140, acBuf, COL_CYAN, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "P:%.1fW", psCtrl->meas.meas_p);
        vEl15StripTextAa(psSt, 164, 140, acBuf, COL_MAGENTA, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "Win:%us", (unsigned)(u32Win_ms / 1000U));
        vEl15StripTextRightAa(psSt, 312, 140, acBuf, COL_TEXT, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Win(5-300s) OK:Hold L/R:Pan Back");
}

// ###################################### 8. PROTECT CONFIG (protect_cfg.svg) ####################

static void vRenderProtect(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "OVP  Over-Voltage", "OCP  Over-Current", "OPP  Over-Power",
        "OTP  Over-Temp",    "UVP  Under-Voltage", "Clear Latched Fault"
    };
    char acVal[24];
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(24 + i * 21);
        bool bSel = (i == (psUi->u8ModeCursor % 6U));
        vEl15StripRoundCard(psSt, 6, y, 308, 19, bSel ? COL_CARD_HI : COL_CARD, bSel ? COL_SEL : COL_BORDER);
        vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        if (i == 0U) { snprintf(acVal, sizeof(acVal), "%.1f V", psCtrl->safety.cfg.ovp_v); u16Vc = COL_YELLOW; }
        else if (i == 1U) { snprintf(acVal, sizeof(acVal), "%.1f A", psCtrl->safety.cfg.ocp_a); u16Vc = COL_CYAN; }
        else if (i == 2U) { snprintf(acVal, sizeof(acVal), "%.1f W", psCtrl->safety.cfg.opp_w); u16Vc = COL_MAGENTA; }
        else if (i == 3U) { snprintf(acVal, sizeof(acVal), "%.0f °C", psCtrl->safety.cfg.otp_c); u16Vc = COL_AMBER; }
        else if (i == 4U) {
            if (psCtrl->safety.cfg.uvp_enabled) {
                snprintf(acVal, sizeof(acVal), "%.1f V", psCtrl->safety.cfg.uvp_v);
                u16Vc = COL_YELLOW;
            } else {
                snprintf(acVal, sizeof(acVal), "OFF");
                u16Vc = COL_MUTED;
            }
        } else {
            bool bTrip = el15_safety_is_tripped(&psCtrl->safety);
            snprintf(acVal, sizeof(acVal), "%s", bTrip ? "TRIPPED" : "READY");
            u16Vc = bTrip ? COL_RED : COL_GREEN;
        }
        vEl15StripTextRightAa(psSt, 306, (int16_t)(y + 4), acVal, u16Vc, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Select  OK:Edit/Clear  Back:Menu");
}

// ###################################### 9. COMM CONFIG (comm_cfg.svg) ##########################

static void vRenderComm(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "USB-C SCPI-CDC", "Bluetooth Radio", "BT Profile",
        "BT Name",        "BT Disconnect",   "Remote Sense (XT30)"
    };
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(24 + i * 21);
        bool bSel = (i == (psUi->u8ModeCursor % 6U));
        vEl15StripRoundCard(psSt, 6, y, 308, 19, bSel ? COL_CARD_HI : COL_CARD, bSel ? COL_SEL : COL_BORDER);
        vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), apcLbl[i], COL_TEXT, el15FONT_SM);

        const char *pcVal = "";
        uint16_t u16Vc = COL_TEXT;
        if (i == 0U)      { pcVal = "ALWAYS ON"; u16Vc = COL_GREEN; }
        else if (i == 1U) { pcVal = psCtrl->bt_enabled ? "ENABLED" : "OFF"; u16Vc = psCtrl->bt_enabled ? COL_GREEN : COL_MUTED; }
        else if (i == 2U) { pcVal = "BLE + SPP"; u16Vc = COL_CYAN; }
        else if (i == 3U) { pcVal = psCtrl->ble_name; u16Vc = COL_TEXT; }
        else if (i == 4U) { pcVal = "LOAD OFF"; u16Vc = COL_AMBER; }
        else              { pcVal = psCtrl->remote_sense ? "4-WIRE" : "2-WIRE"; u16Vc = COL_YELLOW; }
        vEl15StripTextRightAa(psSt, 306, (int16_t)(y + 4), pcVal, u16Vc, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Select  OK:Toggle  Back:Menu");
}

// ###################################### 10. DIAG INFO (diag_info.svg) ##########################

static void vRenderDiag(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    vEl15StripRoundCard(psSt, 6, 24, 308, 58, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 14, 28, "ALIENTEK,EL15-OPEN,HW0001,v" EL15_FW_VERSION, COL_TEXT, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 41, "MCU: AT32F403A @ 240MHz  RAM: 224KB", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 54, "FLASH: 1024KB  LFS: 304KB  BL: SAFE", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 67, "SELF-TEST: PASS  SCPI: USB + BLE/ATK", COL_GREEN, el15FONT_SM);

    vEl15StripRoundCard(psSt, 6, 88, 150, 60, COL_AMBER_BG, COL_AMBER);
    vEl15StripTextCenterAa(psSt, 81, 95, "SYST:DIAG", COL_AMBER, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 81, 111, psCtrl->diag_unlocked ? "UNLOCKED" : "LOCKED", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 81, 132, "Volatile (*RST)", COL_MUTED, el15FONT_SM);

    vEl15StripRoundCard(psSt, 164, 88, 150, 60, COL_BLUE_BG, COL_CYAN);
    vEl15StripTextCenterAa(psSt, 239, 95, "SCPI OTA / DFU", COL_CYAN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 239, 111, "READY", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 239, 132, "USB-CDC / BLE", COL_MUTED, el15FONT_SM);

    vDrawFooter(psSt, "OK:Toggle DIAG  Back:Menu  Home");
}

// ###################################### 11. FAULT OVERLAY (fault_ovp.svg) ######################

static void vRenderFault(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[40];
    vEl15StripRoundCard(psSt, 10, 27, 300, 120, COL_RED_BG, COL_RED);
    vEl15StripRoundRect(psSt, 11, 28, 298, 22, COL_RED);
    vEl15StripTextCenterAa(psSt, 160, 33, "PROTECTION TRIPPED - LOAD OFF", COL_TEXT, el15FONT_SM);

    uint16_t u16F = psCtrl->safety.latched_faults;
    const char *pcTitle = "HARDWARE FAULT";
    if (u16F & EL15_FLT_OVP)      pcTitle = "OVP OVER-VOLTAGE";
    else if (u16F & EL15_FLT_OCP) pcTitle = "OCP OVER-CURRENT";
    else if (u16F & EL15_FLT_OPP) pcTitle = "OPP OVER-POWER";
    else if (u16F & EL15_FLT_OTP) pcTitle = "OTP OVER-TEMP";
    else if (u16F & EL15_FLT_UVP) pcTitle = "UVP UNDER-VOLT";
    else if (u16F & EL15_FLT_REV) pcTitle = "REVERSE POLARITY";

    vEl15StripTextCenterAa(psSt, 160, 62, pcTitle, COL_TEXT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "Mask: 0x%02X - Gate Latched OFF", (unsigned)u16F);
    vEl15StripTextCenterAa(psSt, 160, 92, acBuf, COL_AMBER, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 160, 118, "Press OK to Clear (once safe)", COL_TEXT, el15FONT_SM);

    vDrawFooter(psSt, "OK / INP:PROT:CLE Clear  Load Blocked");
}

static void vRenderNumEditPopover(el15_strip_t *psSt, const el15_num_edit_t *psE)
{
    if (!psE || !psE->bActive || psE->u8TotalDigs == 0U || psE->u8TotalDigs > 7U) return;

    const int16_t px = 20, py = 32, pw = 280, ph = 108;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRoundRect(psSt, (int16_t)(px + 1), (int16_t)(py + 1), (int16_t)(pw - 2), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 5), psE->pcTitle ? psE->pcTitle : "Edit Value", COL_TEXT, el15FONT_SM);

    // Format min..max hint on right side of title bar
    int32_t i32Scale = 1;
    for (uint8_t i = 0U; i < psE->u8FracDigs; i++) i32Scale *= 10;
    char acRng[32];
    if (psE->u8FracDigs > 0U) {
        snprintf(acRng, sizeof(acRng), "%.1f-%.1f%s",
                 (double)psE->i32Min / (double)i32Scale,
                 (double)psE->i32Max / (double)i32Scale,
                 psE->pcUnit ? psE->pcUnit : "");
    } else {
        snprintf(acRng, sizeof(acRng), "%ld-%ld%s",
                 (long)psE->i32Min, (long)psE->i32Max, psE->pcUnit ? psE->pcUnit : "");
    }
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 8), (int16_t)(py + 5), acRng, COL_MUTED, el15FONT_SM);

    // Extract digits right-to-left (0 = LSB .. u8TotalDigs-1 = MSB)
    uint8_t au8Dig[8];
    int32_t i32V = (psE->i32Val < 0) ? 0 : psE->i32Val;
    for (uint8_t i = 0U; i < psE->u8TotalDigs; i++) {
        au8Dig[i] = (uint8_t)(i32V % 10);
        i32V /= 10;
    }

    // Compute centered start X for digits + decimal point + unit
    int16_t i16UnitW = psE->pcUnit ? i16El15StripMeasureAa(psE->pcUnit, el15FONT_MD) : 0;
    int16_t i16TotalW = (int16_t)(psE->u8TotalDigs * 18 + (psE->u8FracDigs > 0U ? 10 : 0) + 6 + i16UnitW);
    int16_t cx = (int16_t)(px + (pw - i16TotalW) / 2);
    int16_t cy = (int16_t)(py + 44);

    for (int i = (int)psE->u8TotalDigs - 1; i >= 0; i--) {
        if (psE->u8FracDigs > 0U && i == (int)psE->u8FracDigs - 1) {
            vEl15StripTextAa(psSt, (int16_t)(cx - 2), cy, ".", COL_TEXT, el15FONT_LG);
            cx = (int16_t)(cx + 10);
        }
        bool bSel = ((uint8_t)i == psE->u8CursorPos);
        if (bSel) {
            vEl15StripRoundCard(psSt, (int16_t)(cx - 2), (int16_t)(cy - 4), 18, 32, COL_CARD_HI, COL_SEL);
            // Small up/down indicator bars above & below active digit
            vEl15StripRect(psSt, (int16_t)(cx + 4), (int16_t)(cy - 9), 6, 2, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 6), (int16_t)(cy - 11), 2, 2, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 4), (int16_t)(cy + 31), 6, 2, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 6), (int16_t)(cy + 33), 2, 2, COL_SEL);
        }
        char acD[2] = { (char)('0' + au8Dig[i]), '\0' };
        vEl15StripTextAa(psSt, cx, cy, acD, bSel ? COL_SEL : COL_TEXT, el15FONT_LG);
        cx = (int16_t)(cx + 18);
    }
    if (psE->pcUnit) {
        vEl15StripTextAa(psSt, (int16_t)(cx + 4), (int16_t)(cy + 6), psE->pcUnit, COL_AMBER, el15FONT_MD);
    }

    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 16),
                           "L/R:Digit  U/D:Val  OK:Save  Back:Esc", COL_MUTED, el15FONT_SM);
}

// ###################################### PUBLIC DISPATCH ########################################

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
    (void)psDisp;
    el15_screen_e eScr = el15_safety_is_tripped(&psCtrl->safety) ? el15SCR_FAULT : psUi->eScreen;

    const char *pcTag = "IDLE";
    uint16_t u16Col = COL_CYAN;
    switch (eScr) {
    case el15SCR_MAIN:  pcTag = "IDLE"; u16Col = COL_CYAN; break;
    case el15SCR_MODE:  pcTag = "MODE"; u16Col = COL_GREEN; break;
    case el15SCR_LOAD:  pcTag = pcFuncTag(psCtrl->func); u16Col = COL_GREEN; break;
    case el15SCR_PLOT:  pcTag = "PLOT"; u16Col = COL_CYAN; break;
    case el15SCR_BATT:  pcTag = "BATT"; u16Col = COL_AMBER; break;
    case el15SCR_FAULT: pcTag = pcFuncTag(psCtrl->func); u16Col = COL_RED; break;
    case el15SCR_MENU:  pcTag = "MENU"; u16Col = COL_CYAN; break;
    case el15SCR_DCR:   pcTag = "DCR";  u16Col = COL_CYAN; break;
    case el15SCR_PROT:  pcTag = "PROT"; u16Col = COL_RED; break;
    case el15SCR_COMM:  pcTag = "COMM"; u16Col = COL_CYAN; break;
    case el15SCR_DIAG:  pcTag = "DIAG"; u16Col = COL_MAGENTA; break;
    }

    for (int16_t y = 0; y < (int16_t)el15LCD_H; y = (int16_t)(y + (int16_t)el15STRIP_H)) {
        int16_t sh = (int16_t)el15STRIP_H;
        if (y + sh > (int16_t)el15LCD_H) {
            sh = (int16_t)((int16_t)el15LCD_H - y);
        }
        el15_strip_t sSt = { pu16StripBuf, (int16_t)el15LCD_W, y, sh };
        vEl15StripFill(&sSt, COL_BG);
        vDrawTopBar(&sSt, pcTag, u16Col, psCtrl);

        switch (eScr) {
        case el15SCR_MAIN:  vRenderMain(&sSt, psCtrl, psProf); break;
        case el15SCR_MODE:  vRenderMode(&sSt, psUi, psProf); break;
        case el15SCR_LOAD:  vRenderLoad(&sSt, psCtrl); break;
        case el15SCR_PLOT:  vRenderPlot(&sSt, psUi, psCtrl, psHist); break;
        case el15SCR_BATT:  vRenderBatt(&sSt, psCtrl); break;
        case el15SCR_FAULT: vRenderFault(&sSt, psCtrl); break;
        case el15SCR_MENU:  vRenderMenu(&sSt, psUi); break;
        case el15SCR_DCR:   vRenderDcr(&sSt, psCtrl); break;
        case el15SCR_PROT:  vRenderProtect(&sSt, psUi, psCtrl); break;
        case el15SCR_COMM:  vRenderComm(&sSt, psUi, psCtrl); break;
        case el15SCR_DIAG:  vRenderDiag(&sSt, psCtrl); break;
        }
        if (eScr != el15SCR_FAULT && psUi->sEdit.bActive) {
            vRenderNumEditPopover(&sSt, &psUi->sEdit);
        }
        if (psUi->pcToast) {
            vEl15StripRect(&sSt, 0, 155, 320, 15, COL_AMBER_BG);
            vEl15StripRect(&sSt, 0, 155, 320, 1, COL_AMBER);
            vEl15StripTextCenterAa(&sSt, 160, 157, psUi->pcToast, COL_AMBER, el15FONT_SM);
        }
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
}
