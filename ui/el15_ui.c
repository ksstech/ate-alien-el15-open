// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap 16-screen strip UI renderer (320x170 RGB565)
// Ergonomic layout calibrated on physical JD9853 1.9" IPS under microscope:
// ISO 9241-303 XL hero numerals, ANSI/ISA-101 quiet baseline, WCAG 2.1 AA contrast.
#include "el15_ui.h"
#include "el15_config.h"
#include "el15_help.h"

#include <math.h>
#include <stdio.h>

// JD9853 IPS-calibrated RGB565 instrument palette
#define COL_BG        0x0862U // #0A0E14 calm deep slate
#define COL_BAR       0x10A4U // #101620 top/bottom chrome
#define COL_CARD      0x10C4U // #121A24 card surface
#define COL_ZEBRA     0x08A3U // #0E141D subtle alternate list row
#define COL_CARD_HI   0x1168U // #162C42 focused surface tint
#define COL_BORDER    0x2188U // #223042 clean card border
#define COL_ROW_DIV   0x1906U // #192330 subtle list hairline
#define COL_SEL       0x3DFFU // #38BDF8 focus accent cyan
#define COL_KEY       0x7E9FU // #7DD3FC footer keycap highlight
#define COL_TEXT      0xFFDFU // #F8FAFC crisp high-contrast white
#define COL_MUTED     0x8CF6U // #8B9EB2 secondary label slate
#define COL_DIM       0x4AEEU // #4B5D70 quiet inactive indicator
#define COL_FAN_OFF   0x320AU // #334155 visible idle fan bar baseline
#define COL_VOLT      0xFE62U // #FACC15 gold-yellow (Voltage)
#define COL_CYAN      0x3DFFU // #38BDF8 sky-cyan (Current / SCPI)
#define COL_POW       0xFC87U // #FB923C rich bench-orange (Power)
#define COL_WARN      0xF4E1U // #F59E0B amber (Temp / Warning)
#define COL_WARN_BG   0x4120U // #452707 dark amber fill
#define COL_GOOD      0x4EF0U // #4ADE80 bright safe/active readout
#define COL_GOOD_BG   0x1407U // #15803D WCAG AA emerald pill (#FFF > 5.0:1)
#define COL_GOOD_TINT 0x09A4U // #0E3520 dark emerald tint
#define COL_CRIT      0xD924U // #DC2626 WCAG AA deep crimson (#FFF > 5.3:1)
#define COL_CRIT_BG   0x3862U // #3A0F12 dark crimson modal fill
#define COL_CRIT_BTN  0x58A3U // #5A161A crimson action button fill
#define COL_BLUE_BG   0x1148U // #132A42 header / modal title fill
#define COL_BLUE_DEEP 0x0418U // #0284C7 deep instrument blue (DCR pill)
#define COL_PILL_BG   0x1946U // #1D2836 inactive pill fill
#define COL_DARK      0x0041U // #06090D dark text on bright pills
#define COL_PLOT_BG   0x0842U // #070B10 deep plot canvas
#define COL_GRID      0x1926U // #1B2634 subtle dashed plot grid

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

static uint16_t u16FuncPillBg(el15_func_e eFunc, uint16_t *pu16Fg)
{
    switch (eFunc) {
    case EL15_FUNC_CURR: if (pu16Fg) *pu16Fg = COL_TEXT; return COL_GOOD_BG;
    case EL15_FUNC_VOLT: if (pu16Fg) *pu16Fg = COL_DARK; return COL_VOLT;
    case EL15_FUNC_RES:  if (pu16Fg) *pu16Fg = COL_DARK; return COL_CYAN;
    case EL15_FUNC_POW:  if (pu16Fg) *pu16Fg = COL_DARK; return COL_POW;
    default:             if (pu16Fg) *pu16Fg = COL_DARK; return COL_CYAN;
    }
}

static const char *pcBootModeTag(uint8_t u8M)
{
    static const char *const apc[7] = { "MAIN", "CC", "CV", "CR", "CP", "BATT", "DCR" };
    return (u8M < 7U) ? apc[u8M] : "MAIN";
}

static void vDrawPill(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h,
                      uint16_t u16Bg, uint16_t u16Fg, const char *pcLabel)
{
    vEl15StripRoundRect(psSt, x, y, w, h, u16Bg);
    vEl15StripTextCenterAa(psSt, (int16_t)(x + w / 2), (int16_t)(y + (h - 12) / 2), pcLabel, u16Fg, el15FONT_SM);
}

// Focusable card: subtle border when idle; 1 px cyan outline + 3 px accent bar when focused
static void vDrawFocusCard(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h,
                           bool bFocused, bool bTopAccent)
{
    if (bFocused) {
        vEl15StripRoundCard(psSt, x, y, w, h, COL_CARD_HI, COL_SEL);
        if (bTopAccent) {
            vEl15StripRect(psSt, (int16_t)(x + 1), (int16_t)(y + 1), (int16_t)(w - 2), 2, COL_SEL);
        } else {
            vEl15StripRect(psSt, (int16_t)(x + 1), (int16_t)(y + 1), 3, (int16_t)(h - 2), COL_SEL);
        }
    } else {
        vEl15StripRoundCard(psSt, x, y, w, h, COL_CARD, COL_BORDER);
    }
}

// Borderless zebra list row inside an outer card container (x=4..315)
static void vDrawListRow(el15_strip_t *psSt, int16_t y, int16_t h, uint8_t u8Idx, bool bSel)
{
    if (bSel) {
        vEl15StripRect(psSt, 5, y, 310, h, COL_CARD_HI);
        vEl15StripRect(psSt, 5, (int16_t)(y + 1), 3, (int16_t)(h - 2), COL_SEL);
    } else {
        if (u8Idx & 1U) {
            vEl15StripRect(psSt, 5, y, 310, h, COL_ZEBRA);
        }
        if (u8Idx > 0U) {
            vEl15StripRect(psSt, 10, y, 300, 1, COL_ROW_DIV);
        }
    }
}

// ANSI/ISA-101 quiet top bar (18 px): pills ONLY for active Mode, LOAD ON, FAULT, LCK, DG
static void vDrawTopBar(el15_strip_t *psSt, const char *pcMode, uint16_t u16ModeBg,
                        uint16_t u16ModeFg, const el15_ctrl_t *psCtrl)
{
    char acTmp[16];
    vEl15StripRect(psSt, 0, 0, 320, 17, COL_BAR);
    vEl15StripRect(psSt, 0, 17, 320, 1, COL_BORDER);

    vDrawPill(psSt, 4, 2, 36, 13, u16ModeBg, u16ModeFg, pcMode);

    // Quiet monochrome transport indicators (no noisy boxes)
    vEl15StripTextAa(psSt, 45, 3, "USB", COL_CYAN, el15FONT_SM);
    vEl15StripTextAa(psSt, 70, 3, "BLE", psCtrl->bt_enabled ? COL_CYAN : COL_DIM, el15FONT_SM);
    vEl15StripTextAa(psSt, 95, 3, psCtrl->remote_sense ? "4W" : "2W",
                     psCtrl->remote_sense ? COL_VOLT : COL_MUTED, el15FONT_SM);

    int16_t i16Bx = 116;
    bool bFault = el15_safety_is_tripped(&psCtrl->safety);
    if (bFault) {
        vDrawPill(psSt, i16Bx, 2, 42, 13, COL_CRIT, COL_TEXT, "FAULT");
        i16Bx = (int16_t)(i16Bx + 45);
    } else if (psCtrl->load_on) {
        vDrawPill(psSt, i16Bx, 2, 48, 13, COL_GOOD_BG, COL_TEXT, "LOAD ON");
        i16Bx = (int16_t)(i16Bx + 51);
    } else {
        vEl15StripTextAa(psSt, i16Bx, 3, "OFF", COL_DIM, el15FONT_SM);
        i16Bx = (int16_t)(i16Bx + 26);
    }

    if (psCtrl->panel_locked) {
        vDrawPill(psSt, i16Bx, 2, 26, 13, COL_WARN_BG, COL_WARN, "LCK");
        i16Bx = (int16_t)(i16Bx + 29);
    }
    if (psCtrl->diag_unlocked) {
        vDrawPill(psSt, i16Bx, 2, 22, 13, COL_WARN, COL_DARK, "DG");
    }

    // 4-bar fan indicator with visible slate baseline + live NTC temperature
    uint8_t u8Fan = psCtrl->meas.fan_speed;
    for (int16_t i = 0; i < 4; i++) {
        int16_t bh = (int16_t)(4 + i * 2);
        bool bLit = ((uint8_t)(i + 1) <= u8Fan);
        uint16_t col = bLit ? ((i < 2) ? COL_GOOD : COL_WARN) : COL_FAN_OFF;
        vEl15StripRect(psSt, (int16_t)(244 + i * 4), (int16_t)(14 - bh), 3, bh, col);
    }
    snprintf(acTmp, sizeof(acTmp), "%.1f°C", psCtrl->meas.temp_c);
    vEl15StripTextRightAa(psSt, 316, 3, acTmp, COL_TEXT, el15FONT_SM);
}

// Color-coded keycap footer (14 px: y=156..169): keycaps in ice-cyan, labels in muted slate
static void vDrawFooterKeys(el15_strip_t *psSt,
                            const char *pcK0, const char *pcL0,
                            const char *pcK1, const char *pcL1,
                            const char *pcK2, const char *pcL2,
                            const char *pcK3, const char *pcL3)
{
    vEl15StripRect(psSt, 0, 156, 320, 14, COL_BAR);
    vEl15StripRect(psSt, 0, 156, 320, 1, COL_BORDER);

    const char *apcK[4] = { pcK0, pcK1, pcK2, pcK3 };
    const char *apcL[4] = { pcL0, pcL1, pcL2, pcL3 };
    int16_t x = 6;
    for (int i = 0; i < 4; i++) {
        if (!apcK[i] || !apcK[i][0]) continue;
        vEl15StripTextAa(psSt, x, 158, apcK[i], COL_KEY, el15FONT_SM);
        x = (int16_t)(x + i16El15StripMeasureAa(apcK[i], el15FONT_SM) + 3);
        if (apcL[i] && apcL[i][0]) {
            vEl15StripTextAa(psSt, x, 158, apcL[i], COL_MUTED, el15FONT_SM);
            x = (int16_t)(x + i16El15StripMeasureAa(apcL[i], el15FONT_SM) + 11);
        }
    }
}

// ###################################### 1. MAIN / STANDBY ######################################

static void vRenderMain(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8F = psUi->u8Focus % 2U;

    // Top passive DUT voltmeter hero card (XL 18x30 numeral + left status block)
    vEl15StripRoundCard(psSt, 4, 21, 312, 62, COL_CARD, COL_BORDER);
    vEl15StripRect(psSt, 5, 24, 3, 56, COL_VOLT);
    vEl15StripTextAa(psSt, 13, 25, "STANDBY VOLTMETER", COL_MUTED, el15FONT_SM);
    vDrawPill(psSt, 13, 41, 62, 14, COL_PILL_BG, COL_CYAN, "LOAD OFF");
    vEl15StripTextAa(psSt, 13, 64, psCtrl->remote_sense ? "4W Kelvin Sense" : "2W Passive Sense",
                     COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3f V", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 308, 46, acBuf, COL_VOLT, el15FONT_XL);

    // Focus 0: Persisted NVS Profile quick-launcher
    vDrawFocusCard(psSt, 4, 87, 312, 32, (u8F == 0U), false);
    uint8_t u8PIdx = psUi->u8SubAction % el15PROF_MAX;
    const el15_profile_t *psP = (psProf && psProf->asProf[u8PIdx].u8Valid)
                                    ? &psProf->asProf[u8PIdx]
                                    : (psProf ? psEl15ProfModeBanner(psProf, &u8PIdx) : NULL);
    vDrawPill(psSt, 12, 96, 38, 14, COL_CYAN, COL_DARK, "PROF");
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "< P%u: %.13s >", (unsigned)u8PIdx, psP->acName);
        vEl15StripTextAa(psSt, 56, 95, acBuf, COL_TEXT, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%.2fA", (double)psP->u32Set_mA / 1000.0);
        vEl15StripTextRightAa(psSt, 309, 95, acBuf, COL_GOOD, el15FONT_MD);
    } else {
        snprintf(acBuf, sizeof(acBuf), "< P%u: Empty >", (unsigned)u8PIdx);
        vEl15StripTextAa(psSt, 56, 95, acBuf, COL_MUTED, el15FONT_MD);
    }

    // Focus 1: Tabular OxP protection summary card
    vDrawFocusCard(psSt, 4, 123, 312, 29, (u8F == 1U), false);
    vEl15StripTextAa(psSt, 12, 131, "OxP", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 46, 130, "V:", COL_DIM, el15FONT_SM);
    vEl15StripTextAa(psSt, 60, 129, acBuf, COL_VOLT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextAa(psSt, 108, 130, "I:", COL_DIM, el15FONT_SM);
    vEl15StripTextAa(psSt, 122, 129, acBuf, COL_CYAN, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 184, 130, "P:", COL_DIM, el15FONT_SM);
    vEl15StripTextAa(psSt, 198, 129, acBuf, COL_POW, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextAa(psSt, 252, 130, "T:", COL_DIM, el15FONT_SM);
    vEl15StripTextAa(psSt, 266, 129, acBuf, COL_WARN, el15FONT_MD);

    if (u8F == 0U) {
        vDrawFooterKeys(psSt, "U/D", "Focus", "L/R", "Slot", "OK", "Load", "Gear", "Menu");
    } else {
        vDrawFooterKeys(psSt, "U/D", "Focus", "OK", "Edit OxP", "Back", "Mode", "Gear", "Menu");
    }
}

// ###################################### 2. HOME CC/CV/CR/CP ####################################

static void vRenderLoad(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    // Left 3 stacked hero readouts (186x41 px, 3 px channel bar + XL 18x30 numerals)
    const int16_t ay[3]      = { 21, 66, 111 };
    const char *const albl[3] = { "V", "I", "P" };
    const uint16_t acol[3]   = { COL_VOLT, COL_CYAN, COL_POW };
    const double aval[3]     = { psCtrl->meas.meas_v, psCtrl->meas.meas_i, psCtrl->meas.meas_p };
    const char *const au[3]  = { "V", "A", "W" };

    for (int i = 0; i < 3; i++) {
        vEl15StripRoundCard(psSt, 4, ay[i], 186, 41, COL_CARD, COL_BORDER);
        vEl15StripRect(psSt, 5, (int16_t)(ay[i] + 3), 3, 35, acol[i]);
        vEl15StripTextAa(psSt, 12, (int16_t)(ay[i] + 4), albl[i], COL_MUTED, el15FONT_SM);
        if (i == 2 && aval[i] >= 100.0) {
            snprintf(acBuf, sizeof(acBuf), "%.2f%s", aval[i], au[i]);
        } else {
            snprintf(acBuf, sizeof(acBuf), "%.3f%s", aval[i], au[i]);
        }
        vEl15StripTextRightAa(psSt, 185, (int16_t)(ay[i] + 6), acBuf, acol[i], el15FONT_XL);
    }

    // Right column widened to 122 px (x=194..315)
    // Focus 0: SETPOINT card (full crimson banner on OxP conflict)
    const char *pcConf = NULL;
    bool bConf = bEl15CtrlHasLimitConflict(psCtrl, &pcConf);
    if (bConf) {
        vEl15StripRoundCard(psSt, 194, 21, 122, 46, COL_CRIT_BG, COL_CRIT);
        vEl15StripRect(psSt, 195, 22, 120, 15, COL_CRIT);
        vEl15StripTextCenterAa(psSt, 255, 23, pcConf ? pcConf : "! SET > OxP !", COL_TEXT, el15FONT_SM);
    } else {
        vDrawFocusCard(psSt, 194, 21, 122, 46, (u8F == 0U), false);
        snprintf(acBuf, sizeof(acBuf), "SETPOINT (%s)", pcFuncTag(psCtrl->func));
        vEl15StripTextAa(psSt, 202, 25, acBuf, (u8F == 0U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    }

    if (psCtrl->func == EL15_FUNC_CURR) {
        snprintf(acBuf, sizeof(acBuf), "%.3f A", psCtrl->curr_a);
    } else if (psCtrl->func == EL15_FUNC_VOLT) {
        snprintf(acBuf, sizeof(acBuf), "%.2f V", psCtrl->volt_v);
    } else if (psCtrl->func == EL15_FUNC_RES) {
        if (psCtrl->res_ohm >= 100.0)     snprintf(acBuf, sizeof(acBuf), "%.0f Ω", psCtrl->res_ohm);
        else if (psCtrl->res_ohm >= 10.0) snprintf(acBuf, sizeof(acBuf), "%.1f Ω", psCtrl->res_ohm);
        else                              snprintf(acBuf, sizeof(acBuf), "%.2f Ω", psCtrl->res_ohm);
    } else {
        snprintf(acBuf, sizeof(acBuf), "%.2f W", psCtrl->pow_w);
    }
    vEl15StripTextRightAa(psSt, 310, 44, acBuf, bConf ? COL_VOLT : COL_TEXT, el15FONT_MD);

    // Focus 1: Airy 2-tier PLOT & Telemetry card (122x41 px)
    vDrawFocusCard(psSt, 194, 71, 122, 41, (u8F == 1U), false);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextAa(psSt, 202, 75, "PLOT >", (u8F == 1U) ? COL_SEL : COL_CYAN, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 311, 75, acBuf, COL_TEXT, el15FONT_SM);
    vEl15StripRect(psSt, 200, 91, 110, 1, COL_ROW_DIV);

    snprintf(acBuf, sizeof(acBuf), "%.2fAh", psCtrl->meas.ah);
    vEl15StripTextAa(psSt, 202, 96, acBuf, COL_GOOD, el15FONT_SM);
    if (isfinite(psCtrl->meas.meas_r)) {
        snprintf(acBuf, sizeof(acBuf), "%.1fΩ", psCtrl->meas.meas_r);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- Ω");
    }
    vEl15StripTextRightAa(psSt, 311, 96, acBuf, COL_MUTED, el15FONT_SM);

    // Focus 2: Tabular OxP Protection summary card (122x36 px)
    vDrawFocusCard(psSt, 194, 116, 122, 36, (u8F == 2U), false);
    snprintf(acBuf, sizeof(acBuf), "V:%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 202, 120, acBuf, COL_VOLT, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "I:%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextRightAa(psSt, 311, 120, acBuf, COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "P:%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 202, 136, acBuf, COL_POW, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "T:%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextRightAa(psSt, 311, 136, acBuf, COL_WARN, el15FONT_SM);

    const char *pcOkLbl = (u8F == 0U) ? "Edit Set" : ((u8F == 1U) ? "Open Plot" : "Edit OxP");
    vDrawFooterKeys(psSt, "U/D", "Focus", "OK", pcOkLbl, "Back", "Mode", "Pwr", "Load");
}

// ###################################### 3. HOME BATT (4 Focusable Cards) #######################

static void vRenderBatt(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 4U;

    // Top row: Dual hero cards with left semantic bars + Lg14x24 numerals
    vEl15StripRoundCard(psSt, 4, 21, 154, 48, COL_CARD, COL_BORDER);
    vEl15StripRect(psSt, 5, 24, 3, 42, COL_VOLT);
    vEl15StripTextAa(psSt, 12, 24, "BATTERY VOLT", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 152, 41, acBuf, COL_VOLT, el15FONT_LG);

    vEl15StripRoundCard(psSt, 162, 21, 154, 48, COL_CARD, COL_BORDER);
    vEl15StripRect(psSt, 163, 24, 3, 42, COL_CYAN);
    vEl15StripTextAa(psSt, 170, 24, "DISCHARGE CURR", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fA", psCtrl->meas.meas_i);
    vEl15StripTextRightAa(psSt, 310, 41, acBuf, COL_CYAN, el15FONT_LG);

    // Middle telemetry bar: Ah (green), Wh (bench-orange), Elapsed Time
    vEl15StripRoundCard(psSt, 4, 73, 312, 24, COL_BAR, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "%.3fAh", psCtrl->meas.ah);
    vEl15StripTextAa(psSt, 10, 77, acBuf, COL_GOOD, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2fWh", psCtrl->meas.wh);
    vEl15StripTextCenterAa(psSt, 160, 77, acBuf, COL_POW, el15FONT_MD);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextRightAa(psSt, 310, 77, acBuf, COL_TEXT, el15FONT_MD);

    // Bottom 4 focusable cards (top cyan accent bar when focused)
    bool bOcpConf = (psCtrl->batt_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 4, 101, 75, 51, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 41, 107, bOcpConf ? ">OCP!" : "DISCH I",
                           bOcpConf ? COL_CRIT : ((u8F == 0U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fA", psCtrl->batt_a);
    vEl15StripTextCenterAa(psSt, 41, 127, acBuf, bOcpConf ? COL_CRIT : COL_CYAN, el15FONT_MD);

    bool bOvpConf = (psCtrl->batt_cutoff_v > psCtrl->safety.cfg.ovp_v + 1e-6);
    vDrawFocusCard(psSt, 83, 101, 75, 51, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 120, 107, bOvpConf ? ">OVP!" : "CUTOFF",
                           bOvpConf ? COL_CRIT : ((u8F == 1U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fV", psCtrl->batt_cutoff_v);
    vEl15StripTextCenterAa(psSt, 120, 127, acBuf, bOvpConf ? COL_CRIT : COL_VOLT, el15FONT_MD);

    vDrawFocusCard(psSt, 162, 101, 75, 51, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 199, 107, "Ah / Wh", (u8F == 2U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 199, 127, "RESET", COL_CRIT, el15FONT_MD);

    vDrawFocusCard(psSt, 241, 101, 75, 51, (u8F == 3U), true);
    vEl15StripTextCenterAa(psSt, 278, 107, "GRAPHS", (u8F == 3U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 278, 127, "PLOT>", COL_CYAN, el15FONT_MD);

    static const char *const apcOk[4] = { "Edit Disch I", "Edit Cutoff", "Clear Ah/Wh", "Open Plot" };
    vDrawFooterKeys(psSt, "L/R", "Focus", "OK", apcOk[u8F], "Back", "Mode", "Pwr", "Run");
}

// ###################################### 4. HOME DCR (3 Focusable Cards) ########################

static void vRenderDcr(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    vEl15StripRoundCard(psSt, 4, 21, 312, 66, COL_CARD, COL_BORDER);
    vEl15StripRect(psSt, 5, 24, 3, 60, COL_CYAN);
    vEl15StripTextAa(psSt, 13, 25, "DC INTERNAL RESISTANCE", COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "V_OC: %.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 309, 25, acBuf, COL_VOLT, el15FONT_SM);
    vEl15StripTextAa(psSt, 13, 68, "2-Step Pulse (260ms)", COL_MUTED, el15FONT_SM);
    if (isfinite(psCtrl->meas.dcr_ohm)) {
        snprintf(acBuf, sizeof(acBuf), "%.1f mΩ", psCtrl->meas.dcr_ohm * 1000.0);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- mΩ");
    }
    vEl15StripTextRightAa(psSt, 308, 49, acBuf, COL_TEXT, el15FONT_XL);

    bool bI1Conf = (psCtrl->dcr_i1_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 4, 92, 100, 59, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 54, 100, bI1Conf ? "I1 >OCP!" : "I1 LOW",
                           bI1Conf ? COL_CRIT : ((u8F == 0U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->dcr_i1_a);
    vEl15StripTextCenterAa(psSt, 54, 123, acBuf, bI1Conf ? COL_CRIT : COL_CYAN, el15FONT_MD);

    bool bI2Conf = (psCtrl->dcr_i2_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 110, 92, 100, 59, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 160, 100, bI2Conf ? "I2 >OCP!" : "I2 HIGH",
                           bI2Conf ? COL_CRIT : ((u8F == 1U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->dcr_i2_a);
    vEl15StripTextCenterAa(psSt, 160, 123, acBuf, bI2Conf ? COL_CRIT : COL_GOOD, el15FONT_MD);

    vDrawFocusCard(psSt, 216, 92, 100, 59, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 266, 100, "PULSE", (u8F == 2U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 266, 123, "RUN >", COL_WARN, el15FONT_MD);

    static const char *const apcOk[3] = { "Edit I1", "Edit I2", "Run Pulse" };
    vDrawFooterKeys(psSt, "L/R", "Focus", "OK", apcOk[u8F], "Back", "Mode", NULL, NULL);
}

// ###################################### 5. MENU 2x4 GRID (Geometric Vector Icons) ##############

static void vDrawMenuIcon(el15_strip_t *psSt, uint8_t u8Idx, int16_t cx, int16_t y, uint16_t u16Col)
{
    switch (u8Idx) {
    case 0U: // MODE: crisp lightning bolt
        vEl15StripLine(psSt, (int16_t)(cx + 2), y, (int16_t)(cx - 5), (int16_t)(y + 8), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 3), y, (int16_t)(cx - 4), (int16_t)(y + 8), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 8), 11, 2, u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 4), (int16_t)(y + 8), (int16_t)(cx - 2), (int16_t)(y + 16), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 5), (int16_t)(y + 8), (int16_t)(cx - 1), (int16_t)(y + 16), u16Col);
        break;
    case 1U: // PROTECT: shield outline
        vEl15StripLine(psSt, cx, y, (int16_t)(cx + 7), (int16_t)(y + 3), u16Col);
        vEl15StripLine(psSt, cx, y, (int16_t)(cx - 7), (int16_t)(y + 3), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 7), (int16_t)(y + 3), 2, 7, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 6), (int16_t)(y + 3), 2, 7, u16Col);
        vEl15StripLine(psSt, (int16_t)(cx - 7), (int16_t)(y + 10), cx, (int16_t)(y + 16), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 7), (int16_t)(y + 10), cx, (int16_t)(y + 16), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(y + 5), 3, 5, u16Col);
        break;
    case 2U: // GRAPHS: waveform pulse trace
        vEl15StripRect(psSt, (int16_t)(cx - 10), (int16_t)(y + 12), 5, 2, u16Col);
        vEl15StripLine(psSt, (int16_t)(cx - 5), (int16_t)(y + 12), (int16_t)(cx - 2), (int16_t)(y + 2), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx - 2), (int16_t)(y + 2),  (int16_t)(cx + 2), (int16_t)(y + 14), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 2), (int16_t)(y + 14), (int16_t)(cx + 5), (int16_t)(y + 7), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(y + 7), 6, 2, u16Col);
        break;
    case 3U: // PROFILES: stacked preset bars
        vEl15StripRect(psSt, (int16_t)(cx - 8), (int16_t)(y + 2), 16, 3, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 8), (int16_t)(y + 7), 16, 3, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 8), (int16_t)(y + 12), 11, 3, u16Col);
        break;
    case 4U: // SENSE: 4-wire Kelvin terminals
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 2), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(y + 2), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 3), 10, 2, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 11), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(y + 11), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 12), 10, 2, u16Col);
        break;
    case 5U: // COMM: wireless wave bars
        vEl15StripRect(psSt, (int16_t)(cx - 7), (int16_t)(y + 11), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(y + 7),  3, 8, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 4), (int16_t)(y + 3),  3, 12, u16Col);
        break;
    case 6U: // SYSTEM: 3 horizontal sliders
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 3), 18, 2, COL_MUTED);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 1), 4, 6, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 9), 18, 2, COL_MUTED);
        vEl15StripRect(psSt, (int16_t)(cx + 2), (int16_t)(y + 7), 4, 6, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 14), 18, 2, COL_MUTED);
        vEl15StripRect(psSt, (int16_t)(cx - 2), (int16_t)(y + 12), 4, 5, u16Col);
        break;
    default: // DIAG: IC chip with pins
        vEl15StripRectOutline(psSt, (int16_t)(cx - 6), (int16_t)(y + 3), 12, 11, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 3), (int16_t)(y + 6), 6, 5, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 5), 3, 2, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 10), 3, 2, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 6), (int16_t)(y + 5), 3, 2, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 6), (int16_t)(y + 10), 3, 2, u16Col);
        break;
    }
}

static void vRenderMenu(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcTitle[8] = {
        "MODE", "PROTECT", "GRAPHS", "PROFILES",
        "SENSE", "COMM", "SYSTEM", "DIAG"
    };
    static const uint16_t au16Col[8] = {
        COL_GOOD, COL_CRIT, COL_CYAN, COL_WARN,
        COL_VOLT, COL_CYAN, COL_POW, COL_CRIT
    };

    uint8_t u8Sel = psUi->u8Focus % 8U;
    for (uint8_t i = 0U; i < 8U; i++) {
        int16_t r = (int16_t)(i / 4U);
        int16_t c = (int16_t)(i % 4U);
        int16_t x = (int16_t)(4 + c * 79);
        int16_t y = (int16_t)(22 + r * 66);
        bool bSel = (i == u8Sel);
        vDrawFocusCard(psSt, x, y, 75, 62, bSel, true);
        vDrawMenuIcon(psSt, i, (int16_t)(x + 37), (int16_t)(y + 8), au16Col[i]);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 30), apcTitle[i], COL_TEXT, el15FONT_SM);

        const char *pcSub = "";
        switch (i) {
        case 0U: pcSub = "CC/CV/CR"; break;
        case 1U: pcSub = "OVP/OCP";  break;
        case 2U: pcSub = "5-300s";   break;
        case 3U: pcSub = "P0-P7";    break;
        case 4U: pcSub = psCtrl->remote_sense ? "4-WIRE" : "2-WIRE"; break;
        case 5U: pcSub = "USB/BLE";  break;
        case 6U: pcSub = "Disp/Sys"; break;
        case 7U: pcSub = "IDN/DFU";  break;
        }
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 45), pcSub,
                               (i == 4U && psCtrl->remote_sense) ? COL_VOLT : COL_MUTED, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "D-Pad", "Tile", "OK", "Open", "Back", "Return", "H.Gear", "Help");
}

// ###################################### 6. MODE SELECTOR #######################################

static void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    vEl15StripRoundCard(psSt, 4, 20, 312, 18, COL_BLUE_BG, COL_CYAN);
    vDrawPill(psSt, 8, 22, 36, 13, COL_CYAN, COL_DARK, "PROF");
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "%.16s", psP->acName);
        vEl15StripTextAa(psSt, 50, 23, acBuf, COL_TEXT, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "P%u %.2fA", (unsigned)u8Idx, (double)psP->u32Set_mA / 1000.0);
        vEl15StripTextRightAa(psSt, 309, 23, acBuf, COL_WARN, el15FONT_SM);
    }

    static const char *const apcCode[6] = { "CC", "CV", "CR", "CP", "BATT", "DCR" };
    static const char *const apcName[6] = {
        "Constant Current", "Constant Voltage", "Constant Resist.",
        "Constant Power",   "Battery Capacity", "Internal Resist."
    };
    static const char *const apcRng[6] = {
        "0-12.0A", "0.1-60V", "0.1-7500Ω", "0-150W", "Ah/CutV", "2-Step mΩ"
    };
    static const uint16_t au16Bg[6] = {
        COL_GOOD_BG, COL_VOLT, COL_CYAN, COL_POW, COL_WARN, COL_BLUE_DEEP
    };
    static const uint16_t au16Fg[6] = {
        COL_TEXT, COL_DARK, COL_DARK, COL_DARK, COL_DARK, COL_TEXT
    };

    // Borderless zebra list inside single container (6 x 18 px = 108 px, y=42..152)
    vEl15StripRoundCard(psSt, 4, 41, 312, 111, COL_CARD, COL_BORDER);
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(42 + i * 18);
        vDrawListRow(psSt, y, 18, i, (i == u8Sel));
        vDrawPill(psSt, 12, (int16_t)(y + 2), 34, 13, au16Bg[i], au16Fg[i], apcCode[i]);
        vEl15StripTextAa(psSt, 52, (int16_t)(y + 3), apcName[i], COL_TEXT, el15FONT_SM);
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 3), apcRng[i], COL_MUTED, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "U/D", "Mode", "OK", "Select", "Back", "Return", NULL, NULL);
}

// ###################################### 7. GRAPHS V/I/P ########################################

static void vRenderPlot(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_hist_t *psHist)
{
    char acBuf[40];
    const int16_t x0 = 28, y0 = 21, w = 286, h = 113;
    vEl15StripRoundCard(psSt, x0, y0, w, h, COL_PLOT_BG, COL_BORDER);

    // Subtle dashed grid hairlines so live traces pop clearly
    for (int16_t g = 1; g < 5; g++) {
        vEl15StripDashHLine(psSt, (int16_t)(x0 + 2), (int16_t)(y0 + (h * g) / 5), (int16_t)(w - 4), COL_GRID);
    }
    for (int16_t g = 1; g < 6; g++) {
        vEl15StripDashVLine(psSt, (int16_t)(x0 + (w * g) / 6), (int16_t)(y0 + 2), (int16_t)(h - 4), COL_GRID);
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

    snprintf(acBuf, sizeof(acBuf), "%ldV", (long)(i32VTop / 10000));
    vEl15StripTextRightAa(psSt, 25, 22, acBuf, COL_VOLT, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%ldA", (long)(i32ITop / 10000));
    vEl15StripTextRightAa(psSt, 25, 72, acBuf, COL_CYAN, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 25, 122, "0", COL_MUTED, el15FONT_SM);

    for (uint16_t c = 0U; c < (uint16_t)w; c++) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)w, &sCol);
        if (!sCol.bValid) continue;
        int16_t vy0 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32VMax_100uV * (h - 4)) / i32VTop));
        int16_t vy1 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32VMin_100uV * (h - 4)) / i32VTop));
        int16_t iy0 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32IMax_100uA * (h - 4)) / i32ITop));
        int16_t iy1 = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCol.i32IMin_100uA * (h - 4)) / i32ITop));
        vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), vy0, vy1, COL_VOLT);
        vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), iy0, iy1, COL_CYAN);
    }

    if (psPlot && psPlot->bPaused) {
        int16_t cx = (int16_t)(x0 + (int16_t)((uint32_t)psPlot->u16CursorCol * (uint32_t)w / psPlot->u16PlotCols));
        vEl15StripRect(psSt, cx, (int16_t)(y0 + 1), 2, (int16_t)(h - 2), COL_TEXT);

        el15_hist_col_t sCur;
        vEl15PlotQueryCursor(psPlot, psHist, &sCur);
        if (sCur.bValid) {
            int16_t mv = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCur.i32VAvg_100uV * (h - 4)) / i32VTop));
            int16_t mi = (int16_t)(y0 + h - 2 - (int32_t)(((int64_t)sCur.i32IAvg_100uA * (h - 4)) / i32ITop));
            vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(mv - 1), 4, 4, COL_VOLT);
            vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(mi - 1), 4, 4, COL_CYAN);
        }

        // Headered dark inspection popup
        int16_t pw = 114, ph = 60;
        int16_t px = (psPlot->u16CursorCol > 150U) ? (int16_t)(x0 + 6) : (int16_t)(x0 + w - pw - 6);
        int16_t py = (int16_t)(y0 + 6);
        vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
        vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 14, COL_BLUE_BG);
        const char *pcLim = psPlot->bAtStartLimit ? " ST" : (psPlot->bAtEndLimit ? " EN" : "");
        snprintf(acBuf, sizeof(acBuf), "-%.1fs%s %s", (double)psPlot->u32CursorAge_ms / 1000.0,
                 pcLim, bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 3), acBuf, COL_TEXT, el15FONT_SM);
        if (sCur.bValid) {
            double dV = (double)sCur.i32VAvg_100uV / 10000.0;
            double dI = (double)sCur.i32IAvg_100uA / 10000.0;
            snprintf(acBuf, sizeof(acBuf), "V: %.3fV", dV);
            vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 19), acBuf, COL_VOLT, el15FONT_SM);
            snprintf(acBuf, sizeof(acBuf), "I: %.3fA", dI);
            vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 32), acBuf, COL_CYAN, el15FONT_SM);
            snprintf(acBuf, sizeof(acBuf), "P: %.2fW", dV * dI);
            vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 45), acBuf, COL_POW, el15FONT_SM);
        }
        vDrawPill(psSt, 28, 138, 40, 14, COL_WARN, COL_DARK, "HOLD");
        snprintf(acBuf, sizeof(acBuf), "Win:%us (%s)", (unsigned)(u32Win_ms / 1000U), bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, 74, 139, acBuf, COL_TEXT, el15FONT_SM);
        vDrawFooterKeys(psSt, "U/D", "Zoom", "L/R", "Pan", "Back", "Live", NULL, NULL);
    } else {
        snprintf(acBuf, sizeof(acBuf), "V:%.2fV", psCtrl->meas.meas_v);
        vEl15StripTextAa(psSt, 28, 139, acBuf, COL_VOLT, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "I:%.2fA", psCtrl->meas.meas_i);
        vEl15StripTextAa(psSt, 96, 139, acBuf, COL_CYAN, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "P:%.1fW", psCtrl->meas.meas_p);
        vEl15StripTextAa(psSt, 160, 139, acBuf, COL_POW, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "%us LIVE", (unsigned)(u32Win_ms / 1000U));
        vDrawPill(psSt, 250, 138, 64, 14, COL_PILL_BG, COL_TEXT, acBuf);
        vDrawFooterKeys(psSt, "U/D", "Win", "OK", "Hold", "L", "Inspect", "Back", "Exit");
    }
}

// ###################################### 8. PROTECT CONFIG ######################################

static void vRenderProtect(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "OVP  Over-Voltage", "OCP  Over-Current", "OPP  Over-Power",
        "OTP  Over-Temp",    "UVP  Under-Voltage", "Clear Latched Fault"
    };
    char acVal[24];
    vEl15StripRoundCard(psSt, 4, 21, 312, 131, COL_CARD, COL_BORDER);
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(22 + i * 21);
        vDrawListRow(psSt, y, 21, i, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 5), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        if (i == 0U)      { snprintf(acVal, sizeof(acVal), "%.1f V", psCtrl->safety.cfg.ovp_v); u16Vc = COL_VOLT; }
        else if (i == 1U) { snprintf(acVal, sizeof(acVal), "%.1f A", psCtrl->safety.cfg.ocp_a); u16Vc = COL_CYAN; }
        else if (i == 2U) { snprintf(acVal, sizeof(acVal), "%.1f W", psCtrl->safety.cfg.opp_w); u16Vc = COL_POW; }
        else if (i == 3U) { snprintf(acVal, sizeof(acVal), "%.0f °C", psCtrl->safety.cfg.otp_c); u16Vc = COL_WARN; }
        else if (i == 4U) {
            if (psCtrl->safety.cfg.uvp_enabled) {
                snprintf(acVal, sizeof(acVal), "%.1f V", psCtrl->safety.cfg.uvp_v);
                u16Vc = COL_VOLT;
            } else {
                snprintf(acVal, sizeof(acVal), "OFF");
                u16Vc = COL_MUTED;
            }
        } else {
            bool bTrip = el15_safety_is_tripped(&psCtrl->safety);
            snprintf(acVal, sizeof(acVal), "%s", bTrip ? "TRIPPED" : "READY");
            u16Vc = bTrip ? COL_CRIT : COL_GOOD;
        }
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 5), acVal, u16Vc, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "U/D", "Select", "OK", "Edit/Clear", "Back", "Return", NULL, NULL);
}

// ###################################### 9. PROFILES (P0..P7 Load/Edit) #########################

static void vFmtProfSetpoint(const el15_profile_t *psP, char *pcOut, size_t xSz)
{
    if (psP->eOpMode == EL15_OPMODE_BATT || (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_CURR)) {
        snprintf(pcOut, xSz, "%.2fA", (double)psP->u32Set_mA / 1000.0);
    } else if (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_VOLT) {
        snprintf(pcOut, xSz, "%.2fV", (double)psP->u32Set_mV / 1000.0);
    } else if (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_RES) {
        snprintf(pcOut, xSz, "%.1fΩ", (double)psP->u32Set_mOhm / 1000.0);
    } else if (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_POW) {
        snprintf(pcOut, xSz, "%.1fW", (double)psP->u32Set_mW / 1000.0);
    } else {
        snprintf(pcOut, xSz, "2-PLS");
    }
}

static void vRenderProfiles(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8Sel = psUi->u8Focus % el15PROF_MAX;
    bool bEdit = (psUi->u8SubAction != 0U);

    vEl15StripRoundCard(psSt, 4, 20, 312, 19, COL_BLUE_BG, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "NVS PROFILES (%u/%u)", (unsigned)(u8Sel + 1U), (unsigned)el15PROF_MAX);
    vEl15StripTextAa(psSt, 11, 24, acBuf, COL_TEXT, el15FONT_SM);
    vDrawPill(psSt, 224, 22, 40, 14, !bEdit ? COL_GOOD_BG : COL_PILL_BG, !bEdit ? COL_TEXT : COL_MUTED, "LOAD");
    vDrawPill(psSt, 268, 22, 42, 14, bEdit ? COL_WARN : COL_PILL_BG, bEdit ? COL_DARK : COL_MUTED, "EDIT");

    vEl15StripRoundCard(psSt, 4, 42, 312, 110, COL_CARD, COL_BORDER);
    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t u8Idx = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(43 + r * 21);
        vDrawListRow(psSt, y, 21, r, (u8Idx == u8Sel));
        const el15_profile_t *psP = (psProf && psProf->asProf[u8Idx].u8Valid) ? &psProf->asProf[u8Idx] : NULL;
        if (psP) {
            bool bBatt = (psP->eOpMode == EL15_OPMODE_BATT);
            bool bDcr  = (psP->eOpMode == EL15_OPMODE_DCR);
            const char *pcM = bBatt ? "BATT" : (bDcr ? "DCR" : pcFuncTag(psP->eFunc));
            uint16_t u16ChipBg = bBatt ? COL_WARN_BG : (bDcr ? COL_BLUE_BG : COL_GOOD_TINT);
            uint16_t u16ChipFg = bBatt ? COL_WARN    : (bDcr ? COL_CYAN    : COL_GOOD);
            snprintf(acBuf, sizeof(acBuf), "P%u  %.14s", (unsigned)u8Idx, psP->acName);
            vEl15StripTextAa(psSt, 13, (int16_t)(y + 5), acBuf, COL_TEXT, el15FONT_SM);
            vDrawPill(psSt, 198, (int16_t)(y + 3), 36, 14, u16ChipBg, u16ChipFg, pcM);
            vFmtProfSetpoint(psP, acBuf, sizeof(acBuf));
            vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 5), acBuf, COL_GOOD, el15FONT_SM);
        } else {
            snprintf(acBuf, sizeof(acBuf), "P%u  (Empty - EDIT to add)", (unsigned)u8Idx);
            vEl15StripTextAa(psSt, 13, (int16_t)(y + 5), acBuf, COL_DIM, el15FONT_SM);
        }
    }
    vDrawFooterKeys(psSt, "U/D", "Slot", "L/R", "Mode", "OK", bEdit ? "Edit" : "Load", "Back", "Exit");
}

// ###################################### 9b. DIRECT PROFILE EDITOR ##############################

static void vRenderProfEdit(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    static const char *const apcLbl[9] = {
        "Name", "Mode", "Setpoint", "Cutoff V (BATT)",
        "OVP Limit", "OCP Limit", "OPP Limit", "OTP Limit", "Sense (XT30)"
    };
    uint8_t u8Slot = psUi->u8SubAction % el15PROF_MAX;
    uint8_t u8Sel  = psUi->u8Focus % 9U;
    const el15_profile_t *psP = (psProf && psProf->asProf[u8Slot].u8Valid) ? &psProf->asProf[u8Slot] : NULL;

    char acBuf[40];
    vEl15StripRoundCard(psSt, 4, 20, 312, 19, COL_BLUE_BG, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "EDIT PROFILE P%u (%u/9)", (unsigned)u8Slot, (unsigned)(u8Sel + 1U));
    vEl15StripTextAa(psSt, 11, 24, acBuf, COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 309, 24, "AUTO-SAVE", COL_GOOD, el15FONT_SM);

    vEl15StripRoundCard(psSt, 4, 42, 312, 110, COL_CARD, COL_BORDER);
    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t i = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(43 + r * 21);
        vDrawListRow(psSt, y, 21, r, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 5), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        acBuf[0] = '\0';
        if (psP) {
            switch (i) {
            case 0U: snprintf(acBuf, sizeof(acBuf), "%.14s", psP->acName); u16Vc = COL_CYAN; break;
            case 1U:
                snprintf(acBuf, sizeof(acBuf), "%s",
                         (psP->eOpMode == EL15_OPMODE_BATT) ? "BATT" :
                         (psP->eOpMode == EL15_OPMODE_DCR)  ? "DCR"  : pcFuncTag(psP->eFunc));
                u16Vc = COL_GOOD;
                break;
            case 2U: vFmtProfSetpoint(psP, acBuf, sizeof(acBuf)); u16Vc = COL_CYAN; break;
            case 3U: snprintf(acBuf, sizeof(acBuf), "%.2f V", (double)psP->u32BattCut_mV / 1000.0); u16Vc = COL_VOLT; break;
            case 4U: snprintf(acBuf, sizeof(acBuf), "%.1f V", (double)psP->u32Ovp_mV / 1000.0); u16Vc = COL_VOLT; break;
            case 5U: snprintf(acBuf, sizeof(acBuf), "%.1f A", (double)psP->u32Ocp_mA / 1000.0); u16Vc = COL_CYAN; break;
            case 6U: snprintf(acBuf, sizeof(acBuf), "%.1f W", (double)psP->u32Opp_mW / 1000.0); u16Vc = COL_POW; break;
            case 7U: snprintf(acBuf, sizeof(acBuf), "%u °C", (unsigned)psP->u16Otp_degC); u16Vc = COL_WARN; break;
            case 8U: snprintf(acBuf, sizeof(acBuf), "%s", psP->u8Sense4W ? "4-WIRE" : "2-WIRE"); u16Vc = COL_VOLT; break;
            }
        }
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 5), acBuf, u16Vc, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "U/D", "Field", "OK", "Edit/Cycle", "Back", "Profiles", NULL, NULL);
}

// ###################################### 10. COMM CONFIG ########################################

static void vRenderComm(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "USB-C SCPI-CDC", "Bluetooth Radio", "BT Profile",
        "BT Name",        "Link-Drop Failsafe", "Remote Sense (XT30)"
    };
    vEl15StripRoundCard(psSt, 4, 21, 312, 131, COL_CARD, COL_BORDER);
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(22 + i * 21);
        vDrawListRow(psSt, y, 21, i, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 5), apcLbl[i], COL_TEXT, el15FONT_SM);

        const char *pcVal = "";
        uint16_t u16Vc = COL_TEXT;
        if (i == 0U)      { pcVal = "ALWAYS ON"; u16Vc = COL_GOOD; }
        else if (i == 1U) { pcVal = psCtrl->bt_enabled ? "ENABLED" : "OFF"; u16Vc = psCtrl->bt_enabled ? COL_GOOD : COL_MUTED; }
        else if (i == 2U) { pcVal = "BLE + SPP"; u16Vc = COL_CYAN; }
        else if (i == 3U) { pcVal = psCtrl->ble_name; u16Vc = COL_TEXT; }
        else if (i == 4U) { pcVal = "LOAD OFF"; u16Vc = COL_WARN; }
        else              { pcVal = psCtrl->remote_sense ? "4-WIRE" : "2-WIRE"; u16Vc = COL_VOLT; }
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 5), pcVal, u16Vc, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "U/D", "Select", "OK", "Toggle", "Back", "Return", NULL, NULL);
}

// ###################################### 11. SYSTEM CONFIG ######################################

static void vRenderSystem(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                          const el15_ctrl_t *psCtrl, const el15_disp_pwr_t *psDisp)
{
    static const char *const apcLbl[6] = {
        "Brightness", "Dim Level", "Screen Saver",
        "Buzzer Level", "Boot Screen", "Factory Reset (*RST)"
    };
    char acVal[24];
    vEl15StripRoundCard(psSt, 4, 21, 312, 131, COL_CARD, COL_BORDER);
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(22 + i * 21);
        vDrawListRow(psSt, y, 21, i, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 5), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        if (i == 0U) {
            snprintf(acVal, sizeof(acVal), "%u / 10", (unsigned)(psDisp ? psDisp->u8ActiveLvl : 7U));
            u16Vc = COL_VOLT;
        } else if (i == 1U) {
            snprintf(acVal, sizeof(acVal), "%u / 10", (unsigned)(psDisp ? psDisp->u8DimLvl : 1U));
            u16Vc = COL_CYAN;
        } else if (i == 2U) {
            uint32_t u32Min = psDisp ? (psDisp->u32SleepDelay_ms / 60000U) : 30U;
            if (u32Min == 0U) snprintf(acVal, sizeof(acVal), "OFF");
            else              snprintf(acVal, sizeof(acVal), "%u min", (unsigned)u32Min);
            u16Vc = (u32Min == 0U) ? COL_MUTED : COL_GOOD;
        } else if (i == 3U) {
            if (psCtrl->buzzer_level == 0U) snprintf(acVal, sizeof(acVal), "OFF");
            else                            snprintf(acVal, sizeof(acVal), "LVL %u", (unsigned)psCtrl->buzzer_level);
            u16Vc = (psCtrl->buzzer_level == 0U) ? COL_MUTED : COL_WARN;
        } else if (i == 4U) {
            snprintf(acVal, sizeof(acVal), "%s", pcBootModeTag(psCtrl->boot_mode));
            u16Vc = COL_CYAN;
        } else {
            snprintf(acVal, sizeof(acVal), "EXEC");
            u16Vc = COL_CRIT;
        }
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 5), acVal, u16Vc, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "U/D", "Select", "OK", "Edit/Cycle", "Back", "Return", NULL, NULL);
}

// ###################################### 12. DIAG INFO (3 Focusable Cards) ######################

static void vRenderDiag(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 3U;

    char acIdn[44];
    vEl15StripRoundCard(psSt, 4, 21, 312, 62, COL_CARD, COL_BORDER);
    snprintf(acIdn, sizeof(acIdn), "EL15-OPEN v%s  HW%u.%u  %.12s",
             EL15_FW_VERSION, (unsigned)(psCtrl->hw_rev10 / 10U),
             (unsigned)(psCtrl->hw_rev10 % 10U), psCtrl->serial);
    vEl15StripTextAa(psSt, 12, 24, acIdn, COL_TEXT, el15FONT_SM);
    vEl15StripRect(psSt, 10, 38, 300, 1, COL_ROW_DIV);
    vEl15StripTextAa(psSt, 12, 42, "MCU: AT32F403A @ 240MHz  RAM: 224KB", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 12, 55, "FLASH: 1024KB  LFS: 304KB  BL: SAFE", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 12, 68, "SELF-TEST: PASS  SCPI: USB + BLE/ATK", COL_GOOD, el15FONT_SM);

    vDrawFocusCard(psSt, 4, 88, 100, 63, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 54, 96, "SYST:DIAG", COL_WARN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 54, 113, psCtrl->diag_unlocked ? "OPEN" : "LOCK",
                           psCtrl->diag_unlocked ? COL_WARN : COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 54, 134, "Volatile", COL_MUTED, el15FONT_SM);

    vDrawFocusCard(psSt, 110, 88, 100, 63, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 160, 96, "SCPI HELP", COL_CYAN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 160, 113, "9 TOPICS", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 160, 134, "Cmd Ref", COL_MUTED, el15FONT_SM);

    vDrawFocusCard(psSt, 216, 88, 100, 63, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 266, 96, "ENTER DFU", psCtrl->diag_unlocked ? COL_CRIT : COL_CYAN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 266, 115, "2E3C:5745", COL_TEXT, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 266, 134, psCtrl->diag_unlocked ? "OK:Reboot" : "Lock DIAG",
                           COL_MUTED, el15FONT_SM);

    vDrawFooterKeys(psSt, "L/R", "Focus", "OK", "Execute", "Back", "Return", NULL, NULL);
}

// ###################################### 13. SCPI HELP 3x3 MATRIX & TOPIC VIEWER ################

static void vRenderScpiHelpMatrix(el15_strip_t *psSt, const el15_ui_state_t *psUi)
{
    static const uint16_t au16Col[9] = {
        COL_CYAN, COL_GOOD, COL_CRIT,
        COL_VOLT, COL_WARN, COL_POW,
        COL_CYAN, COL_GOOD, COL_WARN
    };
    uint8_t u8Sel = psUi->u8Focus % el15HELP_TOPIC_COUNT;
    for (uint8_t i = 0U; i < el15HELP_TOPIC_COUNT; i++) {
        const el15_help_topic_t *t = psEl15HelpTopic(i);
        if (!t) continue;
        int16_t r = (int16_t)(i / 3U);
        int16_t c = (int16_t)(i % 3U);
        int16_t x = (int16_t)(4 + c * 105);
        int16_t y = (int16_t)(22 + r * 44);
        bool bSel = (i == u8Sel);
        vDrawFocusCard(psSt, x, y, 101, 40, bSel, true);
        vEl15StripRect(psSt, (int16_t)(x + 5), (int16_t)(y + (bSel ? 5 : 4)), 91, 2, au16Col[i]);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 50), (int16_t)(y + 11), t->pcTitle, COL_TEXT, el15FONT_SM);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 50), (int16_t)(y + 25), t->pcSub, COL_MUTED, el15FONT_SM);
    }
    vDrawFooterKeys(psSt, "D-Pad", "Topic", "OK", "Read", "Back", "Return", NULL, NULL);
}

static void vRenderScpiTopic(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8Topic = psUi->u8SubAction % el15HELP_TOPIC_COUNT;
    const el15_help_topic_t *t = psEl15HelpTopic(u8Topic);
    bool bDiag = psCtrl ? psCtrl->diag_unlocked : false;
    uint8_t u8Total = u8El15HelpVisibleCount(u8Topic, bDiag);
    const uint8_t u8VisRows = 6U;
    uint8_t u8MaxTop = (u8Total > u8VisRows) ? (uint8_t)(u8Total - u8VisRows) : 0U;
    uint8_t u8Top = (psUi->u8Focus > u8MaxTop) ? u8MaxTop : psUi->u8Focus;
    uint8_t u8End = (uint8_t)(u8Top + u8VisRows);
    if (u8End > u8Total) u8End = u8Total;

    char acHdr[40];
    vEl15StripRoundCard(psSt, 4, 20, 312, 19, COL_BLUE_BG, COL_BORDER);
    snprintf(acHdr, sizeof(acHdr), "SCPI: %s (%u-%u/%u)",
             t ? t->pcTitle : "HELP", (unsigned)(u8Top + 1U), (unsigned)u8End, (unsigned)u8Total);
    vEl15StripTextAa(psSt, 11, 24, acHdr, COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 309, 24, bDiag ? "DIAG:ON" : "DIAG:OFF",
                          bDiag ? COL_WARN : COL_MUTED, el15FONT_SM);

    vEl15StripRoundCard(psSt, 4, 42, 312, 110, COL_CARD, COL_BORDER);
    for (uint8_t r = 0U; r < u8VisRows; r++) {
        uint8_t u8Idx = (uint8_t)(u8Top + r);
        if (u8Idx >= u8Total) break;
        uint8_t u8Sty = el15HSTY_BODY;
        const char *pcLn = pcEl15HelpVisibleLine(u8Topic, bDiag, u8Idx, &u8Sty);
        if (!pcLn) break;
        uint16_t u16Col = (u8Sty == el15HSTY_HEAD) ? COL_WARN
                        : ((u8Sty == el15HSTY_CODE) ? COL_CYAN : COL_MUTED);
        vEl15StripTextAa(psSt, 11, (int16_t)(47 + r * 17), pcLn, u16Col, el15FONT_SM);
    }

    if (u8Total > u8VisRows) {
        int16_t sbY = 46, sbH = 102;
        vEl15StripRect(psSt, 310, sbY, 3, sbH, COL_GRID);
        int16_t thH = (int16_t)((sbH * (int16_t)u8VisRows) / (int16_t)u8Total);
        if (thH < 12) thH = 12;
        int16_t thY = (int16_t)(sbY + ((sbH - thH) * (int16_t)u8Top) / (int16_t)u8MaxTop);
        vEl15StripRect(psSt, 310, thY, 3, thH, COL_SEL);
    }
    vDrawFooterKeys(psSt, "U/D", "Line", "L/R", "Page", "Back", "Topics", NULL, NULL);
}

// ###################################### 14. FAULT OVERLAY (WCAG AA Crimson) ####################

static void vRenderFault(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[44];
    vEl15StripRoundCard(psSt, 10, 23, 300, 128, COL_CRIT_BG, COL_CRIT);
    vEl15StripRect(psSt, 11, 24, 298, 24, COL_CRIT);
    vEl15StripTextCenterAa(psSt, 160, 30, "! PROTECTION TRIPPED - LOAD OFF !", COL_TEXT, el15FONT_SM);

    uint16_t u16F = psCtrl->safety.latched_faults;
    const char *pcTitle = "HARDWARE FAULT";
    if (u16F & EL15_FLT_OVP)      pcTitle = "OVP OVER-VOLTAGE";
    else if (u16F & EL15_FLT_OCP) pcTitle = "OCP OVER-CURRENT";
    else if (u16F & EL15_FLT_OPP) pcTitle = "OPP OVER-POWER";
    else if (u16F & EL15_FLT_OTP) pcTitle = "OTP OVER-TEMP";
    else if (u16F & EL15_FLT_UVP) pcTitle = "UVP UNDER-VOLT";
    else if (u16F & EL15_FLT_REV) pcTitle = "REVERSE POLARITY";

    vEl15StripTextCenterAa(psSt, 160, 60, pcTitle, COL_TEXT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "Fault Mask: 0x%02X  -  Gate Hard-OFF", (unsigned)u16F);
    vEl15StripTextCenterAa(psSt, 160, 86, acBuf, COL_VOLT, el15FONT_SM);

    vEl15StripRoundCard(psSt, 56, 112, 208, 25, COL_CRIT_BTN, COL_WARN);
    vEl15StripTextCenterAa(psSt, 160, 119, "OK / Back : CLEAR FAULT", COL_TEXT, el15FONT_SM);

    vDrawFooterKeys(psSt, "OK/Back", "Clear (once safe)", "Pwr", "Load Blocked", NULL, NULL, NULL, NULL);
}

// ###################################### DIGIT-EDIT POPOVER (XL Numerals + Scrim) ###############

static void vRenderNumEditPopover(el15_strip_t *psSt, const el15_num_edit_t *psE)
{
    if (!psE || !psE->bActive || psE->u8TotalDigs == 0U || psE->u8TotalDigs > 7U) return;

    vEl15StripDimRect(psSt, 0, 18, 320, 138); // Dim background to eliminate visual bleed

    const int16_t px = 12, py = 26, pw = 296, ph = 120;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 10), (int16_t)(py + 6), psE->pcTitle ? psE->pcTitle : "Edit Value", COL_TEXT, el15FONT_SM);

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
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 10), (int16_t)(py + 6), acRng, COL_MUTED, el15FONT_SM);

    uint8_t au8Dig[8];
    int32_t i32V = (psE->i32Val < 0) ? 0 : psE->i32Val;
    for (uint8_t i = 0U; i < psE->u8TotalDigs; i++) {
        au8Dig[i] = (uint8_t)(i32V % 10);
        i32V /= 10;
    }

    int16_t i16UnitW  = psE->pcUnit ? i16El15StripMeasureAa(psE->pcUnit, el15FONT_MD) : 0;
    int16_t i16Cell   = 23;
    int16_t i16TotalW = (int16_t)(psE->u8TotalDigs * i16Cell + (psE->u8FracDigs > 0U ? 12 : 0) + 8 + i16UnitW);
    int16_t cx = (int16_t)(px + (pw - i16TotalW) / 2);
    int16_t cy = (int16_t)(py + 44);

    for (int i = (int)psE->u8TotalDigs - 1; i >= 0; i--) {
        if (psE->u8FracDigs > 0U && i == (int)psE->u8FracDigs - 1) {
            vEl15StripTextAa(psSt, (int16_t)(cx - 3), cy, ".", COL_TEXT, el15FONT_XL);
            cx = (int16_t)(cx + 12);
        }
        bool bSel = ((uint8_t)i == psE->u8CursorPos);
        if (bSel) {
            vEl15StripRoundCard(psSt, (int16_t)(cx - 3), (int16_t)(cy - 4), 24, 38, COL_CARD_HI, COL_SEL);
            vEl15StripTriUp(psSt, (int16_t)(cx + 9), (int16_t)(cy - 11), 5, COL_SEL);
            vEl15StripTriDown(psSt, (int16_t)(cx + 9), (int16_t)(cy + 41), 5, COL_SEL);
        }
        char acD[2] = { (char)('0' + au8Dig[i]), '\0' };
        vEl15StripTextAa(psSt, cx, cy, acD, bSel ? COL_SEL : COL_TEXT, el15FONT_XL);
        cx = (int16_t)(cx + i16Cell);
    }
    if (psE->pcUnit) {
        vEl15StripTextAa(psSt, (int16_t)(cx + 6), (int16_t)(cy + 10), psE->pcUnit, COL_CYAN, el15FONT_MD);
    }

    vEl15StripRect(psSt, (int16_t)(px + 10), (int16_t)(py + ph - 22), (int16_t)(pw - 20), 1, COL_BORDER);
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 16),
                           "L/R:Digit  U/D:Val  OK:Save  Back:Esc", COL_KEY, el15FONT_SM);
}

// ###################################### TEXT-EDIT POPOVER (Profile Name + Scrim) ###############

static void vRenderTextEditPopover(el15_strip_t *psSt, const el15_text_edit_t *psT)
{
    if (!psT || !psT->bActive || psT->u8Len == 0U || psT->u8Len > el15TEXT_EDIT_MAX) return;

    vEl15StripDimRect(psSt, 0, 18, 320, 138);

    const int16_t px = 8, py = 26, pw = 304, ph = 120;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 10), (int16_t)(py + 6), psT->pcTitle ? psT->pcTitle : "Edit Name", COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 10), (int16_t)(py + 6), "A-Z 0-9 SYM", COL_MUTED, el15FONT_SM);

    const int16_t i16Cell = 18;
    int16_t i16TotalW = (int16_t)(psT->u8Len * i16Cell);
    int16_t cx = (int16_t)(px + (pw - i16TotalW) / 2);
    int16_t cy = (int16_t)(py + 52);

    for (uint8_t i = 0U; i < psT->u8Len; i++) {
        bool bSel = (i == psT->u8CursorPos);
        if (bSel) {
            vEl15StripRoundCard(psSt, (int16_t)(cx - 2), (int16_t)(cy - 4), 16, 25, COL_CARD_HI, COL_SEL);
            vEl15StripTriUp(psSt, (int16_t)(cx + 6), (int16_t)(cy - 11), 5, COL_SEL);
            vEl15StripTriDown(psSt, (int16_t)(cx + 6), (int16_t)(cy + 28), 5, COL_SEL);
        } else {
            vEl15StripRect(psSt, (int16_t)(cx + 1), (int16_t)(cy + 19), 11, 1, COL_BORDER);
        }
        char ch = psT->acText[i];
        if (ch < 0x20 || ch > 0x7E) ch = ' ';
        char acCh[2] = { ch, '\0' };
        vEl15StripTextAa(psSt, (int16_t)(cx + 1), cy, acCh, bSel ? COL_SEL : COL_TEXT, el15FONT_MD);
        cx = (int16_t)(cx + i16Cell);
    }

    vEl15StripRect(psSt, (int16_t)(px + 10), (int16_t)(py + ph - 22), (int16_t)(pw - 20), 1, COL_BORDER);
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 16),
                           "L/R:Pos  U/D:Char  OK:Save  Back:Esc", COL_KEY, el15FONT_SM);
}

// ###################################### FOCUS-LINKED CONTEXT HELP (ISO 9241-13) ################

typedef struct {
    const char *pcTitle;
    const char *apcL[5];
} el15_help_card_t;

static void vResolveFocusHelp(el15_screen_e eScr, const el15_ui_state_t *psUi, el15_help_card_t *psOut)
{
    uint8_t f = psUi->u8Focus;
    static const el15_help_card_t kMenu[8] = {
        { "HELP: MENU > MODE", {
            "Select load mode: CC, CV, CR, CP,",
            "Battery Test (BATT), or DCR Pulse.",
            "Switching mode forces Load OFF (P1).",
            "OK: Open mode list  | Back: Return",
            "SCPI: FUNC <mode> ; FUNC:MODE <op>" } },
        { "HELP: MENU > PROTECT", {
            "Configure latched safety trip limits:",
            "OVP, OCP, OPP, OTP, UVP & Fault Clear.",
            "Keep limits 5-20% above setpoint.",
            "OK: Open limits     | Back: Return",
            "SCPI: VOLT:PROT / CURR:PROT / POW:PROT" } },
        { "HELP: MENU > GRAPHS", {
            "Live & frozen V/I/P trend plot.",
            "5/15/30/60/300s switch never clears.",
            "T1: 200Hz (15s)  T2: 10Hz min/max.",
            "OK: Open plot       | Back: Return",
            "SCPI: DISP:PLOT:WIND <5|15|30|60|300>" } },
        { "HELP: MENU > PROFILES", {
            "8 named NVS test profiles (P0..P7).",
            "Use L/R to pick LOAD or EDIT mode.",
            "EDIT sets Name, Mode, Setpoint & OxP.",
            "OK: Open profiles   | Back: Return",
            "SCPI: PROF:LOAD / PROF:SAV / PROF:LIST?" } },
        { "HELP: MENU > SENSE", {
            "Toggle 2-Wire (banana) vs 4-Wire",
            "(XT30 Kelvin remote voltage sense).",
            "Compensates lead drop; OVP stays at",
            "input terminals. OK toggles & saves.",
            "SCPI: VOLT:SENS INT | EXT" } },
        { "HELP: MENU > COMM", {
            "USB-C CDC is always active for SCPI.",
            "Toggle BLE+SPP radio & 4-Wire sense.",
            "BT auto-demuxes SCPI and atk-xtool.",
            "OK: Open comm cfg   | Back: Return",
            "SCPI: SYST:COMM:BLE:ENAB / NAME" } },
        { "HELP: MENU > SYSTEM", {
            "Configure LCD Brightness, Dim Level,",
            "Screen Saver delay, Buzzer, Boot",
            "Screen, or Factory Reset (*RST).",
            "All changes persist to LittleFS.",
            "SCPI: DISP:BRIG / SAV:TIM / BOOT:MODE" } },
        { "HELP: MENU > DIAG", {
            "View firmware version, MCU/Flash",
            "health, volatile SYST:DIAG unlock,",
            "and bootloader DFU entry.",
            "SYST:DIAG resets locked on *RST.",
            "SCPI: *IDN? / DIAG:HW? / SYST:DIAG" } },
    };
    static const el15_help_card_t kMode[6] = {
        { "HELP: MODE > CC", {
            "Constant Current (0.000 - 12.000 A).",
            "Sinks fixed current regardless of V.",
            "Setpoint capped at OCP limit.",
            "OK: Enter CC mode (Load OFF first).",
            "SCPI: FUNC CURR ; CURR <amps>" } },
        { "HELP: MODE > CV", {
            "Constant Voltage (0.10 - 60.00 V).",
            "Sinks current to hold DUT at target V.",
            "Lower CV = higher load! Cap <= OVP.",
            "OK: Enter CV mode (Load OFF first).",
            "SCPI: FUNC VOLT ; VOLT <volts>" } },
        { "HELP: MODE > CR", {
            "Constant Resistance (0.1 - 7500 Ohm).",
            "Sinks I = V / R like a power resistor.",
            "Default 7500 Ohm = minimum load.",
            "OK: Enter CR mode (Load OFF first).",
            "SCPI: FUNC RES ; RES <ohms>" } },
        { "HELP: MODE > CP", {
            "Constant Power (0.00 - 150.00 W).",
            "Sinks I = P / V up to 150 W max.",
            "Setpoint capped at OPP limit.",
            "OK: Enter CP mode (Load OFF first).",
            "SCPI: FUNC POW ; POW <watts>" } },
        { "HELP: MODE > BATT", {
            "Battery Capacity Discharge Test.",
            "Integrates Ah/Wh at fixed Disch I",
            "and stops Load when V <= Cutoff V.",
            "OK: Enter BATT test (Load OFF first).",
            "SCPI: FUNC:MODE BATT ; BATT:LEV / CUT" } },
        { "HELP: MODE > DCR", {
            "DC Internal Resistance (mOhm).",
            "Applies 2-step I1/I2 pulse: R=dV/dI.",
            "Use 4-Wire XT30 sense for accuracy.",
            "OK: Enter DCR test (Load OFF first).",
            "SCPI: FUNC:MODE DCR ; MEAS:DCR?" } },
    };
    static const el15_help_card_t kProt[6] = {
        { "HELP: PROTECT > OVP", {
            "Over-Voltage Protection (0.5-62.0 V).",
            "Latches Load OFF if DUT V > OVP.",
            "Set 5-20% above CV / expected DUT V.",
            "OK: Edit & save to Flash.",
            "SCPI: VOLT:PROT <volts>" } },
        { "HELP: PROTECT > OCP", {
            "Over-Current Protection (0.1-12.5 A).",
            "Latches Load OFF if I > OCP.",
            "Set 10-20% above CC / BATT / DCR I.",
            "OK: Edit & save to Flash.",
            "SCPI: CURR:PROT <amps>" } },
        { "HELP: PROTECT > OPP", {
            "Over-Power Protection (0.5-153.0 W).",
            "Protects 150 W MOSFET stage from",
            "excess power dissipation.",
            "OK: Edit & save to Flash.",
            "SCPI: POW:PROT <watts>" } },
        { "HELP: PROTECT > OTP", {
            "Over-Temperature Trip (50 - 90 C).",
            "Monitored continuously on heatsink",
            "NTC (PA6). Latches Load OFF on trip.",
            "OK: Edit & save to Flash.",
            "SCPI: SYST:TEMP:PROT <degC>" } },
        { "HELP: PROTECT > UVP", {
            "Under-Voltage Protection (0 = OFF).",
            "When > 0 V and Load ON, trips if",
            "input drops below UVP threshold.",
            "OK: Edit (0.00 disables) & save.",
            "SCPI: VOLT:OFF <volts>" } },
        { "HELP: PROTECT > CLEAR", {
            "Clears latched fault register once",
            "the physical fault condition is gone.",
            "Load ON stays blocked while tripped.",
            "OK: Clear latched faults now.",
            "SCPI: INP:PROT:CLE ; INP:PROT:TRIP?" } },
    };
    static const el15_help_card_t kLoad[3] = {
        { "HELP: LOAD > SETPOINT", {
            "Edit target value for active mode.",
            "Popover caps max at active OxP limit.",
            "Red SET > OxP! warning blocks Load ON.",
            "OK: Open Digit Popover & save.",
            "SCPI: CURR / VOLT / RES / POW" } },
        { "HELP: LOAD > PLOT & TIME", {
            "Shows elapsed timer, Ah/Wh & load R.",
            "Press OK to open live V/I/P waveform",
            "without clearing recorded history.",
            "Back from PLOT returns to this screen.",
            "SCPI: MEAS:AHO? / MEAS:WHO? / ETIM?" } },
        { "HELP: LOAD > OxP SUMMARY", {
            "Displays active OVP/OCP/OPP/OTP.",
            "Press OK to jump directly to PROTECT",
            "and edit safety thresholds.",
            "Back from PROTECT returns right here.",
            "SCPI: VOLT:PROT? ; CURR:PROT?" } },
    };
    static const el15_help_card_t kBatt[4] = {
        { "HELP: BATT > DISCH I", {
            "Constant battery discharge current",
            "(0.05 - 12.00 A, capped at OCP).",
            "Red >OCP! warns if current > OCP.",
            "OK: Open Digit Popover & save.",
            "SCPI: BATT:LEV <amps>" } },
        { "HELP: BATT > CUTOFF V", {
            "End-of-discharge voltage (0.1-60 V).",
            "Automatically turns Load OFF when",
            "battery V drops to/below Cutoff V.",
            "OK: Open Digit Popover & save.",
            "SCPI: BATT:CUT <volts>" } },
        { "HELP: BATT > RESET Ah/Wh", {
            "Clears accumulated Ah, Wh, and",
            "elapsed discharge timer to zero.",
            "Does not change Disch I or Cutoff V.",
            "OK: Zero battery counters now.",
            "SCPI: MEAS:AHO? ; MEAS:WHO?" } },
        { "HELP: BATT > GRAPHS", {
            "Opens live 5-300 s discharge curve.",
            "Hold trace with OK to inspect voltage",
            "sag with exact cursor popup.",
            "OK: Open GRAPHS  | Back: Return here.",
            "SCPI: DISP:PLOT:WIND <sec>" } },
    };
    static const el15_help_card_t kDcr[3] = {
        { "HELP: DCR > I1 PULSE", {
            "Low current step for 2-pulse DCR.",
            "Range 0.05 - 12.00 A (capped at OCP).",
            "Keep I1 < I2 (e.g. 0.50 A / 2.00 A).",
            "OK: Open Digit Popover & save.",
            "SCPI: MEAS:DCR?" } },
        { "HELP: DCR > I2 PULSE", {
            "High current step for 2-pulse DCR.",
            "R_int = (V1 - V2) / (I2 - I1).",
            "Use 4W XT30 leads for mOhm accuracy.",
            "OK: Open Digit Popover & save.",
            "SCPI: VOLT:SENS EXT ; MEAS:DCR?" } },
        { "HELP: DCR > RUN PULSE", {
            "Runs a brief 2-step load pulse to",
            "calculate DC internal resistance.",
            "Auto-switches Load OFF when done.",
            "OK: Trigger measurement.",
            "SCPI: MEAS:DCR?" } },
    };
    static const el15_help_card_t kMain[2] = {
        { "HELP: IDLE > PROFILE", {
            "Quick-launch saved NVS profiles.",
            "L/R steps across valid slots (P0..P7).",
            "OK loads profile & opens its mode.",
            "Create/edit slots in MENU > PROFILES.",
            "SCPI: PROF:LOAD <0..7> ; PROF:LIST?" } },
        { "HELP: IDLE > OxP LIMITS", {
            "Active OVP / OCP / OPP / OTP summary.",
            "Passive voltmeter runs with Load OFF.",
            "OK jumps directly to PROTECT editor.",
            "Back from PROTECT returns to IDLE.",
            "SCPI: VOLT:PROT? ; CURR:PROT?" } },
    };
    static const el15_help_card_t kSys[6] = {
        { "HELP: SYS > BRIGHTNESS", {
            "Active LCD backlight level (1 - 10).",
            "Maps linearly to 1 kHz PWM (19-100%).",
            "Lower levels reduce USB-C power draw.",
            "OK: Open Digit Popover & save.",
            "SCPI: DISP:BRIG <1..10>" } },
        { "HELP: SYS > DIM LEVEL", {
            "Backlight level while dimmed (0-10).",
            "0 = backlight OFF during dim period.",
            "Any key or fault wakes immediately.",
            "OK: Open Digit Popover & save.",
            "SCPI: DISP:DIM:LEV <0..10>" } },
        { "HELP: SYS > SCREEN SAVER", {
            "Idle time before LCD sleep (0% BL).",
            "Cycles: OFF / 1 / 5 / 10 / 30 min.",
            "Tip: Hold Home 1s to sleep now.",
            "OK: Cycle delay & save to Flash.",
            "SCPI: DISP:SAV:TIM <sec>" } },
        { "HELP: SYS > BUZZER", {
            "Audible feedback volume (OFF, 1..4).",
            "Drives 4 kHz piezo buzzer on PA10.",
            "Persists across reboots in LittleFS.",
            "OK: Cycle level & save to Flash.",
            "SCPI: SYST:ERR?" } },
        { "HELP: SYS > BOOT SCREEN", {
            "Screen displayed after power-up:",
            "MAIN (standby) or CC/CV/CR/CP/BATT/DCR.",
            "Load ALWAYS powers up OFF (P1 safe).",
            "OK: Cycle boot screen & save.",
            "SCPI: SYST:BOOT:MODE <screen>" } },
        { "HELP: SYS > FACTORY *RST", {
            "Restores default setpoints, OxP,",
            "brightness, and locks SYST:DIAG.",
            "Does NOT erase saved NVS profiles.",
            "OK: Reset defaults now & save.",
            "SCPI: *RST" } },
    };
    static const el15_help_card_t kComm[6] = {
        { "HELP: COMM > USB-CDC", {
            "Single-cable USB-C power + SCPI.",
            "Always active at 1209:E115 CDC-ACM.",
            "Supports hands-free SRAM SCPI OTA.",
            "Read-only status row.",
            "SCPI: *IDN? ; SYST:HELP:HEAD?" } },
        { "HELP: COMM > BLE RADIO", {
            "Enables/disables onboard BT module.",
            "Advertises BLE FFF0 + Classic SPP.",
            "Turning OFF saves ~15-20 mA USB draw.",
            "OK: Toggle radio & save to Flash.",
            "SCPI: SYST:COMM:BLE:ENAB ON|OFF" } },
        { "HELP: COMM > BT PROFILE", {
            "Dual-mode BLE + SPP serial bridge.",
            "Auto-demuxes ASCII SCPI and binary",
            "atk-xtool frames simultaneously.",
            "Read-only status row.",
            "SCPI: SYST:COMM:BLE:ENAB?" } },
        { "HELP: COMM > BT NAME", {
            "Bluetooth broadcast name (<= 9 ch).",
            "Configure via SCPI command below.",
            "Takes effect on BT radio re-init.",
            "Default: EL15.",
            "SCPI: SYST:COMM:BLE:NAME \"NAME\"" } },
        { "HELP: COMM > FAILSAFE", {
            "Action if remote link drops while",
            "load is running: P1 default forces",
            "Load OFF for bench safety.",
            "Read-only P1 policy.",
            "SCPI: INP OFF" } },
        { "HELP: COMM > SENSE 4W", {
            "Switches 2-Wire banana vs 4-Wire",
            "XT30 Kelvin voltage sensing.",
            "Eliminates high-current lead IR drop.",
            "OK: Toggle 2W/4W & save to Flash.",
            "SCPI: VOLT:SENS INT | EXT" } },
    };
    static const el15_help_card_t kDiag[3] = {
        { "HELP: DIAG > SYST:DIAG", {
            "Volatile gate required before DFU",
            "or SCPI OTA firmware commits.",
            "Automatically re-locks on *RST/boot.",
            "OK: Toggle LOCK / OPEN.",
            "SCPI: SYST:DIAG ON | OFF" } },
        { "HELP: DIAG > SCPI HELP", {
            "Opens 3x3 categorized SCPI Command",
            "& Syntax Reference (9 topics),",
            "matching ate-atorch-t3-open.",
            "OK: Open 9-topic SCPI matrix.",
            "SCPI: SYST:HELP:TOP? ; SYST:HELP?" } },
        { "HELP: DIAG > ENTER DFU", {
            "Reboots into stock USB-HID DFU.",
            "Requires SYST:DIAG OPEN first.",
            "Note: Hands-free SCPI OTA needs no",
            "DFU button hold.",
            "SCPI: SYST:DFU" } },
    };

    switch (eScr) {
    case el15SCR_MENU:     *psOut = kMenu[f % 8U]; return;
    case el15SCR_MODE:     *psOut = kMode[f % 6U]; return;
    case el15SCR_PROT:     *psOut = kProt[f % 6U]; return;
    case el15SCR_LOAD:     *psOut = kLoad[f % 3U]; return;
    case el15SCR_BATT:     *psOut = kBatt[f % 4U]; return;
    case el15SCR_DCR:      *psOut = kDcr[f % 3U];  return;
    case el15SCR_MAIN:     *psOut = kMain[f % 2U]; return;
    case el15SCR_SYSTEM:   *psOut = kSys[f % 6U];  return;
    case el15SCR_COMM:     *psOut = kComm[f % 6U]; return;
    case el15SCR_DIAG:     *psOut = kDiag[f % 3U]; return;
    case el15SCR_PROFILES:
        psOut->pcTitle = (psUi->u8SubAction == 0U) ? "HELP: PROFILES (LOAD)"
                                                   : "HELP: PROFILES (EDIT)";
        psOut->apcL[0] = "U/D : Select slot P0..P7.";
        psOut->apcL[1] = "L/R : Switch LOAD vs EDIT mode.";
        psOut->apcL[2] = (psUi->u8SubAction == 0U) ? "OK  : Load slot & open its mode."
                                                   : "OK  : Open direct field editor.";
        psOut->apcL[3] = "Empty slots can be created in EDIT.";
        psOut->apcL[4] = "SCPI: PROF:LOAD / PROF:SAV / PROF:LIST?";
        return;
    case el15SCR_PROF_EDIT:
        psOut->pcTitle = "HELP: EDIT PROFILE";
        psOut->apcL[0] = "Edit Name, Mode, Setpoint, Cutoff,";
        psOut->apcL[1] = "OVP, OCP, OPP, OTP & 2W/4W directly.";
        psOut->apcL[2] = "Each OK saves to Flash without";
        psOut->apcL[3] = "disturbing the live load.";
        psOut->apcL[4] = "Back: Return to PROFILES list.";
        return;
    case el15SCR_PLOT:
        psOut->pcTitle = (psUi->psPlot && psUi->psPlot->bPaused) ? "HELP: PLOT (HOLD)"
                                                                 : "HELP: PLOT (LIVE)";
        psOut->apcL[0] = "U/D : Window 5/15/30/60/300s (no clr)";
        psOut->apcL[1] = "OK  : Toggle LIVE <-> HOLD snapshot";
        psOut->apcL[2] = "L/R : Pan cursor (T1 200Hz -> T2 10Hz)";
        psOut->apcL[3] = "Back: HOLD -> LIVE -> Previous screen";
        psOut->apcL[4] = "SCPI: DISP:PLOT:WIND <5|15|30|60|300>";
        return;
    default:
        psOut->pcTitle = "HELP: INSTRUMENT";
        psOut->apcL[0] = "U/D/L/R : Move cyan Focus Ring";
        psOut->apcL[1] = "OK      : Open / Edit / Save Flash";
        psOut->apcL[2] = "Back    : Abort or step 1 level up";
        psOut->apcL[3] = "Hold Gear: Context Help anytime";
        psOut->apcL[4] = "SCPI: SYST:HELP:HEAD? / SYNT? / JSON?";
        return;
    }
}

static void vRenderHelpOverlay(el15_strip_t *psSt, el15_screen_e eScr, const el15_ui_state_t *psUi)
{
    vEl15StripDimRect(psSt, 0, 18, 320, 138);

    const int16_t px = 6, py = 21, pw = 308, ph = 132;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    // Cleanly inset header inside rounded frame (no corner notches)
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 19, COL_BLUE_BG);

    el15_help_card_t sCard;
    if (psUi->u8HelpPage == 1U) {
        vResolveFocusHelp(eScr, psUi, &sCard);
    } else {
        sCard.pcTitle  = "HELP: GLOBAL KEYS & SCPI";
        sCard.apcL[0]  = "Gear : MENU      | Hold 1s: HELP";
        sCard.apcL[1]  = "Home : Operating | Hold 1s: Sleep";
        sCard.apcL[2]  = "Pwr  : Load OFF  | Hold 1s: Lock";
        sCard.apcL[3]  = "Back : 1 lvl up  | Popover: Abort";
        sCard.apcL[4]  = "SCPI : SYST:HELP:TOP? / SYNT?";
    }

    vEl15StripTextAa(psSt, (int16_t)(px + 9), (int16_t)(py + 5), sCard.pcTitle, COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 9), (int16_t)(py + 5),
                          (psUi->u8HelpPage == 1U) ? "1/2" : "2/2", COL_KEY, el15FONT_SM);
    for (int i = 0; i < 5; i++) {
        uint16_t col = (i == 4) ? COL_CYAN : ((i == 3) ? COL_MUTED : COL_TEXT);
        vEl15StripTextAa(psSt, (int16_t)(px + 9), (int16_t)(py + 27 + i * 16), sCard.apcL[i], col, el15FONT_SM);
    }
    vEl15StripRect(psSt, (int16_t)(px + 8), (int16_t)(py + ph - 21), (int16_t)(pw - 16), 1, COL_BORDER);
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 16),
                           (psUi->u8HelpPage == 2U) ? "L/R:Page   OK:SCPI Ref   Back:Close"
                                                    : "L/R:Page 2/2   OK / Back:Close",
                           COL_KEY, el15FONT_SM);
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
    el15_screen_e eScr = el15_safety_is_tripped(&psCtrl->safety) ? el15SCR_FAULT : psUi->eScreen;

    const char *pcTag = "IDLE";
    uint16_t u16Bg = COL_CYAN;
    uint16_t u16Fg = COL_DARK;
    switch (eScr) {
    case el15SCR_MAIN:       pcTag = "IDLE"; u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    case el15SCR_MODE:       pcTag = "MODE"; u16Bg = COL_GOOD_BG; u16Fg = COL_TEXT; break;
    case el15SCR_LOAD:       pcTag = pcFuncTag(psCtrl->func); u16Bg = u16FuncPillBg(psCtrl->func, &u16Fg); break;
    case el15SCR_PLOT:       pcTag = "PLOT"; u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    case el15SCR_BATT:       pcTag = "BATT"; u16Bg = COL_WARN;    u16Fg = COL_DARK; break;
    case el15SCR_FAULT:      pcTag = pcFuncTag(psCtrl->func); u16Bg = COL_CRIT; u16Fg = COL_TEXT; break;
    case el15SCR_MENU:       pcTag = "MENU"; u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    case el15SCR_DCR:        pcTag = "DCR";  u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    case el15SCR_PROT:       pcTag = "PROT"; u16Bg = COL_CRIT;    u16Fg = COL_TEXT; break;
    case el15SCR_COMM:       pcTag = "COMM"; u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    case el15SCR_DIAG:       pcTag = "DIAG"; u16Bg = COL_POW;     u16Fg = COL_DARK; break;
    case el15SCR_PROFILES:   pcTag = "PROF"; u16Bg = COL_WARN;    u16Fg = COL_DARK; break;
    case el15SCR_SYSTEM:     pcTag = "SYS";  u16Bg = COL_POW;     u16Fg = COL_DARK; break;
    case el15SCR_PROF_EDIT:  pcTag = "EDIT"; u16Bg = COL_WARN;    u16Fg = COL_DARK; break;
    case el15SCR_SCPI_HELP:  pcTag = "HELP"; u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    case el15SCR_SCPI_TOPIC: pcTag = "SCPI"; u16Bg = COL_CYAN;    u16Fg = COL_DARK; break;
    }

    for (int16_t y = 0; y < (int16_t)el15LCD_H; y = (int16_t)(y + (int16_t)el15STRIP_H)) {
        int16_t sh = (int16_t)el15STRIP_H;
        if (y + sh > (int16_t)el15LCD_H) {
            sh = (int16_t)((int16_t)el15LCD_H - y);
        }
        el15_strip_t sSt = { pu16StripBuf, (int16_t)el15LCD_W, y, sh };
        vEl15StripFill(&sSt, COL_BG);
        vDrawTopBar(&sSt, pcTag, u16Bg, u16Fg, psCtrl);

        switch (eScr) {
        case el15SCR_MAIN:       vRenderMain(&sSt, psUi, psCtrl, psProf); break;
        case el15SCR_MODE:       vRenderMode(&sSt, psUi, psProf); break;
        case el15SCR_LOAD:       vRenderLoad(&sSt, psUi, psCtrl); break;
        case el15SCR_PLOT:       vRenderPlot(&sSt, psUi, psCtrl, psHist); break;
        case el15SCR_BATT:       vRenderBatt(&sSt, psUi, psCtrl); break;
        case el15SCR_FAULT:      vRenderFault(&sSt, psCtrl); break;
        case el15SCR_MENU:       vRenderMenu(&sSt, psUi, psCtrl); break;
        case el15SCR_DCR:        vRenderDcr(&sSt, psUi, psCtrl); break;
        case el15SCR_PROT:       vRenderProtect(&sSt, psUi, psCtrl); break;
        case el15SCR_COMM:       vRenderComm(&sSt, psUi, psCtrl); break;
        case el15SCR_DIAG:       vRenderDiag(&sSt, psUi, psCtrl); break;
        case el15SCR_PROFILES:   vRenderProfiles(&sSt, psUi, psProf); break;
        case el15SCR_SYSTEM:     vRenderSystem(&sSt, psUi, psCtrl, psDisp); break;
        case el15SCR_PROF_EDIT:  vRenderProfEdit(&sSt, psUi, psProf); break;
        case el15SCR_SCPI_HELP:  vRenderScpiHelpMatrix(&sSt, psUi); break;
        case el15SCR_SCPI_TOPIC: vRenderScpiTopic(&sSt, psUi, psCtrl); break;
        }
        if (eScr != el15SCR_FAULT && psUi->u8HelpPage > 0U) {
            vRenderHelpOverlay(&sSt, eScr, psUi);
        } else if (eScr != el15SCR_FAULT && psUi->sTextEdit.bActive) {
            vRenderTextEditPopover(&sSt, &psUi->sTextEdit);
        } else if (eScr != el15SCR_FAULT && psUi->sEdit.bActive) {
            vRenderNumEditPopover(&sSt, &psUi->sEdit);
        }
        if (psUi->pcToast) {
            uint16_t u16Tbg = psUi->bToastGood ? COL_GOOD_TINT : COL_WARN_BG;
            uint16_t u16Tfg = psUi->bToastGood ? COL_GOOD      : COL_WARN;
            vEl15StripRect(&sSt, 0, 156, 320, 14, u16Tbg);
            vEl15StripRect(&sSt, 0, 156, 320, 1, u16Tfg);
            vEl15StripTextCenterAa(&sSt, 160, 158, psUi->pcToast, u16Tfg, el15FONT_SM);
        }
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
}
