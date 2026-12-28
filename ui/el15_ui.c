// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap 16-screen strip UI renderer (320x170 RGB565)
// Borderless flat elevated-surface design with AvenirNext-DemiBold hollow-zero fonts,
// physical EL15 keycap icons (▲▼◀▶↩⚙⌂⏻), equal-height grid symmetry, and WCAG AA contrast.
#include "el15_ui.h"
#include "el15_config.h"
#include "el15_help.h"

#include <math.h>
#include <stdio.h>

// JD9853 IPS-calibrated borderless elevated-surface RGB565 palette
#define COL_BG        0x0842U // #070A0F deep obsidian canvas
#define COL_BAR       0x08A3U // #0E141D top/bottom chrome
#define COL_CARD      0x10E5U // #141E2B flat elevated card (no border needed)
#define COL_ZEBRA     0x10C4U // #101823 subtle alternate list row
#define COL_CARD_HI   0x1189U // #17304A focused surface lift
#define COL_BORDER    0x2188U // #223042 modal/axis hairline only
#define COL_SEL       0x3DFFU // #38BDF8 focus accent cyan
#define COL_KEY       0x7E9FU // #7DD3FC footer keycap highlight
#define COL_TEXT      0xFFDFU // #F8FAFC crisp high-contrast white
#define COL_FOOTER    0xCEBAU // #CBD5E1 bright slate for footer verbs
#define COL_MUTED     0x9557U // #96ABC0 secondary label slate
#define COL_DIM       0x4AEEU // #4D6075 quiet inactive indicator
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
#define COL_DARK      0x0041U // #05080C dark text on bright pills
#define COL_PLOT_BG   0x0021U // #05080D deep plot canvas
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
    vEl15StripTextCenterAa(psSt, (int16_t)(x + w / 2), (int16_t)(y + (h - 15) / 2), pcLabel, u16Fg, el15FONT_MD);
}

// Borderless elevated card when idle; crisp cyan outline + 3 px accent bar ONLY when focused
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
        vEl15StripRoundRect(psSt, x, y, w, h, COL_CARD);
    }
}

// Borderless zebra list row (x=4..315); active row gets elevated fill + 3 px cyan bar
static void vDrawListRow(el15_strip_t *psSt, int16_t y, int16_t h, uint8_t u8Idx, bool bSel)
{
    if (bSel) {
        vEl15StripRoundRect(psSt, 4, y, 312, h, COL_CARD_HI);
        vEl15StripRect(psSt, 4, (int16_t)(y + 1), 3, (int16_t)(h - 2), COL_SEL);
    } else {
        vEl15StripRect(psSt, 4, y, 312, h, (u8Idx & 1U) ? COL_ZEBRA : COL_CARD);
    }
}

// ANSI/ISA-101 quiet top bar (22 px, Md10x16 proportional): pills ONLY for Mode, ON, FLT, LCK, DG
static void vDrawTopBar(el15_strip_t *psSt, const char *pcMode, uint16_t u16ModeBg,
                        uint16_t u16ModeFg, const el15_ctrl_t *psCtrl)
{
    char acTmp[16];
    vEl15StripRect(psSt, 0, 0, 320, 22, COL_BAR);

    int16_t i16Mw = (int16_t)(i16El15StripMeasureAa(pcMode, el15FONT_MD) + 8);
    if (i16Mw < 30) i16Mw = 30;
    vDrawPill(psSt, 4, 2, i16Mw, 18, u16ModeBg, u16ModeFg, pcMode);

    int16_t i16Bx = (int16_t)(4 + i16Mw + 5);
    vEl15StripTextAa(psSt, i16Bx, 3, "USB", COL_CYAN, el15FONT_MD);
    i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa("USB", el15FONT_MD) + 5);
    vEl15StripTextAa(psSt, i16Bx, 3, "BLE", psCtrl->bt_enabled ? COL_CYAN : COL_DIM, el15FONT_MD);
    i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa("BLE", el15FONT_MD) + 5);
    const char *pcSense = psCtrl->remote_sense ? "4W" : "2W";
    vEl15StripTextAa(psSt, i16Bx, 3, pcSense, psCtrl->remote_sense ? COL_VOLT : COL_MUTED, el15FONT_MD);
    i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa(pcSense, el15FONT_MD) + 5);

    bool bFault = el15_safety_is_tripped(&psCtrl->safety);
    if (bFault) {
        vDrawPill(psSt, i16Bx, 2, 34, 18, COL_CRIT, COL_TEXT, "FLT");
        i16Bx = (int16_t)(i16Bx + 38);
    } else if (psCtrl->load_on) {
        vDrawPill(psSt, i16Bx, 2, 28, 18, COL_GOOD_BG, COL_TEXT, "ON");
        i16Bx = (int16_t)(i16Bx + 32);
    } else {
        vEl15StripTextAa(psSt, i16Bx, 3, "OFF", COL_DIM, el15FONT_MD);
        i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa("OFF", el15FONT_MD) + 5);
    }

    if (psCtrl->panel_locked) {
        vDrawPill(psSt, i16Bx, 2, 34, 18, COL_WARN_BG, COL_WARN, "LCK");
        i16Bx = (int16_t)(i16Bx + 38);
    }
    if (psCtrl->diag_unlocked) {
        vDrawPill(psSt, i16Bx, 2, 26, 18, COL_WARN, COL_DARK, "DG");
    }

    uint8_t u8Fan = psCtrl->meas.fan_speed;
    for (int16_t i = 0; i < 4; i++) {
        int16_t bh = (int16_t)(5 + i * 3);
        bool bLit = ((uint8_t)(i + 1) <= u8Fan);
        uint16_t col = bLit ? ((i < 2) ? COL_GOOD : COL_WARN) : COL_FAN_OFF;
        vEl15StripRect(psSt, (int16_t)(244 + i * 4), (int16_t)(18 - bh), 3, bh, col);
    }
    snprintf(acTmp, sizeof(acTmp), "%.1f°C", psCtrl->meas.temp_c);
    vEl15StripTextRightAa(psSt, 316, 3, acTmp, COL_TEXT, el15FONT_MD);
}

// Physical-symbol keycap footer (20 px, Md10x16 proportional, evenly spaced & centered)
static void vDrawFooterKeys(el15_strip_t *psSt,
                            const char *pcK0, const char *pcL0,
                            const char *pcK1, const char *pcL1,
                            const char *pcK2, const char *pcL2,
                            const char *pcK3, const char *pcL3)
{
    vEl15StripRect(psSt, 0, 150, 320, 20, COL_BAR);

    const char *apcK[4] = { pcK0, pcK1, pcK2, pcK3 };
    const char *apcL[4] = { pcL0, pcL1, pcL2, pcL3 };
    int16_t ai16Kw[4] = { 0, 0, 0, 0 };
    int16_t ai16Lw[4] = { 0, 0, 0, 0 };
    int16_t i16SumW = 0;
    int iCount = 0;
    for (int i = 0; i < 4; i++) {
        if (!apcK[i] || !apcK[i][0]) continue;
        ai16Kw[i] = i16El15StripMeasureAa(apcK[i], el15FONT_MD);
        ai16Lw[i] = (apcL[i] && apcL[i][0]) ? i16El15StripMeasureAa(apcL[i], el15FONT_MD) : 0;
        i16SumW = (int16_t)(i16SumW + ai16Kw[i] + (ai16Lw[i] > 0 ? (5 + ai16Lw[i]) : 0));
        iCount++;
    }
    int16_t i16Gap = 12;
    if (iCount > 1) {
        i16Gap = (int16_t)((308 - i16SumW) / (iCount - 1));
        if (i16Gap < 6)  i16Gap = 6;
        if (i16Gap > 52) i16Gap = 52;
    }
    int16_t i16Span = (int16_t)(i16SumW + (iCount > 1 ? i16Gap * (iCount - 1) : 0));
    int16_t x = (int16_t)((320 - i16Span) / 2);
    if (x < 4) x = 4;

    for (int i = 0; i < 4; i++) {
        if (!apcK[i] || !apcK[i][0]) continue;
        vEl15StripTextAa(psSt, x, 152, apcK[i], COL_KEY, el15FONT_MD);
        x = (int16_t)(x + ai16Kw[i] + 5);
        if (ai16Lw[i] > 0) {
            vEl15StripTextAa(psSt, x, 152, apcL[i], COL_FOOTER, el15FONT_MD);
            x = (int16_t)(x + ai16Lw[i] + i16Gap);
        }
    }
}

// ###################################### 1. MAIN / STANDBY ######################################

static void vRenderMain(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8F = psUi->u8Focus % 2U;

    // Borderless hero voltmeter card (y=23..80, 58 px)
    vEl15StripRoundRect(psSt, 4, 23, 312, 58, COL_CARD);
    vEl15StripRect(psSt, 4, 27, 3, 50, COL_VOLT);
    vEl15StripTextAa(psSt, 13, 26, "VOLTMETER", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.3f V", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 308, 45, acBuf, COL_VOLT, el15FONT_XL);

    // Focus 0: Persisted NVS Profile quick-launcher (y=84..114, 31 px)
    vDrawFocusCard(psSt, 4, 84, 312, 31, (u8F == 0U), false);
    uint8_t u8PIdx = psUi->u8SubAction % el15PROF_MAX;
    const el15_profile_t *psP = (psProf && psProf->asProf[u8PIdx].u8Valid)
                                    ? &psProf->asProf[u8PIdx]
                                    : (psProf ? psEl15ProfModeBanner(psProf, &u8PIdx) : NULL);
    vDrawPill(psSt, 12, 91, 42, 17, COL_CYAN, COL_DARK, "PROF");
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "◀ P%u: %.12s ▶", (unsigned)u8PIdx, psP->acName);
        vEl15StripTextAa(psSt, 60, 92, acBuf, COL_TEXT, el15FONT_MD);
        uint32_t u32A = psP->u32Set_mA / 1000U;
        uint32_t u32C = (psP->u32Set_mA % 1000U + 5U) / 10U;
        if (u32C >= 100U) { u32A++; u32C = 0U; }
        snprintf(acBuf, sizeof(acBuf), "%lu.%02luA", (unsigned long)u32A, (unsigned long)u32C);
        vEl15StripTextRightAa(psSt, 309, 92, acBuf, COL_GOOD, el15FONT_MD);
    } else {
        snprintf(acBuf, sizeof(acBuf), "◀ P%u: Empty ▶", (unsigned)u8PIdx);
        vEl15StripTextAa(psSt, 60, 92, acBuf, COL_MUTED, el15FONT_MD);
    }

    // Focus 1: Clean unit-only OxP limits (y=118..147, 30 px)
    vDrawFocusCard(psSt, 4, 118, 312, 30, (u8F == 1U), false);
    vEl15StripTextAa(psSt, 13, 125, "OxP", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 56, 125, acBuf, COL_VOLT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextAa(psSt, 116, 125, acBuf, COL_CYAN, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 192, 125, acBuf, COL_POW, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextRightAa(psSt, 308, 125, acBuf, COL_WARN, el15FONT_MD);

    if (u8F == 0U) {
        vDrawFooterKeys(psSt, "▲▼", "Focus", "◀▶", "Slot", "OK", "Load", "⚙", "Menu");
    } else {
        vDrawFooterKeys(psSt, "▲▼", "Focus", "OK", "OxP", "↩", "Mode", "⚙", "Menu");
    }
}

// ###################################### 2. HOME CC/CV/CR/CP (Symmetric 3x39 px Grid) ###########

static void vRenderLoad(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    // Equal-height 3-row grid: y = 23, 66, 109 (39 px tall each in BOTH columns!)
    // Left hero column: 164 px (x=4..167); Right control column: 144 px (x=172..315)
    const int16_t ay[3]       = { 23, 66, 109 };
    const char *const albl[3] = { "V", "I", "P" };
    const uint16_t acol[3]    = { COL_VOLT, COL_CYAN, COL_POW };
    const double aval[3]      = { psCtrl->meas.meas_v, psCtrl->meas.meas_i, psCtrl->meas.meas_p };
    const char *const au[3]   = { "V", "A", "W" };

    for (int i = 0; i < 3; i++) {
        vEl15StripRoundRect(psSt, 4, ay[i], 164, 39, COL_CARD);
        vEl15StripRect(psSt, 4, (int16_t)(ay[i] + 4), 3, 31, acol[i]);
        vEl15StripTextAa(psSt, 10, (int16_t)(ay[i] + 3), albl[i], COL_MUTED, el15FONT_MD);
        if (i == 1 && aval[i] < 10.0) {
            snprintf(acBuf, sizeof(acBuf), "%.4f%s", aval[i], au[i]);
        } else if (i == 2 && aval[i] >= 100.0) {
            snprintf(acBuf, sizeof(acBuf), "%.2f%s", aval[i], au[i]);
        } else {
            snprintf(acBuf, sizeof(acBuf), "%.3f%s", aval[i], au[i]);
        }
        vEl15StripTextRightAa(psSt, 163, (int16_t)(ay[i] + 5), acBuf, acol[i], el15FONT_XL);
    }

    // Row 1 Right (144x39): Compact "SET" + large Lg14x24 value
    const char *pcConf = NULL;
    bool bConf = bEl15CtrlHasLimitConflict(psCtrl, &pcConf);
    if (bConf) {
        vEl15StripRoundCard(psSt, 172, 23, 144, 39, COL_CRIT_BG, COL_CRIT);
        vEl15StripRect(psSt, 173, 24, 142, 16, COL_CRIT);
        vEl15StripTextCenterAa(psSt, 244, 24, pcConf ? pcConf : "! SET > OxP !", COL_TEXT, el15FONT_MD);
    } else {
        vDrawFocusCard(psSt, 172, 23, 144, 39, (u8F == 0U), false);
        vEl15StripTextAa(psSt, 178, 25, "SET", (u8F == 0U) ? COL_SEL : COL_MUTED, el15FONT_MD);
    }

    if (psCtrl->func == EL15_FUNC_CURR) {
        snprintf(acBuf, sizeof(acBuf), "%.3fA", psCtrl->curr_a);
    } else if (psCtrl->func == EL15_FUNC_VOLT) {
        snprintf(acBuf, sizeof(acBuf), "%.2fV", psCtrl->volt_v);
    } else if (psCtrl->func == EL15_FUNC_RES) {
        if (psCtrl->res_ohm >= 100.0)     snprintf(acBuf, sizeof(acBuf), "%.0fΩ", psCtrl->res_ohm);
        else if (psCtrl->res_ohm >= 10.0) snprintf(acBuf, sizeof(acBuf), "%.1fΩ", psCtrl->res_ohm);
        else                              snprintf(acBuf, sizeof(acBuf), "%.2fΩ", psCtrl->res_ohm);
    } else {
        snprintf(acBuf, sizeof(acBuf), "%.2fW", psCtrl->pow_w);
    }
    if (bConf) {
        vEl15StripTextRightAa(psSt, 310, 42, acBuf, COL_VOLT, el15FONT_MD);
    } else {
        vEl15StripTextRightAa(psSt, 311, 35, acBuf, COL_TEXT, el15FONT_LG);
    }

    // Row 2 Right (144x39): PLOT▶ + hollow-zero 00:00:00, Ah + R in Md10x16!
    vDrawFocusCard(psSt, 172, 66, 144, 39, (u8F == 1U), false);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextAa(psSt, 178, 68, "PLOT▶", (u8F == 1U) ? COL_SEL : COL_CYAN, el15FONT_MD);
    vEl15StripTextRightAa(psSt, 311, 68, acBuf, COL_TEXT, el15FONT_MD);

    snprintf(acBuf, sizeof(acBuf), "%.2fAh", psCtrl->meas.ah);
    vEl15StripTextAa(psSt, 178, 86, acBuf, COL_GOOD, el15FONT_MD);
    if (isfinite(psCtrl->meas.meas_r)) {
        snprintf(acBuf, sizeof(acBuf), "%.1fΩ", psCtrl->meas.meas_r);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- Ω");
    }
    vEl15StripTextRightAa(psSt, 311, 86, acBuf, COL_MUTED, el15FONT_MD);

    // Row 3 Right (144x39): Unit-only OxP limits in Md10x16
    vDrawFocusCard(psSt, 172, 109, 144, 39, (u8F == 2U), false);
    snprintf(acBuf, sizeof(acBuf), "%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 178, 111, acBuf, COL_VOLT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextRightAa(psSt, 311, 111, acBuf, COL_CYAN, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 178, 129, acBuf, COL_POW, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextRightAa(psSt, 311, 129, acBuf, COL_WARN, el15FONT_MD);

    const char *pcOkLbl = (u8F == 0U) ? "Edit" : ((u8F == 1U) ? "Plot" : "OxP");
    vDrawFooterKeys(psSt, "▲▼", "Focus", "OK", pcOkLbl, "↩", "Mode", "⏻", "Load");
}

// ###################################### 3. HOME BATT (Borderless Flat Cards) ###################

static void vRenderBatt(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 4U;

    vEl15StripRoundRect(psSt, 4, 23, 154, 47, COL_CARD);
    vEl15StripRect(psSt, 4, 27, 3, 39, COL_VOLT);
    vEl15StripTextAa(psSt, 12, 25, "VOLT", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 152, 42, acBuf, COL_VOLT, el15FONT_LG);

    vEl15StripRoundRect(psSt, 162, 23, 154, 47, COL_CARD);
    vEl15StripRect(psSt, 162, 27, 3, 39, COL_CYAN);
    vEl15StripTextAa(psSt, 170, 25, "CURR", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), (psCtrl->meas.meas_i < 10.0) ? "%.4fA" : "%.3fA", psCtrl->meas.meas_i);
    vEl15StripTextRightAa(psSt, 310, 42, acBuf, COL_CYAN, el15FONT_LG);

    vEl15StripRoundRect(psSt, 4, 73, 312, 23, COL_BAR);
    snprintf(acBuf, sizeof(acBuf), "%.3fAh", psCtrl->meas.ah);
    vEl15StripTextAa(psSt, 10, 77, acBuf, COL_GOOD, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2fWh", psCtrl->meas.wh);
    vEl15StripTextCenterAa(psSt, 160, 77, acBuf, COL_POW, el15FONT_MD);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextRightAa(psSt, 310, 77, acBuf, COL_TEXT, el15FONT_MD);

    bool bOcpConf = (psCtrl->batt_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 4, 99, 75, 49, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 41, 104, bOcpConf ? ">OCP!" : "DISCH",
                           bOcpConf ? COL_CRIT : ((u8F == 0U) ? COL_SEL : COL_MUTED), el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2fA", psCtrl->batt_a);
    vEl15StripTextCenterAa(psSt, 41, 125, acBuf, bOcpConf ? COL_CRIT : COL_CYAN, el15FONT_MD);

    bool bOvpConf = (psCtrl->batt_cutoff_v > psCtrl->safety.cfg.ovp_v + 1e-6);
    vDrawFocusCard(psSt, 83, 99, 75, 49, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 120, 104, bOvpConf ? ">OVP!" : "CUTOFF",
                           bOvpConf ? COL_CRIT : ((u8F == 1U) ? COL_SEL : COL_MUTED), el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2fV", psCtrl->batt_cutoff_v);
    vEl15StripTextCenterAa(psSt, 120, 125, acBuf, bOvpConf ? COL_CRIT : COL_VOLT, el15FONT_MD);

    vDrawFocusCard(psSt, 162, 99, 75, 49, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 199, 104, "Ah/Wh", (u8F == 2U) ? COL_SEL : COL_MUTED, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 199, 125, "RESET", COL_CRIT, el15FONT_MD);

    vDrawFocusCard(psSt, 241, 99, 75, 49, (u8F == 3U), true);
    vEl15StripTextCenterAa(psSt, 278, 104, "TREND", (u8F == 3U) ? COL_SEL : COL_MUTED, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 278, 125, "PLOT▶", COL_CYAN, el15FONT_MD);

    static const char *const apcOk[4] = { "Edit", "Cutoff", "Reset", "Plot" };
    vDrawFooterKeys(psSt, "◀▶", "Focus", "OK", apcOk[u8F], "↩", "Mode", "⏻", "Run");
}

// ###################################### 4. HOME DCR (Borderless Flat Cards) ####################

static void vRenderDcr(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    vEl15StripRoundRect(psSt, 4, 23, 312, 62, COL_CARD);
    vEl15StripRect(psSt, 4, 27, 3, 54, COL_CYAN);
    vEl15StripTextAa(psSt, 13, 26, "INTERNAL RESIST.", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "Voc %.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 309, 26, acBuf, COL_VOLT, el15FONT_MD);
    vEl15StripTextAa(psSt, 13, 64, "260ms 2-Pulse", COL_DIM, el15FONT_MD);
    if (isfinite(psCtrl->meas.dcr_ohm)) {
        snprintf(acBuf, sizeof(acBuf), "%.1f mΩ", psCtrl->meas.dcr_ohm * 1000.0);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- mΩ");
    }
    vEl15StripTextRightAa(psSt, 308, 49, acBuf, COL_TEXT, el15FONT_XL);

    bool bI1Conf = (psCtrl->dcr_i1_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 4, 89, 100, 59, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 54, 96, bI1Conf ? "I1 >OCP!" : "I1 LOW",
                           bI1Conf ? COL_CRIT : ((u8F == 0U) ? COL_SEL : COL_MUTED), el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->dcr_i1_a);
    vEl15StripTextCenterAa(psSt, 54, 121, acBuf, bI1Conf ? COL_CRIT : COL_CYAN, el15FONT_MD);

    bool bI2Conf = (psCtrl->dcr_i2_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 110, 89, 100, 59, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 160, 96, bI2Conf ? "I2 >OCP!" : "I2 HIGH",
                           bI2Conf ? COL_CRIT : ((u8F == 1U) ? COL_SEL : COL_MUTED), el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->dcr_i2_a);
    vEl15StripTextCenterAa(psSt, 160, 121, acBuf, bI2Conf ? COL_CRIT : COL_GOOD, el15FONT_MD);

    vDrawFocusCard(psSt, 216, 89, 100, 59, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 266, 96, "PULSE", (u8F == 2U) ? COL_SEL : COL_MUTED, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 266, 121, "RUN ▶", COL_WARN, el15FONT_MD);

    static const char *const apcOk[3] = { "Edit (I1)", "Edit (I2)", "Run Pulse" };
    vDrawFooterKeys(psSt, "◀▶", "Focus", "OK", apcOk[u8F], "↩", "Mode", NULL, NULL);
}

// ###################################### 5. MENU 2x4 GRID (Borderless Vector Tiles) #############

static void vDrawMenuIcon(el15_strip_t *psSt, uint8_t u8Idx, int16_t cx, int16_t y, uint16_t u16Col)
{
    switch (u8Idx) {
    case 0U: // MODE: lightning bolt
        vEl15StripLine(psSt, (int16_t)(cx + 2), y, (int16_t)(cx - 5), (int16_t)(y + 8), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 3), y, (int16_t)(cx - 4), (int16_t)(y + 8), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 8), 11, 2, u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 4), (int16_t)(y + 8), (int16_t)(cx - 2), (int16_t)(y + 16), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 5), (int16_t)(y + 8), (int16_t)(cx - 1), (int16_t)(y + 16), u16Col);
        break;
    case 1U: // PROTECT: shield
        vEl15StripLine(psSt, cx, y, (int16_t)(cx + 7), (int16_t)(y + 3), u16Col);
        vEl15StripLine(psSt, cx, y, (int16_t)(cx - 7), (int16_t)(y + 3), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 7), (int16_t)(y + 3), 2, 7, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 6), (int16_t)(y + 3), 2, 7, u16Col);
        vEl15StripLine(psSt, (int16_t)(cx - 7), (int16_t)(y + 10), cx, (int16_t)(y + 16), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 7), (int16_t)(y + 10), cx, (int16_t)(y + 16), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(y + 5), 3, 5, u16Col);
        break;
    case 2U: // GRAPHS: waveform pulse
        vEl15StripRect(psSt, (int16_t)(cx - 10), (int16_t)(y + 12), 5, 2, u16Col);
        vEl15StripLine(psSt, (int16_t)(cx - 5), (int16_t)(y + 12), (int16_t)(cx - 2), (int16_t)(y + 2), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx - 2), (int16_t)(y + 2),  (int16_t)(cx + 2), (int16_t)(y + 14), u16Col);
        vEl15StripLine(psSt, (int16_t)(cx + 2), (int16_t)(y + 14), (int16_t)(cx + 5), (int16_t)(y + 7), u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(y + 7), 6, 2, u16Col);
        break;
    case 3U: // PROFILES: stacked bars
        vEl15StripRect(psSt, (int16_t)(cx - 8), (int16_t)(y + 2), 16, 3, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 8), (int16_t)(y + 7), 16, 3, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 8), (int16_t)(y + 12), 11, 3, u16Col);
        break;
    case 4U: // SENSE: 4W Kelvin terminals
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 2), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(y + 2), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 3), 10, 2, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 11), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(y + 11), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 12), 10, 2, u16Col);
        break;
    case 5U: // COMM: wireless bars
        vEl15StripRect(psSt, (int16_t)(cx - 7), (int16_t)(y + 11), 4, 4, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(y + 7),  3, 8, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx + 4), (int16_t)(y + 3),  3, 12, u16Col);
        break;
    case 6U: // SYSTEM: 3 sliders
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 3), 18, 2, COL_MUTED);
        vEl15StripRect(psSt, (int16_t)(cx - 5), (int16_t)(y + 1), 4, 6, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 9), 18, 2, COL_MUTED);
        vEl15StripRect(psSt, (int16_t)(cx + 2), (int16_t)(y + 7), 4, 6, u16Col);
        vEl15StripRect(psSt, (int16_t)(cx - 9), (int16_t)(y + 14), 18, 2, COL_MUTED);
        vEl15StripRect(psSt, (int16_t)(cx - 2), (int16_t)(y + 12), 4, 5, u16Col);
        break;
    default: // DIAG: IC chip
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
        int16_t y = (int16_t)(23 + r * 64);
        vDrawFocusCard(psSt, x, y, 75, 60, (i == u8Sel), true);
        vDrawMenuIcon(psSt, i, (int16_t)(x + 37), (int16_t)(y + 5), au16Col[i]);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 24), apcTitle[i], COL_TEXT, el15FONT_MD);

        const char *pcSub = "";
        switch (i) {
        case 0U: pcSub = "CC CV CR"; break;
        case 1U: pcSub = "OVP/OCP";  break;
        case 2U: pcSub = "5-300s";   break;
        case 3U: pcSub = "P0-P7";    break;
        case 4U: pcSub = psCtrl->remote_sense ? "4-WIRE" : "2-WIRE"; break;
        case 5U: pcSub = "USB/BLE";  break;
        case 6U: pcSub = "Disp/Sys"; break;
        case 7U: pcSub = "IDN/DFU";  break;
        }
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 42), pcSub,
                               (i == 4U && psCtrl->remote_sense) ? COL_VOLT : COL_MUTED, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼◀▶", "Tile", "OK", "Open", "↩", "Back", "Hold⚙", "Help");
}

// ###################################### 6. MODE SELECTOR (Borderless List) #####################

static void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    vEl15StripRoundRect(psSt, 4, 23, 312, 16, COL_BLUE_BG);
    vEl15StripTextAa(psSt, 11, 23, "ACTIVE", COL_CYAN, el15FONT_MD);
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "%.14s", psP->acName);
        vEl15StripTextAa(psSt, 70, 23, acBuf, COL_TEXT, el15FONT_MD);
        uint32_t u32A = psP->u32Set_mA / 1000U;
        uint32_t u32C = (psP->u32Set_mA % 1000U + 5U) / 10U;
        if (u32C >= 100U) { u32A++; u32C = 0U; }
        snprintf(acBuf, sizeof(acBuf), "P%u %lu.%02luA", (unsigned)u8Idx, (unsigned long)u32A, (unsigned long)u32C);
        vEl15StripTextRightAa(psSt, 309, 23, acBuf, COL_WARN, el15FONT_MD);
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

    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(41 + i * 18);
        vDrawListRow(psSt, y, 17, i, (i == u8Sel));
        vDrawPill(psSt, 10, (int16_t)(y + 1), 42, 15, au16Bg[i], au16Fg[i], apcCode[i]);
        vEl15StripTextAa(psSt, 56, y, apcName[i], COL_TEXT, el15FONT_MD);
        vEl15StripTextRightAa(psSt, 309, y, apcRng[i], COL_MUTED, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼", "Mode", "OK", "Select", "↩", "Return", NULL, NULL);
}

// ###################################### 7. GRAPHS V/I/P (Clean Tufte L-Axes) ###################

#define PLOT_X0 34
#define PLOT_Y0 23
#define PLOT_W  280
#define PLOT_H  107

typedef struct {
    int32_t         i32VTop;
    int32_t         i32ITop;
    uint32_t        u32Win_ms;
    uint8_t         au8Vy0[PLOT_W];
    uint8_t         au8Vy1[PLOT_W];
    uint8_t         au8Iy0[PLOT_W];
    uint8_t         au8Iy1[PLOT_W];
    uint8_t         au8Valid[PLOT_W];
    el15_hist_col_t sCur;
    bool            bAnyT2;
    bool            bHasSrc;
} el15_plot_cache_t;

static el15_plot_cache_t s_sPlotCache;
static bool s_bDiagAdcOk     = true;
static bool s_bDiagStorageOk = true;

void vEl15UiSetHwHealth(uint8_t u8AdcType, bool bStorageMounted)
{
    s_bDiagAdcOk     = (u8AdcType != 0U);
    s_bDiagStorageOk = bStorageMounted;
}

static uint8_t u8PlotScaleY(int32_t i32Val, int32_t i32Top)
{
    if (i32Top <= 0 || i32Val <= 0) return (uint8_t)(PLOT_Y0 + PLOT_H - 2);
    if (i32Val >= i32Top)           return (uint8_t)(PLOT_Y0 + 2);
    // Pure 32-bit math (clamp/shift if huge synthetic value prevents signed overflow)
    int32_t v = i32Val;
    int32_t t = i32Top;
    if (t > 20000000) { v >>= 4; t >>= 4; }
    int32_t y = (PLOT_Y0 + PLOT_H - 2) - (v * (PLOT_H - 4)) / t;
    if (y < PLOT_Y0 + 2)          y = PLOT_Y0 + 2;
    if (y > PLOT_Y0 + PLOT_H - 2) y = PLOT_Y0 + PLOT_H - 2;
    return (uint8_t)y;
}

static void vPreparePlotCache(const el15_ui_state_t *psUi, const el15_hist_t *psHist)
{
    const el15_plot_ctrl_t *psPlot = psUi ? psUi->psPlot : NULL;
    const el15_hist_t *psSrc = psPlot ? psEl15PlotSource(psPlot, psHist) : psHist;
    s_sPlotCache.bHasSrc = (psSrc != NULL);
    if (!psSrc) return;

    uint32_t u32Right_ms = (psPlot && psPlot->bPaused) ? psPlot->u32ViewRightAge_ms : 0U;
    uint32_t u32Win_ms   = (psPlot && psPlot->bPaused) ? psPlot->u32Win_ms
                                                       : ((uint32_t)eEl15HistGetWindow(psSrc) * 1000U);
    s_sPlotCache.u32Win_ms = u32Win_ms;
    s_sPlotCache.i32VTop   = 50000;
    s_sPlotCache.i32ITop   = 10000;
    s_sPlotCache.bAnyT2    = false;

    el15_hist_col_t sCol;
    for (uint16_t c = 0U; c < (uint16_t)PLOT_W; c += 4U) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)PLOT_W, &sCol);
        if (!sCol.bValid) continue;
        if (sCol.bIsTier2) s_sPlotCache.bAnyT2 = true;
        if (sCol.i32VMax_100uV > s_sPlotCache.i32VTop) s_sPlotCache.i32VTop = sCol.i32VMax_100uV;
        if (sCol.i32IMax_100uA > s_sPlotCache.i32ITop) s_sPlotCache.i32ITop = sCol.i32IMax_100uA;
    }

    for (uint16_t c = 0U; c < (uint16_t)PLOT_W; c++) {
        vEl15HistQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, (uint16_t)PLOT_W, &sCol);
        s_sPlotCache.au8Valid[c] = sCol.bValid ? 1U : 0U;
        if (!sCol.bValid) continue;
        if (sCol.bIsTier2) s_sPlotCache.bAnyT2 = true;
        s_sPlotCache.au8Vy0[c] = u8PlotScaleY(sCol.i32VMax_100uV, s_sPlotCache.i32VTop);
        s_sPlotCache.au8Vy1[c] = u8PlotScaleY(sCol.i32VMin_100uV, s_sPlotCache.i32VTop);
        s_sPlotCache.au8Iy0[c] = u8PlotScaleY(sCol.i32IMax_100uA, s_sPlotCache.i32ITop);
        s_sPlotCache.au8Iy1[c] = u8PlotScaleY(sCol.i32IMin_100uA, s_sPlotCache.i32ITop);
    }

    if (psPlot && psPlot->bPaused) {
        vEl15PlotQueryCursor(psPlot, psHist, &s_sPlotCache.sCur);
    } else {
        s_sPlotCache.sCur.bValid = false;
    }
}

static void vRenderPlot(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_hist_t *psHist)
{
    (void)psHist;
    char acBuf[40];
    const int16_t x0 = PLOT_X0, y0 = PLOT_Y0, w = PLOT_W, h = PLOT_H;
    vEl15StripRect(psSt, x0, y0, w, h, COL_PLOT_BG);

    for (int16_t g = 1; g < 5; g++) {
        vEl15StripDashHLine(psSt, (int16_t)(x0 + 1), (int16_t)(y0 + (h * g) / 5), (int16_t)(w - 1), COL_GRID);
    }
    for (int16_t g = 1; g < 6; g++) {
        vEl15StripDashVLine(psSt, (int16_t)(x0 + (w * g) / 6), y0, (int16_t)(h - 1), COL_GRID);
    }
    vEl15StripRect(psSt, x0, y0, 1, h, COL_BORDER);
    vEl15StripRect(psSt, x0, (int16_t)(y0 + h - 1), w, 1, COL_BORDER);

    if (!s_sPlotCache.bHasSrc) return;

    const el15_plot_ctrl_t *psPlot = psUi ? psUi->psPlot : NULL;
    uint32_t u32Win_ms = s_sPlotCache.u32Win_ms;
    int32_t i32VTop    = s_sPlotCache.i32VTop;
    int32_t i32ITop    = s_sPlotCache.i32ITop;
    bool bAnyT2        = s_sPlotCache.bAnyT2;

    snprintf(acBuf, sizeof(acBuf), "%ldV", (long)(i32VTop / 10000));
    vEl15StripTextRightAa(psSt, 31, 23, acBuf, COL_VOLT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%ldA", (long)(i32ITop / 10000));
    vEl15StripTextRightAa(psSt, 31, 69, acBuf, COL_CYAN, el15FONT_MD);
    vEl15StripTextRightAa(psSt, 31, 115, "0", COL_MUTED, el15FONT_MD);

    if (psSt->i16Sy < y0 + h && psSt->i16Sy + psSt->i16Sh > y0) {
        for (uint16_t c = 0U; c < (uint16_t)w; c++) {
            if (!s_sPlotCache.au8Valid[c]) continue;
            vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), s_sPlotCache.au8Vy0[c], s_sPlotCache.au8Vy1[c], COL_VOLT);
            vEl15StripVBar(psSt, (int16_t)(x0 + (int16_t)c), s_sPlotCache.au8Iy0[c], s_sPlotCache.au8Iy1[c], COL_CYAN);
        }
    }

    if (psPlot && psPlot->bPaused) {
        int16_t cx = (int16_t)(x0 + (int16_t)((uint32_t)psPlot->u16CursorCol * (uint32_t)w / psPlot->u16PlotCols));
        vEl15StripRect(psSt, cx, y0, 2, (int16_t)(h - 1), COL_TEXT);

        const el15_hist_col_t *psCur = &s_sPlotCache.sCur;
        if (psCur->bValid) {
            int16_t mv = (int16_t)u8PlotScaleY(psCur->i32VAvg_100uV, i32VTop);
            int16_t mi = (int16_t)u8PlotScaleY(psCur->i32IAvg_100uA, i32ITop);
            vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(mv - 1), 4, 4, COL_VOLT);
            vEl15StripRect(psSt, (int16_t)(cx - 1), (int16_t)(mi - 1), 4, 4, COL_CYAN);
        }

        int16_t pw = 114, ph = 70;
        int16_t px = (psPlot->u16CursorCol > 150U) ? (int16_t)(x0 + 6) : (int16_t)(x0 + w - pw - 6);
        int16_t py = (int16_t)(y0 + 5);
        vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
        vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 17, COL_BLUE_BG);
        const char *pcLim = psPlot->bAtStartLimit ? " ST" : (psPlot->bAtEndLimit ? " EN" : "");
        snprintf(acBuf, sizeof(acBuf), "-%.1fs%s %s", (double)psPlot->u32CursorAge_ms / 1000.0,
                 pcLim, bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 3), acBuf, COL_TEXT, el15FONT_MD);
        if (psCur->bValid) {
            float fV = (float)psCur->i32VAvg_100uV * 1e-4f;
            float fI = (float)psCur->i32IAvg_100uA * 1e-4f;
            float fP = fV * fI;
            snprintf(acBuf, sizeof(acBuf), "%.3f V", (double)fV);
            vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 20), acBuf, COL_VOLT, el15FONT_MD);
            snprintf(acBuf, sizeof(acBuf), (fI < 10.0f) ? "%.4f A" : "%.3f A", (double)fI);
            vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 36), acBuf, COL_CYAN, el15FONT_MD);
            snprintf(acBuf, sizeof(acBuf), (fP >= 100.0f) ? "%.1f W" : "%.2f W", (double)fP);
            vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 52), acBuf, COL_POW, el15FONT_MD);
        }
        vDrawPill(psSt, 34, 132, 48, 16, COL_WARN, COL_DARK, "HOLD");
        snprintf(acBuf, sizeof(acBuf), "%us | %s", (unsigned)(u32Win_ms / 1000U), bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, 88, 132, acBuf, COL_TEXT, el15FONT_MD);
        vDrawFooterKeys(psSt, "▲▼", "Zoom", "◀▶", "Pan", "↩", "Live", NULL, NULL);
    } else {
        snprintf(acBuf, sizeof(acBuf), "%.2f V", psCtrl->meas.meas_v);
        vEl15StripTextAa(psSt, 34, 132, acBuf, COL_VOLT, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->meas.meas_i);
        vEl15StripTextAa(psSt, 102, 132, acBuf, COL_CYAN, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%.1f W", psCtrl->meas.meas_p);
        vEl15StripTextAa(psSt, 170, 132, acBuf, COL_POW, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%us LIVE", (unsigned)(u32Win_ms / 1000U));
        vDrawPill(psSt, 240, 132, 74, 16, COL_PILL_BG, COL_TEXT, acBuf);
        vDrawFooterKeys(psSt, "▲▼", "Win", "OK", "Hold", "◀", "Pan", "↩", "Back");
    }
}

// ###################################### 8. PROTECT CONFIG (Borderless + Dual Md10x16) ##########

static void vRenderProtect(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "OVP Over-Voltage", "OCP Over-Current", "OPP Over-Power",
        "OTP Over-Temp",    "UVP Under-Voltage", "Latched Faults"
    };
    char acVal[24];
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(23 + i * 21);
        vDrawListRow(psSt, y, 20, i, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), apcLbl[i], COL_TEXT, el15FONT_MD);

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
        vEl15StripTextRightAa(psSt, 309, (int16_t)(y + 2), acVal, u16Vc, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼", "Select", "OK", "Edit/Clr", "↩", "Return", NULL, NULL);
}

// ###################################### 9. PROFILES (Borderless + Dual Md10x16) ################

static void vFmtMilli(char *pcOut, size_t xSz, uint32_t u32M, uint8_t u8Dec, const char *pcUnit)
{
    uint32_t u32Int = u32M / 1000U;
    uint32_t u32Rem = u32M % 1000U;
    if (u8Dec == 1U) {
        snprintf(pcOut, xSz, "%lu.%lu%s", (unsigned long)u32Int, (unsigned long)((u32Rem + 50U) / 100U), pcUnit);
    } else {
        uint32_t u32C = (u32Rem + 5U) / 10U;
        if (u32C >= 100U) { u32Int++; u32C = 0U; }
        snprintf(pcOut, xSz, "%lu.%02lu%s", (unsigned long)u32Int, (unsigned long)u32C, pcUnit);
    }
}

static void vFmtProfSetpoint(const el15_profile_t *psP, char *pcOut, size_t xSz)
{
    if (psP->eOpMode == EL15_OPMODE_BATT || (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_CURR)) {
        vFmtMilli(pcOut, xSz, psP->u32Set_mA, 2U, "A");
    } else if (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_VOLT) {
        vFmtMilli(pcOut, xSz, psP->u32Set_mV, 2U, "V");
    } else if (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_RES) {
        vFmtMilli(pcOut, xSz, psP->u32Set_mOhm, 1U, "Ω");
    } else if (psP->eOpMode == EL15_OPMODE_FIXED && psP->eFunc == EL15_FUNC_POW) {
        vFmtMilli(pcOut, xSz, psP->u32Set_mW, 1U, "W");
    } else {
        snprintf(pcOut, xSz, "2-PLS");
    }
}

static void vRenderProfiles(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8Sel = psUi->u8Focus % el15PROF_MAX;
    bool bEdit = (psUi->u8SubAction != 0U);

    vEl15StripRoundRect(psSt, 4, 23, 312, 18, COL_BLUE_BG);
    snprintf(acBuf, sizeof(acBuf), "SLOTS %u / %u", (unsigned)(u8Sel + 1U), (unsigned)el15PROF_MAX);
    vEl15StripTextAa(psSt, 11, 24, acBuf, COL_TEXT, el15FONT_MD);
    vDrawPill(psSt, 212, 24, 48, 16, !bEdit ? COL_GOOD_BG : COL_PILL_BG, !bEdit ? COL_TEXT : COL_MUTED, "LOAD");
    vDrawPill(psSt, 264, 24, 48, 16, bEdit ? COL_WARN : COL_PILL_BG, bEdit ? COL_DARK : COL_MUTED, "EDIT");

    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t u8Idx = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(44 + r * 21);
        vDrawListRow(psSt, y, 20, r, (u8Idx == u8Sel));
        const el15_profile_t *psP = (psProf && psProf->asProf[u8Idx].u8Valid) ? &psProf->asProf[u8Idx] : NULL;
        if (psP) {
            bool bBatt = (psP->eOpMode == EL15_OPMODE_BATT);
            bool bDcr  = (psP->eOpMode == EL15_OPMODE_DCR);
            const char *pcM = bBatt ? "BATT" : (bDcr ? "DCR" : pcFuncTag(psP->eFunc));
            uint16_t u16ChipBg = bBatt ? COL_WARN_BG : (bDcr ? COL_BLUE_BG : COL_GOOD_TINT);
            uint16_t u16ChipFg = bBatt ? COL_WARN    : (bDcr ? COL_CYAN    : COL_GOOD);
            snprintf(acBuf, sizeof(acBuf), "P%u %.14s", (unsigned)u8Idx, psP->acName);
            vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), acBuf, COL_TEXT, el15FONT_MD);
            vDrawPill(psSt, 198, (int16_t)(y + 2), 44, 16, u16ChipBg, u16ChipFg, pcM);
            vFmtProfSetpoint(psP, acBuf, sizeof(acBuf));
            vEl15StripTextRightAa(psSt, 309, (int16_t)(y + 2), acBuf, COL_GOOD, el15FONT_MD);
        } else {
            snprintf(acBuf, sizeof(acBuf), "P%u  Empty", (unsigned)u8Idx);
            vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), acBuf, COL_DIM, el15FONT_MD);
        }
    }
    vDrawFooterKeys(psSt, "▲▼", "Slot", "◀▶", "Mode", "OK", bEdit ? "Edit" : "Load", "↩", "Back");
}

// ###################################### 9b. DIRECT PROFILE EDITOR (Borderless + Dual Md10x16) ##

static void vRenderProfEdit(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    static const char *const apcLbl[9] = {
        "Name", "Mode", "Setpoint", "Cutoff Volt",
        "OVP Limit", "OCP Limit", "OPP Limit", "OTP Limit", "Kelvin Sense"
    };
    uint8_t u8Slot = psUi->u8SubAction % el15PROF_MAX;
    uint8_t u8Sel  = psUi->u8Focus % 9U;
    const el15_profile_t *psP = (psProf && psProf->asProf[u8Slot].u8Valid) ? &psProf->asProf[u8Slot] : NULL;

    char acBuf[40];
    vEl15StripRoundRect(psSt, 4, 23, 312, 18, COL_BLUE_BG);
    snprintf(acBuf, sizeof(acBuf), "PROFILE P%u  %u / 9", (unsigned)u8Slot, (unsigned)(u8Sel + 1U));
    vEl15StripTextAa(psSt, 11, 24, acBuf, COL_TEXT, el15FONT_MD);
    vEl15StripTextRightAa(psSt, 309, 24, "AUTO-SAVE", COL_GOOD, el15FONT_MD);

    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t i = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(44 + r * 21);
        vDrawListRow(psSt, y, 20, r, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), apcLbl[i], COL_TEXT, el15FONT_MD);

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
            case 3U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32BattCut_mV, 2U, " V"); u16Vc = COL_VOLT; break;
            case 4U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32Ovp_mV, 1U, " V"); u16Vc = COL_VOLT; break;
            case 5U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32Ocp_mA, 1U, " A"); u16Vc = COL_CYAN; break;
            case 6U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32Opp_mW, 1U, " W"); u16Vc = COL_POW; break;
            case 7U: snprintf(acBuf, sizeof(acBuf), "%u °C", (unsigned)psP->u16Otp_degC); u16Vc = COL_WARN; break;
            case 8U: snprintf(acBuf, sizeof(acBuf), "%s", psP->u8Sense4W ? "4-WIRE" : "2-WIRE"); u16Vc = COL_VOLT; break;
            }
        }
        vEl15StripTextRightAa(psSt, 309, (int16_t)(y + 2), acBuf, u16Vc, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼", "Field", "OK", "Edit", "↩", "Slots", NULL, NULL);
}

// ###################################### 10. COMM CONFIG (Borderless + Dual Md10x16) ############

static void vRenderComm(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "USB-C SCPI", "Bluetooth", "BT Profile",
        "BT Name",    "Link Failsafe", "Kelvin Sense"
    };
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(23 + i * 21);
        vDrawListRow(psSt, y, 20, i, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), apcLbl[i], COL_TEXT, el15FONT_MD);

        const char *pcVal = "";
        uint16_t u16Vc = COL_TEXT;
        if (i == 0U)      { pcVal = "ALWAYS ON"; u16Vc = COL_GOOD; }
        else if (i == 1U) { pcVal = psCtrl->bt_enabled ? "ENABLED" : "OFF"; u16Vc = psCtrl->bt_enabled ? COL_GOOD : COL_MUTED; }
        else if (i == 2U) { pcVal = "BLE + SPP"; u16Vc = COL_CYAN; }
        else if (i == 3U) { pcVal = psCtrl->ble_name; u16Vc = COL_TEXT; }
        else if (i == 4U) {
            pcVal = psCtrl->bt_failsafe_off ? "LOAD OFF" : "HOLD";
            u16Vc = psCtrl->bt_failsafe_off ? COL_WARN : COL_MUTED;
        }
        else              { pcVal = psCtrl->remote_sense ? "4-WIRE" : "2-WIRE"; u16Vc = COL_VOLT; }
        vEl15StripTextRightAa(psSt, 309, (int16_t)(y + 2), pcVal, u16Vc, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼", "Select", "OK", "Toggle", "↩", "Return", NULL, NULL);
}

// ###################################### 11. SYSTEM CONFIG (Borderless + Dual Md10x16) ##########

static void vRenderSystem(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                          const el15_ctrl_t *psCtrl, const el15_disp_pwr_t *psDisp)
{
    static const char *const apcLbl[6] = {
        "Brightness", "Dim Level", "Screen Saver",
        "Buzzer",     "Boot Screen", "Factory *RST"
    };
    char acVal[24];
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(23 + i * 21);
        vDrawListRow(psSt, y, 20, i, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), apcLbl[i], COL_TEXT, el15FONT_MD);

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
        vEl15StripTextRightAa(psSt, 309, (int16_t)(y + 2), acVal, u16Vc, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼", "Select", "OK", "Edit", "↩", "Return", NULL, NULL);
}

// ###################################### 12. DIAG INFO (Borderless Flat Cards) ##################

static void vRenderDiag(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 3U;

    char acIdn[44];
    vEl15StripRoundRect(psSt, 4, 23, 312, 64, COL_CARD);
    snprintf(acIdn, sizeof(acIdn), "EL15-OPEN v%s HW%u.%u %.12s",
             EL15_FW_VERSION, (unsigned)(psCtrl->hw_rev10 / 10U),
             (unsigned)(psCtrl->hw_rev10 % 10U), psCtrl->serial);
    vEl15StripTextAa(psSt, 11, 24, acIdn, COL_TEXT, el15FONT_MD);
    vEl15StripTextAa(psSt, 11, 39, "AT32F403A 240MHz 224K/1024K", COL_MUTED, el15FONT_MD);
    vEl15StripTextAa(psSt, 11, 54,
                     s_bDiagStorageOk ? "LittleFS 304K  Bootloader SAFE" : "LittleFS FAIL  Bootloader SAFE",
                     s_bDiagStorageOk ? COL_MUTED : COL_CRIT, el15FONT_MD);
    bool bSelfPass = s_bDiagAdcOk && s_bDiagStorageOk && !el15_safety_is_tripped(&psCtrl->safety);
#if EL15_ENABLE_ATK_PROTO
    const char *pcProto = "USB + BLE/ATK";
#else
    const char *pcProto = "USB + BLE SCPI";
#endif
    snprintf(acIdn, sizeof(acIdn), "%s  %s", bSelfPass ? "SELF-TEST PASS" : "SELF-TEST FAIL", pcProto);
    vEl15StripTextAa(psSt, 11, 69, acIdn, bSelfPass ? COL_GOOD : COL_CRIT, el15FONT_MD);

    vDrawFocusCard(psSt, 4, 90, 100, 58, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 54, 94, "SYST:DIAG", COL_WARN, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 54, 111, psCtrl->diag_unlocked ? "OPEN" : "LOCK",
                           psCtrl->diag_unlocked ? COL_WARN : COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 54, 129, "Volatile", COL_MUTED, el15FONT_MD);

    vDrawFocusCard(psSt, 110, 90, 100, 58, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 160, 96, "SCPI HELP", COL_CYAN, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 160, 118, "9 TOPICS", COL_TEXT, el15FONT_MD);

    vDrawFocusCard(psSt, 216, 90, 100, 58, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 266, 94, "ENTER DFU", psCtrl->diag_unlocked ? COL_CRIT : COL_CYAN, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 266, 111, "2E3C:5745", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 266, 129, psCtrl->diag_unlocked ? "HOLD ⚙+OK" : "Lock DIAG",
                           COL_MUTED, el15FONT_MD);

    vDrawFooterKeys(psSt, "◀▶", "Focus", "OK", "Exec", "↩", "Return", NULL, NULL);
}

// ###################################### 13. SCPI HELP 3x3 MATRIX (Borderless Tiles) ############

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
        int16_t y = (int16_t)(23 + r * 43);
        bool bSel = (i == u8Sel);
        vDrawFocusCard(psSt, x, y, 101, 39, bSel, true);
        if (!bSel) {
            vEl15StripRect(psSt, (int16_t)(x + 6), (int16_t)(y + 3), 89, 2, au16Col[i]);
        }
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 50), (int16_t)(y + 6), t->pcTitle, COL_TEXT, el15FONT_MD);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 50), (int16_t)(y + 22), t->pcSub, COL_MUTED, el15FONT_MD);
    }
    vDrawFooterKeys(psSt, "▲▼◀▶", "Topic", "OK", "Read", "↩", "Return", NULL, NULL);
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
    vEl15StripRoundRect(psSt, 4, 23, 312, 18, COL_BLUE_BG);
    snprintf(acHdr, sizeof(acHdr), "%s  %u-%u / %u",
             t ? t->pcTitle : "HELP", (unsigned)(u8Top + 1U), (unsigned)u8End, (unsigned)u8Total);
    vEl15StripTextAa(psSt, 11, 24, acHdr, COL_TEXT, el15FONT_MD);
    vEl15StripTextRightAa(psSt, 309, 24, bDiag ? "DIAG:ON" : "DIAG:OFF",
                          bDiag ? COL_WARN : COL_MUTED, el15FONT_MD);

    vEl15StripRoundRect(psSt, 4, 43, 312, 105, COL_CARD);
    for (uint8_t r = 0U; r < u8VisRows; r++) {
        uint8_t u8Idx = (uint8_t)(u8Top + r);
        if (u8Idx >= u8Total) break;
        uint8_t u8Sty = el15HSTY_BODY;
        const char *pcLn = pcEl15HelpVisibleLine(u8Topic, bDiag, u8Idx, &u8Sty);
        if (!pcLn) break;
        uint16_t u16Col = (u8Sty == el15HSTY_HEAD) ? COL_WARN
                        : ((u8Sty == el15HSTY_CODE) ? COL_CYAN : COL_MUTED);
        vEl15StripTextAa(psSt, 10, (int16_t)(46 + r * 16), pcLn, u16Col, el15FONT_MD);
    }

    if (u8Total > u8VisRows) {
        int16_t sbY = 47, sbH = 97;
        vEl15StripRect(psSt, 310, sbY, 3, sbH, COL_GRID);
        int16_t thH = (int16_t)((sbH * (int16_t)u8VisRows) / (int16_t)u8Total);
        if (thH < 12) thH = 12;
        int16_t thY = (int16_t)(sbY + ((sbH - thH) * (int16_t)u8Top) / (int16_t)u8MaxTop);
        vEl15StripRect(psSt, 310, thY, 3, thH, COL_SEL);
    }
    vDrawFooterKeys(psSt, "▲▼", "Line", "◀▶", "Page", "↩", "Topics", NULL, NULL);
}

// ###################################### 14. FAULT OVERLAY (WCAG AA Crimson) ####################

static void vRenderFault(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[44];
    vEl15StripRoundCard(psSt, 10, 24, 300, 122, COL_CRIT_BG, COL_CRIT);
    vEl15StripRect(psSt, 11, 25, 298, 22, COL_CRIT);
    vEl15StripTextCenterAa(psSt, 160, 28, "PROTECTION TRIPPED - LOAD OFF", COL_TEXT, el15FONT_MD);

    uint16_t u16F = psCtrl->safety.latched_faults;
    const char *pcTitle = "HARDWARE FAULT";
    if (u16F & EL15_FLT_OVP)         pcTitle = "OVP OVER-VOLTAGE";
    else if (u16F & EL15_FLT_OCP)    pcTitle = "OCP OVER-CURRENT";
    else if (u16F & EL15_FLT_OPP)    pcTitle = "OPP OVER-POWER";
    else if (u16F & EL15_FLT_OTP)    pcTitle = "OTP OVER-TEMP";
    else if (u16F & EL15_FLT_UVP)    pcTitle = "UVP UNDER-VOLT";
    else if (u16F & EL15_FLT_REV)    pcTitle = "REVERSE POLARITY";
    else if (u16F & EL15_FLT_LEAK)   pcTitle = "LEAKAGE CURRENT";
    else if (u16F & EL15_FLT_SUP_UV) pcTitle = "USB SUPPLY UVP";
    else if (u16F & EL15_FLT_NTC)    pcTitle = "NTC SENSOR FAULT";
    else if (u16F & EL15_FLT_EXT_IC) pcTitle = "ADC COMM FAULT";

    vEl15StripTextCenterAa(psSt, 160, 56, pcTitle, COL_TEXT, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "Mask 0x%04X - Gate Hard-OFF", (unsigned)u16F);
    vEl15StripTextCenterAa(psSt, 160, 80, acBuf, COL_VOLT, el15FONT_MD);

    vEl15StripRoundCard(psSt, 48, 108, 224, 26, COL_CRIT_BTN, COL_WARN);
    vEl15StripTextCenterAa(psSt, 160, 113, "OK / ↩ : CLEAR FAULT", COL_TEXT, el15FONT_MD);

    vDrawFooterKeys(psSt, "OK/↩", "Clear Fault", "⏻", "Load Blocked", NULL, NULL, NULL, NULL);
}

// ###################################### DIGIT-EDIT POPOVER (XL Hollow-Zero + Scrim) ############

static void vRenderNumEditPopover(el15_strip_t *psSt, const el15_num_edit_t *psE)
{
    if (!psE || !psE->bActive || psE->u8TotalDigs == 0U || psE->u8TotalDigs > 7U) return;

    vEl15StripDimRect(psSt, 0, 22, 320, 128);

    const int16_t px = 10, py = 25, pw = 300, ph = 121;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 9), (int16_t)(py + 4), psE->pcTitle ? psE->pcTitle : "Value", COL_TEXT, el15FONT_MD);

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
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 9), (int16_t)(py + 4), acRng, COL_MUTED, el15FONT_MD);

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
    int16_t cy = (int16_t)(py + 43);

    for (int i = (int)psE->u8TotalDigs - 1; i >= 0; i--) {
        if (psE->u8FracDigs > 0U && i == (int)psE->u8FracDigs - 1) {
            vEl15StripTextCenterAa(psSt, (int16_t)(cx + 4), cy, ".", COL_TEXT, el15FONT_XL);
            cx = (int16_t)(cx + 12);
        }
        bool bSel = ((uint8_t)i == psE->u8CursorPos);
        if (bSel) {
            vEl15StripRoundCard(psSt, (int16_t)(cx - 3), (int16_t)(cy - 4), 24, 38, COL_CARD_HI, COL_SEL);
            vEl15StripTriUp(psSt, (int16_t)(cx + 9), (int16_t)(cy - 11), 5, COL_SEL);
            vEl15StripTriDown(psSt, (int16_t)(cx + 9), (int16_t)(cy + 41), 5, COL_SEL);
        }
        char acD[2] = { (char)('0' + au8Dig[i]), '\0' };
        vEl15StripTextCenterAa(psSt, (int16_t)(cx + 9), cy, acD, bSel ? COL_SEL : COL_TEXT, el15FONT_XL);
        cx = (int16_t)(cx + i16Cell);
    }
    if (psE->pcUnit) {
        vEl15StripTextAa(psSt, (int16_t)(cx + 6), (int16_t)(cy + 10), psE->pcUnit, COL_CYAN, el15FONT_MD);
    }

    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 20),
                           "◀▶ Digit  ▲▼ Val  OK Save  ↩ Esc", COL_KEY, el15FONT_MD);
}

// ###################################### TEXT-EDIT POPOVER (Profile Name + Scrim) ###############

static void vRenderTextEditPopover(el15_strip_t *psSt, const el15_text_edit_t *psT)
{
    if (!psT || !psT->bActive || psT->u8Len == 0U || psT->u8Len > el15TEXT_EDIT_MAX) return;

    vEl15StripDimRect(psSt, 0, 22, 320, 128);

    const int16_t px = 8, py = 25, pw = 304, ph = 121;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 9), (int16_t)(py + 4), psT->pcTitle ? psT->pcTitle : "Name", COL_TEXT, el15FONT_MD);
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 9), (int16_t)(py + 4), "A-Z 0-9 SYM", COL_MUTED, el15FONT_MD);

    const int16_t i16Cell = 18;
    int16_t i16TotalW = (int16_t)(psT->u8Len * i16Cell);
    int16_t cx = (int16_t)(px + (pw - i16TotalW) / 2);
    int16_t cy = (int16_t)(py + 50);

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
        vEl15StripTextCenterAa(psSt, (int16_t)(cx + 6), cy, acCh, bSel ? COL_SEL : COL_TEXT, el15FONT_MD);
        cx = (int16_t)(cx + i16Cell);
    }

    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 20),
                           "◀▶ Pos  ▲▼ Char  OK Save  ↩ Esc", COL_KEY, el15FONT_MD);
}

// ###################################### FOCUS-LINKED CONTEXT HELP (ISO 9241-13) ################

typedef struct {
    const char *pcTitle;
    const char *pcBody; // '\n'-separated 5 lines (saves ~950 B Flash pointer tables)
} el15_help_card_t;

static void vResolveFocusHelp(el15_screen_e eScr, const el15_ui_state_t *psUi, el15_help_card_t *psOut)
{
    uint8_t f = psUi->u8Focus;
    static const el15_help_card_t kMenu[8] = {
        { "MENU > MODE",
          "Select CC, CV, CR, CP, BATT, or DCR.\nSwitching mode forces Load OFF (P1).\nOK: Open mode list   ↩: Return\n\nSCPI: FUNC <mode> ; FUNC:MODE <op>" },
        { "MENU > PROTECT",
          "Latched safety trip limits:\nOVP, OCP, OPP, OTP, UVP & Clear.\nKeep limits 5-20% above setpoint.\nOK: Open limits      ↩: Return\nSCPI: VOLT/CURR/POW:PROT" },
        { "MENU > GRAPHS",
          "Live & frozen V/I/P trend plot.\n5/15/30/60/300s never clears history.\nT1: 200Hz (15s)  T2: 10Hz min/max.\nOK: Open plot        ↩: Return\nSCPI: DISP:PLOT:WIND <sec>" },
        { "MENU > PROFILES",
          "8 named NVS test profiles (P0..P7).\n◀▶ switches LOAD vs EDIT mode.\nEDIT sets Name, Mode, Setpoint, OxP.\nOK: Open profiles    ↩: Return\nSCPI: PROF:LOAD / SAV / LIST?" },
        { "MENU > SENSE",
          "Toggle 2-Wire (banana) vs 4-Wire\n(XT30 Kelvin remote voltage sense).\nCompensates lead drop; OVP at input.\nOK toggles & saves to Flash.\nSCPI: VOLT:SENS INT | EXT" },
        { "MENU > COMM",
          "USB-C CDC is always active for SCPI.\nToggle BLE+SPP radio & failsafe.\nBT auto-demuxes SCPI and atk-xtool.\nOK: Open comm cfg    ↩: Return\nSCPI: SYST:COMM:BLE:ENAB / NAME" },
        { "MENU > SYSTEM",
          "LCD Brightness, Dim, Screen Saver,\nBuzzer, Boot Screen, or *RST.\nAll changes persist to LittleFS.\nOK: Open system cfg  ↩: Return\nSCPI: DISP:BRIG / SAV:TIM / BOOT" },
        { "MENU > DIAG",
          "Firmware version, MCU/Flash health,\nvolatile SYST:DIAG unlock (USB),\nand bootloader DFU entry.\nSYST:DIAG auto-relocks in 5 min.\nSCPI: *IDN? / DIAG:HW? / CAL?" },
    };
    static const el15_help_card_t kMode[6] = {
        { "MODE > CC",   "Constant Current (0.000 - 12.000 A).\nSinks fixed current regardless of V.\nSetpoint capped at OCP limit.\nOK: Enter CC (Load OFF first).\nSCPI: FUNC CURR ; CURR <amps>" },
        { "MODE > CV",   "Constant Voltage (0.10 - 60.00 V).\nSinks current to hold DUT at V.\nLower CV = higher load! Cap <= OVP.\nOK: Enter CV (Load OFF first).\nSCPI: FUNC VOLT ; VOLT <volts>" },
        { "MODE > CR",   "Constant Resistance (0.1 - 7500 Ohm).\nSinks I = V / R like power resistor.\nDefault 7500 Ohm = minimum load.\nOK: Enter CR (Load OFF first).\nSCPI: FUNC RES ; RES <ohms>" },
        { "MODE > CP",   "Constant Power (0.00 - 150.00 W).\nSinks I = P / V up to 150 W max.\nSetpoint capped at OPP limit.\nOK: Enter CP (Load OFF first).\nSCPI: FUNC POW ; POW <watts>" },
        { "MODE > BATT", "Battery Capacity Discharge Test.\nIntegrates Ah/Wh at fixed Disch I\nand stops Load at Cutoff V.\nOK: Enter BATT (Load OFF first).\nSCPI: FUNC:MODE BATT ; BATT:LEV" },
        { "MODE > DCR",  "DC Internal Resistance (mOhm).\nApplies 2-step I1/I2 pulse: R=dV/dI.\nUse 4-Wire XT30 sense for accuracy.\nOK: Enter DCR (Load OFF first).\nSCPI: DCR:I1/I2 ; MEAS:DCR?" },
    };
    static const el15_help_card_t kProt[6] = {
        { "PROTECT > OVP",   "Over-Voltage Protection (0.5-62.0 V).\nLatches Load OFF if DUT V > OVP.\nSet 5-20% above CV / DUT voltage.\nOK: Edit & save to Flash.\nSCPI: VOLT:PROT <volts>" },
        { "PROTECT > OCP",   "Over-Current Protection (0.1-12.5 A).\nLatches Load OFF if I > OCP.\nSet 10-20% above CC/BATT/DCR I.\nOK: Edit & save to Flash.\nSCPI: CURR:PROT <amps>" },
        { "PROTECT > OPP",   "Over-Power Protection (0.5-153.0 W).\nProtects 150 W MOSFET stage from\nexcess power dissipation.\nOK: Edit & save to Flash.\nSCPI: POW:PROT <watts>" },
        { "PROTECT > OTP",   "Over-Temperature Trip (50 - 90 C).\nMonitored on heatsink NTC (PA6).\nLatches Load OFF & forces 100% fan.\nOK: Edit & save to Flash.\nSCPI: SYST:TEMP:PROT <degC>" },
        { "PROTECT > UVP",   "Under-Voltage Protection (0 = OFF).\nWhen > 0 V and Load ON, trips if\ninput drops below UVP threshold.\nOK: Edit (0.00 disables) & save.\nSCPI: VOLT:OFF <volts>" },
        { "PROTECT > CLEAR", "Clears latched fault register once\nthe physical fault is gone.\nLoad ON stays blocked while tripped.\nOK: Clear latched faults now.\nSCPI: INP:PROT:CLE ; TRIP?" },
    };
    static const el15_help_card_t kLoad[3] = {
        { "LOAD > SETPOINT",   "Edit target value for active mode.\nPopover caps max at active OxP.\nRed SET > OxP! blocks Load ON.\nOK: Open Digit Popover & save.\nSCPI: CURR / VOLT / RES / POW" },
        { "LOAD > PLOT & TIME","Shows elapsed timer, Ah/Wh & load R.\nOK opens live V/I/P waveform\nwithout clearing recorded history.\n↩ from PLOT returns here.\nSCPI: MEAS:AHO? / WHO? / ETIM?" },
        { "LOAD > OxP LIMITS", "Displays active OVP/OCP/OPP/OTP.\nOK jumps directly to PROTECT\nto edit safety thresholds.\n↩ from PROTECT returns here.\nSCPI: VOLT:PROT? ; CURR:PROT?" },
    };
    static const el15_help_card_t kBatt[4] = {
        { "BATT > DISCH I",    "Constant battery discharge current\n(0.05 - 12.00 A, capped at OCP).\nRed >OCP! warns if current > OCP.\nOK: Open Digit Popover & save.\nSCPI: BATT:LEV <amps>" },
        { "BATT > CUTOFF V",   "End-of-discharge voltage (0.1-60 V).\nAuto-stops Load & wakes LCD when\nbattery drops to/below Cutoff V.\nOK: Open Digit Popover & save.\nSCPI: BATT:CUT <volts>" },
        { "BATT > RESET Ah/Wh","Clears accumulated Ah, Wh, and\nelapsed discharge timer to zero.\nKeeps Disch I and Cutoff V intact.\nOK: Zero battery counters now.\nSCPI: MEAS:AHO? ; MEAS:WHO?" },
        { "BATT > GRAPHS",     "Opens live 5-300 s discharge curve.\nHold trace with OK to inspect sag\nwith exact cursor popup.\nOK: Open PLOT       ↩: Return.\nSCPI: DISP:PLOT:WIND <sec>" },
    };
    static const el15_help_card_t kDcr[3] = {
        { "DCR > I1 PULSE",  "Low current step for 2-pulse DCR.\nRange 0.05 - 12.00 A (capped OCP).\nKeep I1 < I2 (e.g. 0.50 / 2.00 A).\nOK: Open Digit Popover & save.\nSCPI: DCR:I1 <amps>" },
        { "DCR > I2 PULSE",  "High current step for 2-pulse DCR.\nR_int = (V1 - V2) / (I2 - I1).\nUse 4W XT30 leads for mOhm accuracy.\nOK: Open Digit Popover & save.\nSCPI: DCR:I2 <amps> ; MEAS:DCR?" },
        { "DCR > RUN PULSE", "Runs a brief 2-step load pulse to\ncalculate DC internal resistance.\nAuto-switches Load OFF when done.\nOK: Trigger measurement.\nSCPI: MEAS:DCR?" },
    };
    static const el15_help_card_t kMain[2] = {
        { "IDLE > PROFILE",    "Quick-launch saved NVS profiles.\n◀▶ steps across valid slots P0..P7.\nOK loads profile & opens its mode.\nEdit slots in MENU > PROFILES.\nSCPI: PROF:LOAD <0..7> ; LIST?" },
        { "IDLE > OxP LIMITS", "Active OVP / OCP / OPP / OTP.\nPassive voltmeter runs Load OFF.\nOK jumps directly to PROTECT.\n↩ from PROTECT returns to IDLE.\nSCPI: VOLT:PROT? ; CURR:PROT?" },
    };
    static const el15_help_card_t kSys[6] = {
        { "SYS > BRIGHTNESS",   "Active LCD backlight level (1-10).\nMaps linearly to 1 kHz PWM.\nLower levels save USB-C current.\nOK: Open Digit Popover & save.\nSCPI: DISP:BRIG <1..10>" },
        { "SYS > DIM LEVEL",    "Backlight level while dimmed (0-10).\n0 = backlight OFF during dim.\nAny key or fault wakes immediately.\nOK: Open Digit Popover & save.\nSCPI: DISP:DIM:LEV <0..10>" },
        { "SYS > SCREEN SAVER", "Idle time before LCD sleep (0% BL).\nCycles: OFF / 1 / 5 / 10 / 30 min.\nTip: Hold ⌂ 1s to sleep now.\nOK: Cycle delay & save to Flash.\nSCPI: DISP:SAV:TIM <sec>" },
        { "SYS > BUZZER",       "Audible feedback volume (OFF, 1..4).\nDrives 4 kHz piezo buzzer on PA10.\nPersists across reboots in LittleFS.\nOK: Cycle level & save to Flash.\nSCPI: SYST:ERR?" },
        { "SYS > BOOT SCREEN",  "Screen displayed after power-up:\nMAIN or CC/CV/CR/CP/BATT/DCR.\nLoad ALWAYS powers up OFF (P1 safe).\nOK: Cycle boot screen & save.\nSCPI: SYST:BOOT:MODE <screen>" },
        { "SYS > FACTORY *RST", "Restores default setpoints, OxP,\nbrightness, and locks SYST:DIAG.\nDoes NOT erase saved NVS profiles.\nOK: Reset defaults now & save.\nSCPI: *RST" },
    };
    static const el15_help_card_t kComm[6] = {
        { "COMM > USB-CDC",      "Single-cable USB-C power + SCPI.\nAlways active at 1209:E115 CDC-ACM.\nSupports hands-free SRAM SCPI OTA.\nRead-only status row.\nSCPI: *IDN? ; SYST:HELP:HEAD?" },
        { "COMM > BLUETOOTH",    "Enables/disables onboard BT module.\nAdvertises BLE FFF0 + Classic SPP.\nTurning OFF saves ~15-20 mA.\nOK: Toggle radio & save to Flash.\nSCPI: SYST:COMM:BLE:ENAB ON|OFF" },
        { "COMM > BT PROFILE",   "Dual-mode BLE + SPP serial bridge.\nAuto-demuxes ASCII SCPI and binary\natk-xtool frames simultaneously.\nRead-only status row.\nSCPI: SYST:COMM:BLE:ENAB?" },
        { "COMM > BT NAME",      "Bluetooth broadcast name (1..9 ch).\nAllowed: A-Z a-z 0-9 _ -.\nPrograms BT radio & saves to Flash.\nDefault: EL15.\nSCPI: SYST:COMM:BLE:NAME \"NAME\"" },
        { "COMM > FAILSAFE",     "Action if USB/BT link drops while\nremote load is running:\nLOAD OFF (P1 default) or HOLD.\nOK: Toggle policy & save to Flash.\nSCPI: SYST:COMM:BT:FAIL ON|OFF" },
        { "COMM > KELVIN SENSE", "Switches 2-Wire banana vs 4-Wire\nXT30 Kelvin voltage sensing.\nEliminates high-current lead drop.\nOK: Toggle 2W/4W & save to Flash.\nSCPI: VOLT:SENS INT | EXT" },
    };
    static const el15_help_card_t kDiag[3] = {
        { "DIAG > SYST:DIAG", "Volatile USB-only gate required for\nDFU, OTA, fan PWM & fault inject.\nAuto-relocks on *RST or 5m idle.\nOK: Toggle LOCK / OPEN.\nSCPI: SYST:DIAG ON|OFF (USB)" },
        { "DIAG > SCPI HELP", "Opens 3x3 categorized SCPI Command\n& Syntax Reference (9 topics),\nmatching ate-atorch-t3-open.\nOK: Open 9-topic SCPI matrix.\nSCPI: SYST:HELP:TOP? ; HELP?" },
        { "DIAG > ENTER DFU", "Reboots into stock USB-HID DFU.\nHold Gear key while pressing OK.\nRequires SYST:DIAG OPEN first.\nHands-free SCPI OTA needs no hold.\nSCPI: SYST:DFU (USB + DIAG ON)" },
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
        psOut->pcTitle = (psUi->u8SubAction == 0U) ? "PROFILES (LOAD)" : "PROFILES (EDIT)";
        psOut->pcBody  = (psUi->u8SubAction == 0U)
            ? "▲▼ : Select slot P0..P7.\n◀▶ : Switch LOAD vs EDIT mode.\nOK : Load slot & open its mode.\nEmpty slots created in EDIT.\nSCPI: PROF:LOAD / SAV / LIST?"
            : "▲▼ : Select slot P0..P7.\n◀▶ : Switch LOAD vs EDIT mode.\nOK : Open direct field editor.\nEmpty slots created in EDIT.\nSCPI: PROF:LOAD / SAV / LIST?";
        return;
    case el15SCR_PROF_EDIT:
        psOut->pcTitle = "EDIT PROFILE";
        psOut->pcBody  = "Edit Name, Mode, Setpoint, Cutoff,\nOVP, OCP, OPP, OTP & 2W/4W.\nEach OK saves to Flash without\ndisturbing the live load.\n↩ : Return to PROFILES list.";
        return;
    case el15SCR_PLOT:
        psOut->pcTitle = (psUi->psPlot && psUi->psPlot->bPaused) ? "PLOT (HOLD)" : "PLOT (LIVE)";
        psOut->pcBody  = "▲▼ : Window 5/15/30/60/300s\nOK : Toggle LIVE <-> HOLD snapshot\n◀▶ : Pan cursor (T1 -> T2)\n↩  : HOLD -> LIVE -> Back\nSCPI: DISP:PLOT:WIND <sec>";
        return;
    default:
        psOut->pcTitle = "INSTRUMENT KEYS";
        psOut->pcBody  = "▲▼◀▶ : Move cyan Focus Ring\nOK   : Open / Edit / Save Flash\n↩    : Abort or step 1 level up\nHold ⚙: Context Help anytime\nSCPI : SYST:HELP:TOP? / SYNT?";
        return;
    }
}

static void vRenderHelpOverlay(el15_strip_t *psSt, el15_screen_e eScr, const el15_ui_state_t *psUi)
{
    vEl15StripDimRect(psSt, 0, 22, 320, 128);

    const int16_t px = 4, py = 23, pw = 312, ph = 125;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 19, COL_BLUE_BG);

    el15_help_card_t sCard;
    if (psUi->u8HelpPage == 1U) {
        vResolveFocusHelp(eScr, psUi, &sCard);
    } else {
        sCard.pcTitle = "GLOBAL KEYS & SCPI";
        sCard.pcBody  = "⚙: MENU      Hold 1s: HELP\n⌂: Active    Hold 1s: LCD Sleep\n⏻: Load OFF  Hold 1s: Key Lock\n↩: 1 lvl up  Popover: Abort\nSCPI: SYST:HELP:TOP? / SYNT?";
    }

    vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 4), sCard.pcTitle, COL_TEXT, el15FONT_MD);
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 8), (int16_t)(py + 4),
                          (psUi->u8HelpPage == 1U) ? "HELP 1/2" : "HELP 2/2", COL_KEY, el15FONT_MD);
    const char *p = sCard.pcBody;
    for (int i = 0; i < 5 && p && *p; i++) {
        char acLn[44];
        size_t k = 0U;
        while (*p && *p != '\n' && k + 1U < sizeof(acLn)) acLn[k++] = *p++;
        acLn[k] = '\0';
        if (*p == '\n') p++;
        uint16_t col = (i == 4) ? COL_CYAN : ((i == 3) ? COL_MUTED : COL_TEXT);
        vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 23 + i * 16), acLn, col, el15FONT_MD);
    }
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 19),
                           (psUi->u8HelpPage == 2U) ? "◀▶ Page 1/2  OK SCPI  ↩ Close"
                                                    : "◀▶ Page 2/2  OK/↩ Close",
                           COL_KEY, el15FONT_MD);
}

// ###################################### PUBLIC DISPATCH ########################################

static const char *pcScreenTopTag(el15_screen_e eScr, const el15_ctrl_t *psCtrl,
                                  uint16_t *pu16Bg, uint16_t *pu16Fg)
{
    switch (eScr) {
    case el15SCR_MAIN:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "IDLE";
    case el15SCR_MODE:       *pu16Bg = COL_GOOD_BG; *pu16Fg = COL_TEXT; return "MODE";
    case el15SCR_LOAD:       *pu16Bg = u16FuncPillBg(psCtrl->func, pu16Fg); return pcFuncTag(psCtrl->func);
    case el15SCR_PLOT:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "PLOT";
    case el15SCR_BATT:       *pu16Bg = COL_WARN;    *pu16Fg = COL_DARK; return "BATT";
    case el15SCR_FAULT:      *pu16Bg = COL_CRIT;    *pu16Fg = COL_TEXT; return pcFuncTag(psCtrl->func);
    case el15SCR_MENU:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "MENU";
    case el15SCR_DCR:        *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "DCR";
    case el15SCR_PROT:       *pu16Bg = COL_CRIT;    *pu16Fg = COL_TEXT; return "PROT";
    case el15SCR_COMM:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "COMM";
    case el15SCR_DIAG:       *pu16Bg = COL_POW;     *pu16Fg = COL_DARK; return "DIAG";
    case el15SCR_PROFILES:   *pu16Bg = COL_WARN;    *pu16Fg = COL_DARK; return "PROF";
    case el15SCR_SYSTEM:     *pu16Bg = COL_POW;     *pu16Fg = COL_DARK; return "SYS";
    case el15SCR_PROF_EDIT:  *pu16Bg = COL_WARN;    *pu16Fg = COL_DARK; return "EDIT";
    case el15SCR_SCPI_HELP:  *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "HELP";
    case el15SCR_SCPI_TOPIC: *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "SCPI";
    default:                 *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "IDLE";
    }
}

void vEl15UiRenderTopBarOnly(const el15_ui_state_t *psUi,
                             const el15_ctrl_t *psCtrl,
                             uint16_t *pu16StripBuf,
                             el15_strip_flush_fn pfFlush,
                             void *pvUd)
{
    if (!psUi || !psCtrl || !pu16StripBuf || !pfFlush) return;
    el15_screen_e eScr = el15_safety_is_tripped(&psCtrl->safety) ? el15SCR_FAULT : psUi->eScreen;
    uint16_t u16Bg = COL_CYAN, u16Fg = COL_DARK;
    const char *pcTag = pcScreenTopTag(eScr, psCtrl, &u16Bg, &u16Fg);

    // Top bar occupies y = 0..21 (22 rows -> 2 strips: 0..15 and 16..21)
    for (int16_t y = 0; y < 22; y = (int16_t)(y + (int16_t)el15STRIP_H)) {
        int16_t sh = (int16_t)el15STRIP_H;
        if (y + sh > 22) sh = (int16_t)(22 - y);
        el15_strip_t sSt = { pu16StripBuf, (int16_t)el15LCD_W, y, sh };
        vEl15StripFill(&sSt, COL_BG);
        vDrawTopBar(&sSt, pcTag, u16Bg, u16Fg, psCtrl);
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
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
    uint16_t u16Bg = COL_CYAN, u16Fg = COL_DARK;
    const char *pcTag = pcScreenTopTag(eScr, psCtrl, &u16Bg, &u16Fg);

    if (eScr == el15SCR_PLOT) {
        vPreparePlotCache(psUi, psHist);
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
            vEl15StripRect(&sSt, 0, 150, 320, 20, u16Tbg);
            vEl15StripRect(&sSt, 0, 150, 320, 1, u16Tfg);
            vEl15StripTextCenterAa(&sSt, 160, 152, psUi->pcToast, u16Tfg, el15FONT_MD);
        }
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
}
