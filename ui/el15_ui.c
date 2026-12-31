// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap 18-screen strip UI renderer (320x170 RGB565)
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
    static const char *const apc[9] = { "MAIN", "CC", "CV", "CR", "CP", "BATT", "DCR", "TRAN", "LIST" };
    return (u8M < 9U) ? apc[u8M] : "MAIN";
}

static __attribute__((noinline)) void vDrawPill(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h,
                      uint16_t u16Bg, uint16_t u16Fg, const char *pcLabel)
{
    vEl15StripRoundRect(psSt, x, y, w, h, u16Bg);
    vEl15StripTextCenterAa(psSt, (int16_t)(x + w / 2), (int16_t)(y + (h - 15) / 2), pcLabel, u16Fg, el15FONT_MD);
}

// Borderless elevated card when idle; crisp cyan outline + 3 px accent bar ONLY when focused
static __attribute__((noinline)) void vDrawFocusCard(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h,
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
static __attribute__((noinline)) void vDrawScrollbar(el15_strip_t *psSt, int16_t x, int16_t y, int16_t h,
                                                     uint8_t u8Vis, uint8_t u8Total, uint8_t u8Top)
{
    if (u8Total <= u8Vis) return;
    vEl15StripRect(psSt, x, y, 3, h, COL_GRID);
    int16_t thH = (int16_t)((h * (int16_t)u8Vis) / (int16_t)u8Total);
    if (thH < 12) thH = 12;
    int16_t thY = (int16_t)(y + ((h - thH) * (int16_t)u8Top) / (int16_t)(u8Total - u8Vis));
    vEl15StripRect(psSt, x, thY, 3, thH, COL_SEL);
}

static __attribute__((noinline)) void vDrawListRow(el15_strip_t *psSt, int16_t y, int16_t h, uint8_t u8Idx, bool bSel)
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
    vEl15StripTextAa(psSt, i16Bx, 3, "BLE", psCtrl->bBtEnabled ? COL_CYAN : COL_DIM, el15FONT_MD);
    i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa("BLE", el15FONT_MD) + 5);
    const char *pcSense = psCtrl->bRemoteSense ? "4W" : "2W";
    vEl15StripTextAa(psSt, i16Bx, 3, pcSense, psCtrl->bRemoteSense ? COL_VOLT : COL_MUTED, el15FONT_MD);
    i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa(pcSense, el15FONT_MD) + 5);

    bool bFault = bEl15SafetyIsTripped(&psCtrl->sSafety);
    if (bFault) {
        vDrawPill(psSt, i16Bx, 2, 34, 18, COL_CRIT, COL_TEXT, "FLT");
        i16Bx = (int16_t)(i16Bx + 38);
    } else if (psCtrl->bLoadOn) {
        vDrawPill(psSt, i16Bx, 2, 28, 18, COL_GOOD_BG, COL_DARK, "ON");
        i16Bx = (int16_t)(i16Bx + 32);
    } else {
        vEl15StripTextAa(psSt, i16Bx, 3, "OFF", COL_DIM, el15FONT_MD);
        i16Bx = (int16_t)(i16Bx + i16El15StripMeasureAa("OFF", el15FONT_MD) + 5);
    }

    if (psCtrl->bPanelLocked) {
        vDrawPill(psSt, i16Bx, 2, 34, 18, COL_WARN_BG, COL_WARN, "LCK");
        i16Bx = (int16_t)(i16Bx + 38);
    }
    if (psCtrl->bDiagUnlocked) {
        vDrawPill(psSt, i16Bx, 2, 26, 18, COL_WARN, COL_DARK, "DG");
    }

    uint8_t u8Fan = psCtrl->sMeas.u8FanSpeed;
    for (int16_t i = 0; i < 4; i++) {
        int16_t bh = (int16_t)(5 + i * 3);
        bool bLit = ((uint8_t)(i + 1) <= u8Fan);
        uint16_t col = bLit ? ((i < 2) ? COL_GOOD : COL_WARN) : COL_FAN_OFF;
        vEl15StripRect(psSt, (int16_t)(244 + i * 4), (int16_t)(18 - bh), 3, bh, col);
    }
    xEl15FmtF(acTmp, sizeof(acTmp), psCtrl->sMeas.fTemp_degC, 1U, "°C");
    vEl15StripTextRightAa(psSt, 316, 3, acTmp, COL_TEXT, el15FONT_MD);
}

// Physical-symbol keycap footer (20 px, Md10x16 proportional, evenly spaced & centered)
// Spec format: tab-delimited pairs "K0\tL0\tK1\tL1..." (up to 4 pairs)
static __attribute__((noinline)) void vDrawFooter(el15_strip_t *psSt, const char *pcSpec)
{
    vEl15StripRect(psSt, 0, 150, 320, 20, COL_BAR);
    if (!pcSpec || !pcSpec[0]) return;

    char acBuf[80];
    size_t xN = 0U;
    while (pcSpec[xN] && xN + 1U < sizeof(acBuf)) { acBuf[xN] = pcSpec[xN]; xN++; }
    acBuf[xN] = '\0';

    const char *apcK[4] = { NULL, NULL, NULL, NULL };
    const char *apcL[4] = { NULL, NULL, NULL, NULL };
    int iCount = 0;
    char *p = acBuf;
    while (*p && iCount < 4) {
        apcK[iCount] = p;
        while (*p && *p != '\t') p++;
        if (*p == '\t') {
            *p++ = '\0';
            apcL[iCount] = p;
            while (*p && *p != '\t') p++;
            if (*p == '\t') *p++ = '\0';
        }
        if (apcK[iCount][0]) iCount++;
    }

    int16_t ai16Kw[4] = { 0, 0, 0, 0 };
    int16_t ai16Lw[4] = { 0, 0, 0, 0 };
    int16_t i16SumW = 0;
    for (int i = 0; i < iCount; i++) {
        ai16Kw[i] = i16El15StripMeasureAa(apcK[i], el15FONT_MD);
        ai16Lw[i] = (apcL[i] && apcL[i][0]) ? i16El15StripMeasureAa(apcL[i], el15FONT_MD) : 0;
        i16SumW = (int16_t)(i16SumW + ai16Kw[i] + (ai16Lw[i] > 0 ? (5 + ai16Lw[i]) : 0));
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

    for (int i = 0; i < iCount; i++) {
        vEl15StripTextAa(psSt, x, 152, apcK[i], COL_KEY, el15FONT_MD);
        x = (int16_t)(x + ai16Kw[i] + 5);
        if (ai16Lw[i] > 0) {
            vEl15StripTextAa(psSt, x, 152, apcL[i], COL_FOOTER, el15FONT_MD);
            x = (int16_t)(x + ai16Lw[i] + i16Gap);
        }
    }
}

// ###################################### 1. MAIN / STANDBY ######################################

static __attribute__((noinline)) void vRenderMain(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8F = psUi->u8Focus % 2U;

    // Borderless hero voltmeter card (y=23..80, 58 px)
    vEl15StripRoundRect(psSt, 4, 23, 312, 58, COL_CARD);
    vEl15StripRect(psSt, 4, 27, 3, 50, COL_VOLT);
    vEl15StripTextAa(psSt, 13, 26, "VOLTMETER", COL_MUTED, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fVolt_V, 3U, " V");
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
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOvp_V, 0U, "V");
    vEl15StripTextAa(psSt, 56, 125, acBuf, COL_VOLT, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOcp_A, 1U, "A");
    vEl15StripTextAa(psSt, 116, 125, acBuf, COL_CYAN, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOpp_W, 0U, "W");
    vEl15StripTextAa(psSt, 192, 125, acBuf, COL_POW, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOtp_degC, 0U, "°C");
    vEl15StripTextRightAa(psSt, 308, 125, acBuf, COL_WARN, el15FONT_MD);

    vDrawFooter(psSt, (u8F == 0U)
                ? "▲▼\tFocus\t◀▶\tSlot\tOK\tLoad\t⚙\tMenu"
                : "▲▼\tFocus\tOK\tOxP\t↩\tMode\t⚙\tMenu");
}

// ###################################### 2. HOME CC/CV/CR/CP (Symmetric 3x39 px Grid) ###########

// #6: Shared timer display helpers (elapsed vs active/configured SOUR:TIM countdown)
static __attribute__((noinline)) uint32_t u32TimerDisp_s(const el15_ctrl_t *psCtrl)
{
    return psCtrl->bLoadOn ? ((psCtrl->u32TimerRem_ms + 999UL) / 1000UL)
                           : (psCtrl->u32TimerDur_ms / 1000UL);
}

static __attribute__((noinline)) uint16_t u16FmtClockOrTimer(char *pcBuf, size_t xCap,
                                                             const el15_ctrl_t *psCtrl)
{
    bool bTim = (psCtrl->u32TimerDur_ms > 0U);
    uint32_t u32S = bTim ? u32TimerDisp_s(psCtrl) : (uint32_t)psCtrl->sMeas.fElapsed_s;
    snprintf(pcBuf, xCap, "%s%02u:%02u:%02u", bTim ? "T" : "",
             (unsigned)(u32S / 3600UL), (unsigned)((u32S / 60UL) % 60UL), (unsigned)(u32S % 60UL));
    return bTim ? COL_POW : COL_TEXT;
}

static __attribute__((noinline)) void vRenderLoad(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    // Equal-height 3-row grid: y = 23, 66, 109 (39 px tall each in BOTH columns!)
    // Left hero column: 164 px (x=4..167); Right control column: 144 px (x=172..315)
    const int16_t ay[3]       = { 23, 66, 109 };
    const char *const albl[3] = { "V", "I", "P" };
    const uint16_t acol[3]    = { COL_VOLT, COL_CYAN, COL_POW };
    const float aval[3]       = { psCtrl->sMeas.fVolt_V, psCtrl->sMeas.fCurr_A, psCtrl->sMeas.fPow_W };
    const char *const au[3]   = { "V", "A", "W" };

    for (int i = 0; i < 3; i++) {
        vEl15StripRoundRect(psSt, 4, ay[i], 164, 39, COL_CARD);
        vEl15StripRect(psSt, 4, (int16_t)(ay[i] + 4), 3, 31, acol[i]);
        vEl15StripTextAa(psSt, 10, (int16_t)(ay[i] + 3), albl[i], COL_MUTED, el15FONT_MD);
        uint8_t u8Dec = (i == 1 && aval[i] < 10.0f) ? 4U : ((i == 2 && aval[i] >= 100.0f) ? 2U : 3U);
        xEl15FmtF(acBuf, sizeof(acBuf), aval[i], u8Dec, au[i]);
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

    if (psCtrl->eFunc == EL15_FUNC_CURR) {
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fCurr_A, 3U, "A");
    } else if (psCtrl->eFunc == EL15_FUNC_VOLT) {
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fVolt_V, 2U, "V");
    } else if (psCtrl->eFunc == EL15_FUNC_RES) {
        uint8_t u8Rd = (psCtrl->fRes_Ohm >= 100.0f) ? 0U : ((psCtrl->fRes_Ohm >= 10.0f) ? 1U : 2U);
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fRes_Ohm, u8Rd, "Ω");
    } else {
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fPow_W, 2U, "W");
    }
    if (bConf) {
        vEl15StripTextRightAa(psSt, 310, 42, acBuf, COL_VOLT, el15FONT_MD);
    } else {
        vEl15StripTextRightAa(psSt, 311, 35, acBuf, COL_TEXT, el15FONT_LG);
    }

    // Row 2 Right (144x39): PLOT▶ + hollow-zero 00:00:00 (or T%02u:%02u:%02u if Auto Timer armed)
    vDrawFocusCard(psSt, 172, 66, 144, 39, (u8F == 1U), false);
    uint16_t u16ClkCol = u16FmtClockOrTimer(acBuf, sizeof(acBuf), psCtrl);
    vEl15StripTextAa(psSt, 178, 68, "PLOT▶", (u8F == 1U) ? COL_SEL : COL_CYAN, el15FONT_MD);
    vEl15StripTextRightAa(psSt, 311, 68, acBuf, u16ClkCol, el15FONT_MD);

    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fCharge_Ah, 2U, "Ah");
    vEl15StripTextAa(psSt, 178, 86, acBuf, COL_GOOD, el15FONT_MD);
    if (isfinite(psCtrl->sMeas.fRes_Ohm)) {
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fRes_Ohm, 1U, "Ω");
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- Ω");
    }
    vEl15StripTextRightAa(psSt, 311, 86, acBuf, COL_MUTED, el15FONT_MD);

    // Row 3 Right (144x39): Unit-only OxP limits in Md10x16
    vDrawFocusCard(psSt, 172, 109, 144, 39, (u8F == 2U), false);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOvp_V, 0U, "V");
    vEl15StripTextAa(psSt, 178, 111, acBuf, COL_VOLT, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOcp_A, 1U, "A");
    vEl15StripTextRightAa(psSt, 311, 111, acBuf, COL_CYAN, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOpp_W, 0U, "W");
    vEl15StripTextAa(psSt, 178, 129, acBuf, COL_POW, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sSafety.sCfg.fOtp_degC, 0U, "°C");
    vEl15StripTextRightAa(psSt, 311, 129, acBuf, COL_WARN, el15FONT_MD);

    char acFoot[64];
    const char *pcOkLbl = (u8F == 0U) ? "Edit" : ((u8F == 1U) ? "Plot" : "OxP");
    snprintf(acFoot, sizeof(acFoot), "▲▼\tFocus\tOK\t%s\t↩\tMode\t⏻\tLoad", pcOkLbl);
    vDrawFooter(psSt, acFoot);
}

static __attribute__((noinline)) void vDrawHeroViCard(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w,
                                                      uint16_t u16Col, const char *pcLbl,
                                                      float fVal, uint8_t u8Dec, const char *pcUnit)
{
    char acBuf[24];
    vEl15StripRoundRect(psSt, x, y, w, 47, COL_CARD);
    vEl15StripRect(psSt, x, (int16_t)(y + 4), 3, 39, u16Col);
    vEl15StripTextAa(psSt, (int16_t)(x + 8), (int16_t)(y + 2), pcLbl, COL_MUTED, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), fVal, u8Dec, pcUnit);
    vEl15StripTextRightAa(psSt, (int16_t)(x + w - 6), (int16_t)(y + 19), acBuf, u16Col, el15FONT_LG);
}

static __attribute__((noinline)) void vDrawValCard(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h,
                                                   bool bFocused, int16_t i16TopDy, int16_t i16BotDy,
                                                   const char *pcTop, uint16_t u16TopCol,
                                                   const char *pcBot, uint16_t u16BotCol)
{
    vDrawFocusCard(psSt, x, y, w, h, bFocused, true);
    int16_t cx = (int16_t)(x + w / 2);
    vEl15StripTextCenterAa(psSt, cx, (int16_t)(y + i16TopDy), pcTop, u16TopCol, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, cx, (int16_t)(y + i16BotDy), pcBot, u16BotCol, el15FONT_MD);
}

// ###################################### 3. HOME BATT (Borderless Flat Cards) ###################

static __attribute__((noinline)) void vRenderBatt(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 4U;

    vDrawHeroViCard(psSt, 4,   23, 154, COL_VOLT, "VOLT", psCtrl->sMeas.fVolt_V, 3U, "V");
    vDrawHeroViCard(psSt, 162, 23, 154, COL_CYAN, "CURR", psCtrl->sMeas.fCurr_A,
                    (psCtrl->sMeas.fCurr_A < 10.0f) ? 4U : 3U, "A");

    vEl15StripRoundRect(psSt, 4, 73, 312, 23, COL_BAR);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fCharge_Ah, 3U, "Ah");
    vEl15StripTextAa(psSt, 10, 77, acBuf, COL_GOOD, el15FONT_MD);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fEnergy_Wh, 2U, "Wh");
    vEl15StripTextCenterAa(psSt, 160, 77, acBuf, COL_POW, el15FONT_MD);
    uint16_t u16ClkCol = u16FmtClockOrTimer(acBuf, sizeof(acBuf), psCtrl);
    vEl15StripTextRightAa(psSt, 310, 77, acBuf, u16ClkCol, el15FONT_MD);

    bool bOcpConf = (psCtrl->fBatt_A > psCtrl->sSafety.sCfg.fOcp_A + 1e-5f);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fBatt_A, 2U, "A");
    vDrawValCard(psSt, 4, 99, 75, 49, (u8F == 0U), 5, 26,
                 bOcpConf ? ">OCP!" : "DISCH", bOcpConf ? COL_CRIT : ((u8F == 0U) ? COL_SEL : COL_MUTED),
                 acBuf, bOcpConf ? COL_CRIT : COL_CYAN);

    bool bOvpConf = (psCtrl->fBattCutoff_V > psCtrl->sSafety.sCfg.fOvp_V + 1e-5f);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fBattCutoff_V, 2U, "V");
    vDrawValCard(psSt, 83, 99, 75, 49, (u8F == 1U), 5, 26,
                 bOvpConf ? ">OVP!" : "CUTOFF", bOvpConf ? COL_CRIT : ((u8F == 1U) ? COL_SEL : COL_MUTED),
                 acBuf, bOvpConf ? COL_CRIT : COL_VOLT);

    vDrawValCard(psSt, 162, 99, 75, 49, (u8F == 2U), 5, 26,
                 "Ah/Wh", (u8F == 2U) ? COL_SEL : COL_MUTED, "RESET", COL_CRIT);
    vDrawValCard(psSt, 241, 99, 75, 49, (u8F == 3U), 5, 26,
                 "TREND", (u8F == 3U) ? COL_SEL : COL_MUTED, "PLOT▶", COL_CYAN);

    static const char *const apcOk[4] = { "Edit", "Cutoff", "Reset", "Plot" };
    char acFoot[64];
    snprintf(acFoot, sizeof(acFoot), "◀▶\tFocus\tOK\t%s\t↩\tMode\t⏻\tRun", apcOk[u8F]);
    vDrawFooter(psSt, acFoot);
}

// ###################################### 4. HOME DCR (Borderless Flat Cards) ####################

static __attribute__((noinline)) void vRenderDcr(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    vEl15StripRoundRect(psSt, 4, 23, 312, 62, COL_CARD);
    vEl15StripRect(psSt, 4, 27, 3, 54, COL_CYAN);
    vEl15StripTextAa(psSt, 13, 26, "INTERNAL RESIST.", COL_MUTED, el15FONT_MD);
    char acV[16];
    xEl15FmtF(acV, sizeof(acV), psCtrl->sMeas.fVolt_V, 3U, "V");
    snprintf(acBuf, sizeof(acBuf), "Voc %s", acV);
    vEl15StripTextRightAa(psSt, 309, 26, acBuf, COL_VOLT, el15FONT_MD);
    vEl15StripTextAa(psSt, 13, 64, "260ms 2-Pulse", COL_DIM, el15FONT_MD);
    if (isfinite(psCtrl->sMeas.fDcr_Ohm)) {
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fDcr_Ohm * 1000.0f, 1U, " mΩ");
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- mΩ");
    }
    vEl15StripTextRightAa(psSt, 308, 49, acBuf, COL_TEXT, el15FONT_XL);

    bool bI1Conf = (psCtrl->fDcrI1_A > psCtrl->sSafety.sCfg.fOcp_A + 1e-5f);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fDcrI1_A, 2U, " A");
    vDrawValCard(psSt, 4, 89, 100, 59, (u8F == 0U), 7, 32,
                 bI1Conf ? "I1 >OCP!" : "I1 LOW", bI1Conf ? COL_CRIT : ((u8F == 0U) ? COL_SEL : COL_MUTED),
                 acBuf, bI1Conf ? COL_CRIT : COL_CYAN);

    bool bI2Conf = (psCtrl->fDcrI2_A > psCtrl->sSafety.sCfg.fOcp_A + 1e-5f);
    xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->fDcrI2_A, 2U, " A");
    vDrawValCard(psSt, 110, 89, 100, 59, (u8F == 1U), 7, 32,
                 bI2Conf ? "I2 >OCP!" : "I2 HIGH", bI2Conf ? COL_CRIT : ((u8F == 1U) ? COL_SEL : COL_MUTED),
                 acBuf, bI2Conf ? COL_CRIT : COL_GOOD);

    vDrawValCard(psSt, 216, 89, 100, 59, (u8F == 2U), 7, 32,
                 "PULSE", (u8F == 2U) ? COL_SEL : COL_MUTED, "RUN ▶", COL_WARN);

    static const char *const apcOk[3] = { "Edit (I1)", "Edit (I2)", "Run Pulse" };
    char acFoot[64];
    snprintf(acFoot, sizeof(acFoot), "◀▶\tFocus\tOK\t%s\t↩\tMode", apcOk[u8F]);
    vDrawFooter(psSt, acFoot);
}

static __attribute__((noinline)) void vDrawHeroViState(el15_strip_t *psSt, const el15_ctrl_t *psCtrl,
                                                       const char *pcTop, uint16_t u16TopCol,
                                                       const char *pcPill, uint16_t u16PBg, uint16_t u16PFg,
                                                       bool bStateFocused)
{
    vDrawHeroViCard(psSt, 4,   23, 118, COL_VOLT, "VOLT", psCtrl->sMeas.fVolt_V, 3U, "V");
    vDrawHeroViCard(psSt, 126, 23, 118, COL_CYAN, "CURR", psCtrl->sMeas.fCurr_A,
                    (psCtrl->sMeas.fCurr_A < 10.0f) ? 4U : 3U, "A");
    if (bStateFocused) {
        vEl15StripRoundCard(psSt, 248, 23, 68, 47, COL_CARD_HI, COL_SEL);
        vEl15StripRoundCard(psSt, 249, 24, 66, 45, COL_CARD_HI, COL_SEL);
    } else {
        vEl15StripRoundRect(psSt, 248, 23, 68, 47, COL_CARD);
    }
    vEl15StripTextCenterAa(psSt, 282, 26, pcTop, u16TopCol, el15FONT_MD);
    vDrawPill(psSt, 252, 45, 60, 20, u16PBg, u16PFg, pcPill);
}

// ###################################### 4b. HOME TRANSIENT (70+ 2x3 Borderless Grid) ###########

static __attribute__((noinline)) void vRenderTran(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 6U;
    el15_tran_mode_e eTm = psCtrl->sTran.eMode;

    static const uint16_t kStBg[3] = { COL_PILL_BG, COL_CYAN, COL_GOOD_BG };
    static const uint16_t kStFg[3] = { COL_MUTED,   COL_DARK, COL_DARK    };
    static const char *const kStLbl[3] = { "OFF", "LVL A", "LVL B" };
    uint8_t u8Lvl = psCtrl->bLoadOn ? psCtrl->sTran.u8ActiveLvl : (uint8_t)EL15_TRAN_LVL_OFF;
    if (u8Lvl > 2U) u8Lvl = 0U;
    char acTim[16];
    const char *pcStTop = "STATE";
    uint16_t u16StTopCol = COL_MUTED;
    if (psCtrl->u32TimerDur_ms > 0U) {
        snprintf(acTim, sizeof(acTim), "T%lus", (unsigned long)u32TimerDisp_s(psCtrl));
        pcStTop = acTim;
        u16StTopCol = COL_POW;
    }
    vDrawHeroViState(psSt, psCtrl, pcStTop, u16StTopCol, kStLbl[u8Lvl], kStBg[u8Lvl], kStFg[u8Lvl], false);

    char acBuf[20];
    bool bZero = (psCtrl->sTran.fLevelA_A <= 0.0f && psCtrl->sTran.fLevelB_A <= 0.0f);
    bool bAC   = bZero || (psCtrl->sTran.fLevelA_A > psCtrl->sSafety.sCfg.fOcp_A + 1e-5f);
    bool bBC   = bZero || (psCtrl->sTran.fLevelB_A > psCtrl->sSafety.sCfg.fOcp_A + 1e-5f);
    static const char *const kTmLbl[3] = { "CONT", "PULSE", "TOGG" };

    for (uint8_t i = 0U; i < 6U; i++) {
        const char *pcT = "TREND", *pcB = "PLOT ▶";
        uint16_t u16Tc = (i == u8F) ? COL_SEL : COL_MUTED;
        uint16_t u16Bc = COL_CYAN;
        if (i == 0U) {
            pcT = "MODE"; pcB = kTmLbl[(uint8_t)eTm % 3U]; u16Bc = COL_POW;
        } else if (i == 1U || i == 2U) {
            bool bC = (i == 1U) ? bAC : bBC;
            xEl15FmtF(acBuf, sizeof(acBuf), (i == 1U) ? psCtrl->sTran.fLevelA_A : psCtrl->sTran.fLevelB_A, 3U, "A");
            pcT = bC ? (bZero ? "I=0!" : ">OCP!") : ((i == 1U) ? "LVL A" : "LVL B");
            pcB = acBuf;
            if (bC) u16Tc = COL_CRIT;
            u16Bc = bC ? COL_CRIT : ((i == 1U) ? COL_CYAN : COL_GOOD);
        } else if (i == 3U) {
            if (eTm == EL15_TRAN_CONT) {
                xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sTran.fFreq_Hz, (psCtrl->sTran.fFreq_Hz >= 100.0f) ? 0U : 1U, "Hz");
                pcT = "FREQ"; pcB = acBuf; u16Bc = COL_TEXT;
            } else if (eTm == EL15_TRAN_PULS) {
                float fPw = psCtrl->sTran.fPwidth_s;
                xEl15FmtF(acBuf, sizeof(acBuf), (fPw < 1.0f) ? (fPw * 1000.0f) : fPw, (fPw < 1.0f) ? 0U : 2U, (fPw < 1.0f) ? "ms" : "s");
                pcT = "WIDTH"; pcB = acBuf; u16Bc = COL_TEXT;
            } else {
                pcT = "STEP"; pcB = "TRIG ▶"; u16Bc = psCtrl->bLoadOn ? COL_WARN : COL_DIM;
            }
        } else if (i == 4U) {
            if (eTm == EL15_TRAN_CONT) {
                xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sTran.fDuty_pct, 0U, " %");
                pcT = "DUTY"; pcB = acBuf; u16Bc = COL_VOLT;
            } else if (eTm == EL15_TRAN_PULS) {
                pcT = "PULSE"; pcB = "TRIG ▶"; u16Bc = psCtrl->bLoadOn ? COL_WARN : COL_DIM;
            } else {
                pcT = "LIMITS"; pcB = "OxP ▶"; u16Bc = COL_VOLT;
            }
        }
        vDrawValCard(psSt, (int16_t)(4 + (int16_t)(i % 3U) * 106),
                     (int16_t)(74 + (int16_t)(i / 3U) * 39), 100, 36,
                     (i == u8F), 2, 18, pcT, u16Tc, pcB, u16Bc);
    }
    vDrawFooter(psSt, "▲▼◀▶\tCard\tOK\tEdit/Trig\t↩\tMode\t⏻\tRun");
}

// ###################################### 4c. HOME LIST & TIMER (70+ 2x3 Borderless Grid) ########

static __attribute__((noinline)) void vRenderList(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 7U;
    uint8_t u8Cnt = (psCtrl->sList.u8Count >= 1U && psCtrl->sList.u8Count <= EL15_LIST_MAX_STEPS) ? psCtrl->sList.u8Count : 1U;
    bool bStepInline = !psCtrl->bLoadOn && psUi->sInline.bActive && psUi->sInline.u8Row == 3U && u8F == 3U;
    uint8_t u8Sel = psCtrl->sList.bRunning ? (psCtrl->sList.u8ActiveStep % u8Cnt)
                  : (bStepInline         ? ((uint8_t)(psUi->sInline.i32Draft & 0x0F) % u8Cnt)
                                         : (psUi->u8SubAction % u8Cnt));
    const el15_list_step_t *psS = &psCtrl->sList.asSteps[u8Sel];
    el15_func_e eDispFunc = bStepInline ? (el15_func_e)((psUi->sInline.i32Draft >> 4) & 0x03) : psS->eFunc;
    char acTop[16], acBuf[24];

    // Scan active steps via shared helper (per-step LEVEL highlight + first-bad badge)
    uint8_t u8FirstBad = 0U, u8CurCf = 0U;
    for (uint8_t k = 0U; k < u8Cnt; k++) {
        uint8_t u8Cf = u8El15ListStepConflict(psCtrl, k);
        if (u8Cf != 0U && u8FirstBad == 0U) u8FirstBad = (uint8_t)(k + 1U);
        if (k == u8Sel) u8CurCf = u8Cf;
    }

    const char *pcTop = "STATE", *pcPill = "IDLE";
    uint16_t u16StTc = (u8F == 6U) ? COL_SEL : COL_MUTED, u16PBg = COL_PILL_BG, u16PFg = COL_MUTED;
    if (psCtrl->sList.bRunning) {
        snprintf(acTop, sizeof(acTop), "S%u/%u", (unsigned)(psCtrl->sList.u8ActiveStep + 1U), (unsigned)u8Cnt);
        float fRem = (float)psCtrl->sList.u32StepRem_ms * 0.001f;
        xEl15FmtF(acBuf, sizeof(acBuf), fRem, (fRem < 100.0f) ? 1U : 0U, "s");
        pcTop = acTop; u16StTc = COL_GOOD; pcPill = acBuf; u16PBg = COL_GOOD_BG; u16PFg = COL_DARK;
    } else if (u8FirstBad != 0U) {
        snprintf(acBuf, sizeof(acBuf), "S%u OxP", (unsigned)u8FirstBad);
        pcTop = "CHECK"; u16StTc = COL_CRIT; pcPill = acBuf; u16PBg = COL_CRIT; u16PFg = COL_TEXT;
    }
    vDrawHeroViState(psSt, psCtrl, pcTop, u16StTc, pcPill, u16PBg, u16PFg, (u8F == 6U));

    for (uint8_t i = 0U; i < 6U; i++) {
        const char *pcT = "DWELL", *pcB = acBuf;
        uint16_t u16Tc = (i == u8F) ? COL_SEL : COL_MUTED;
        uint16_t u16Bc = COL_TEXT;
        if (i == 0U) {
            pcT = "STEPS"; snprintf(acBuf, sizeof(acBuf), "%u", (unsigned)u8Cnt); u16Bc = COL_CYAN;
        } else if (i == 1U) {
            pcT = "REPEAT";
            uint16_t u16R = psCtrl->sList.u16Repeat;
            if (psCtrl->sList.bRunning) {
                if (u16R) snprintf(acBuf, sizeof(acBuf), "C%u/%u", (unsigned)psCtrl->sList.u16ActiveCyc, (unsigned)u16R);
                else      snprintf(acBuf, sizeof(acBuf), "C%u/INF", (unsigned)psCtrl->sList.u16ActiveCyc);
            } else if (u16R) {
                snprintf(acBuf, sizeof(acBuf), "%ux", (unsigned)u16R);
            } else {
                pcB = "INF";
            }
            u16Bc = COL_VOLT;
        } else if (i == 2U) {
            pcT = "TIMER";
            if (psCtrl->u32TimerDur_ms == 0U) { pcB = "OFF"; u16Bc = COL_MUTED; }
            else                              { snprintf(acBuf, sizeof(acBuf), "%lus", (unsigned long)u32TimerDisp_s(psCtrl)); u16Bc = COL_POW; }
        } else if (i == 3U) {
            pcT = "STEP #";
            snprintf(acBuf, sizeof(acBuf), bStepInline ? "◀ S%u %s ▶" : "S%u %s",
                     (unsigned)(u8Sel + 1U), pcFuncTag(eDispFunc));
            if (bStepInline) u16Tc = COL_WARN;
            u16Bc = bStepInline ? COL_WARN : COL_GOOD;
        } else if (i == 4U) {
            static const char *const kU[4] = { "A", "V", "Ω", "W" };
            pcT = (u8CurCf == 2U) ? "ERR!" : ((u8CurCf == 1U) ? ">OxP!" : "LEVEL");
            xEl15FmtF(acBuf, sizeof(acBuf), psS->fLevel, (psS->eFunc == EL15_FUNC_CURR) ? 2U : 1U, kU[(uint8_t)psS->eFunc & 3U]);
            if (u8CurCf != 0U) { u16Tc = COL_CRIT; u16Bc = COL_CRIT; }
            else               { u16Bc = COL_CYAN; }
        } else {
            uint32_t u32Ms = psS->u32Dwell_ms;
            bool bMs = (u32Ms < 1000UL);
            xEl15FmtF(acBuf, sizeof(acBuf), bMs ? (float)u32Ms : ((float)u32Ms * 0.001f), bMs ? 0U : 1U, bMs ? "ms" : "s");
        }
        vDrawValCard(psSt, (int16_t)(4 + (int16_t)(i % 3U) * 106),
                     (int16_t)(74 + (int16_t)(i / 3U) * 39), 100, 36,
                     (i == u8F), 2, 18, pcT, u16Tc, pcB, u16Bc);
    }
    const char *pcFoot = "▲▼◀▶\tCard\tOK\tEdit\t↩\tMode\t⏻\tRun";
    if (bStepInline) {
        pcFoot = "◀▶\tStep\t▲▼\tMode\tOK\tSet\t↩\tEsc";
    } else if (u8F == 6U) {
        pcFoot = (u8FirstBad != 0U && !psCtrl->sList.bRunning)
                 ? "OK\tProt\tHoldOK\tPlot\t↩\tMode"
                 : "OK\tPlot\tHoldOK\tProt\t↩\tMode";
    } else if (!psCtrl->sList.bRunning && u8F == 3U) {
        pcFoot = "OK\tStep\tHoldOK\tCC-CP\t↩\tMode\t⏻\tRun";
    }
    vDrawFooter(psSt, pcFoot);
}

// ###################################### 5. MENU 2x4 GRID (Borderless Vector Tiles) #############

// Compact vector bytecode for the 8 MENU icons: op 0=rect, 1=line, 2=muted rect, 3=outline
static void vDrawMenuIcon(el15_strip_t *psSt, uint8_t u8Idx, int16_t cx, int16_t y, uint16_t u16Col)
{
    typedef struct { int8_t op, a, b, c, d; } ico_op_t;
    static const ico_op_t kOps[] = {
        // 0: MODE (lightning bolt, 0..4)
        { 1,  2,  0, -5,  8 }, { 1,  3,  0, -4,  8 }, { 0, -5,  8, 11,  2 },
        { 1,  4,  8, -2, 16 }, { 1,  5,  8, -1, 16 },
        // 1: PROTECT (shield, 5..11)
        { 1,  0,  0,  7,  3 }, { 1,  0,  0, -7,  3 }, { 0, -7,  3,  2,  7 },
        { 0,  6,  3,  2,  7 }, { 1, -7, 10,  0, 16 }, { 1,  7, 10,  0, 16 }, { 0, -1,  5,  3,  5 },
        // 2: GRAPHS (waveform pulse, 12..16)
        { 0,-10, 12,  5,  2 }, { 1, -5, 12, -2,  2 }, { 1, -2,  2,  2, 14 },
        { 1,  2, 14,  5,  7 }, { 0,  5,  7,  6,  2 },
        // 3: PROFILES (stacked bars, 17..19)
        { 0, -8,  2, 16,  3 }, { 0, -8,  7, 16,  3 }, { 0, -8, 12, 11,  3 },
        // 4: SENSE (4W Kelvin terminals, 20..25)
        { 0, -9,  2,  4,  4 }, { 0,  5,  2,  4,  4 }, { 0, -5,  3, 10,  2 },
        { 0, -9, 11,  4,  4 }, { 0,  5, 11,  4,  4 }, { 0, -5, 12, 10,  2 },
        // 5: COMM (wireless bars, 26..28)
        { 0, -7, 11,  4,  4 }, { 0, -1,  7,  3,  8 }, { 0,  4,  3,  3, 12 },
        // 6: SYSTEM (3 sliders, 29..34)
        { 2, -9,  3, 18,  2 }, { 0, -5,  1,  4,  6 }, { 2, -9,  9, 18,  2 },
        { 0,  2,  7,  4,  6 }, { 2, -9, 14, 18,  2 }, { 0, -2, 12,  4,  5 },
        // 7: DIAG (IC chip, 35..40)
        { 3, -6,  3, 12, 11 }, { 0, -3,  6,  6,  5 }, { 0, -9,  5,  3,  2 },
        { 0, -9, 10,  3,  2 }, { 0,  6,  5,  3,  2 }, { 0,  6, 10,  3,  2 },
    };
    static const uint8_t kSpan[9] = { 0, 5, 12, 17, 20, 26, 29, 35, 41 };
    uint8_t u8I = (u8Idx < 8U) ? u8Idx : 7U;
    for (uint8_t i = kSpan[u8I]; i < kSpan[u8I + 1U]; i++) {
        const ico_op_t *p = &kOps[i];
        int16_t x0 = (int16_t)(cx + p->a), y0 = (int16_t)(y + p->b);
        if (p->op == 1)      vEl15StripLine(psSt, x0, y0, (int16_t)(cx + p->c), (int16_t)(y + p->d), u16Col);
        else if (p->op == 3) vEl15StripRectOutline(psSt, x0, y0, p->c, p->d, u16Col);
        else                 vEl15StripRect(psSt, x0, y0, p->c, p->d, (p->op == 2) ? COL_MUTED : u16Col);
    }
}

static __attribute__((noinline)) void vRenderMenu(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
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
        case 4U: pcSub = psCtrl->bRemoteSense ? "4-WIRE" : "2-WIRE"; break;
        case 5U: pcSub = "USB/BLE";  break;
        case 6U: pcSub = "Disp/Sys"; break;
        case 7U: pcSub = "IDN/DFU";  break;
        }
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 42), pcSub,
                               (i == 4U && psCtrl->bRemoteSense) ? COL_VOLT : COL_MUTED, el15FONT_MD);
    }
    vDrawFooter(psSt, "▲▼◀▶\tTile\tOK\tOpen\t↩\tBack\tHold⚙\tHelp");
}

// ###################################### 6. MODE SELECTOR (Borderless List) #####################

static __attribute__((noinline)) void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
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

    static const char *const apcCode[8] = { "CC", "CV", "CR", "CP", "BATT", "DCR", "TRAN", "LIST" };
    static const char *const apcName[8] = {
        "Constant Current", "Constant Voltage", "Constant Resist.",
        "Constant Power",   "Battery Capacity", "Internal Resist.",
        "Dynamic Pulse",    "Sequence List"
    };
    static const char *const apcRng[8] = {
        "0-12.0A", "0.1-60V", "0.1-7500Ω", "0-150W", "Ah/CutV", "2-Step mΩ", "0.1-500Hz", "1-16 Steps"
    };
    static const uint16_t au16Bg[8] = {
        COL_GOOD_BG, COL_VOLT, COL_CYAN, COL_POW, COL_WARN, COL_BLUE_DEEP, COL_POW, COL_CYAN
    };
    static const uint16_t au16Fg[8] = {
        COL_DARK, COL_DARK, COL_DARK, COL_DARK, COL_DARK, COL_TEXT, COL_DARK, COL_DARK
    };

    uint8_t u8Sel = psUi->u8Focus % 8U;
    uint8_t u8First = (u8Sel >= 6U) ? (uint8_t)(u8Sel - 5U) : 0U;
    for (uint8_t r = 0U; r < 6U; r++) {
        uint8_t i = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(41 + r * 18);
        vDrawListRow(psSt, y, 17, r, (i == u8Sel));
        vDrawPill(psSt, 10, (int16_t)(y + 1), 42, 15, au16Bg[i], au16Fg[i], apcCode[i]);
        vEl15StripTextAa(psSt, 56, y, apcName[i], COL_TEXT, el15FONT_MD);
        vEl15StripTextRightAa(psSt, 306, y, apcRng[i], COL_MUTED, el15FONT_MD);
    }
    vDrawScrollbar(psSt, 313, 42, 105, 6U, 8U, u8First);
    vDrawFooter(psSt, "▲▼\tMode\tOK\tSelect\t↩\tReturn");
}

// ###################################### 7. GRAPHS V/I/P (Clean Tufte L-Axes) ###################

#define PLOT_X0 34
#define PLOT_Y0 23
#define PLOT_W  252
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

static __attribute__((noinline)) void vPreparePlotCache(const el15_ui_state_t *psUi, const el15_hist_t *psHist)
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
    // Round auto-range ceilings up to whole V / A so top labels match plotted full scale
    s_sPlotCache.i32VTop = ((s_sPlotCache.i32VTop + 9999) / 10000) * 10000;
    s_sPlotCache.i32ITop = ((s_sPlotCache.i32ITop + 9999) / 10000) * 10000;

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

static __attribute__((noinline)) void vRenderPlot(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_hist_t *psHist)
{
    (void)psHist;
    char acBuf[40];
    const int16_t x0 = PLOT_X0, y0 = PLOT_Y0, w = PLOT_W, h = PLOT_H;
    vEl15StripRect(psSt, x0, y0, w, h, COL_PLOT_BG);

    for (int16_t g = 1; g < 5; g++) {
        vEl15StripDashHLine(psSt, (int16_t)(x0 + 1), (int16_t)(y0 + (h * g) / 5), (int16_t)(w - 2), COL_GRID);
    }
    for (int16_t g = 1; g < 6; g++) {
        vEl15StripDashVLine(psSt, (int16_t)(x0 + (w * g) / 6), y0, (int16_t)(h - 1), COL_GRID);
    }
    vEl15StripRect(psSt, x0, y0, 1, h, COL_BORDER);
    vEl15StripRect(psSt, (int16_t)(x0 + w - 1), y0, 1, h, COL_BORDER);
    vEl15StripRect(psSt, x0, (int16_t)(y0 + h - 1), w, 1, COL_BORDER);

    if (!s_sPlotCache.bHasSrc) return;

    const el15_plot_ctrl_t *psPlot = psUi ? psUi->psPlot : NULL;
    uint32_t u32Win_ms = s_sPlotCache.u32Win_ms;
    int32_t i32VTop    = s_sPlotCache.i32VTop;
    int32_t i32ITop    = s_sPlotCache.i32ITop;
    bool bAnyT2        = s_sPlotCache.bAnyT2;

    snprintf(acBuf, sizeof(acBuf), "%ldV", (long)(i32VTop / 10000));
    vEl15StripTextRightAa(psSt, 31, 23, acBuf, COL_VOLT, el15FONT_MD);
    vEl15StripTextRightAa(psSt, 31, 115, "0", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%ldA", (long)(i32ITop / 10000));
    vEl15StripTextAa(psSt, (int16_t)(x0 + w + 3), 23, acBuf, COL_CYAN, el15FONT_MD);
    vEl15StripTextAa(psSt, (int16_t)(x0 + w + 3), 115, "0", COL_MUTED, el15FONT_MD);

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
        uint32_t u32Deci = (psPlot->u32CursorAge_ms + 50U) / 100U;
        snprintf(acBuf, sizeof(acBuf), "-%lu.%lus%s %s", (unsigned long)(u32Deci / 10U),
                 (unsigned long)(u32Deci % 10U), pcLim, bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, (int16_t)(px + 6), (int16_t)(py + 3), acBuf, COL_TEXT, el15FONT_MD);
        if (psCur->bValid) {
            float fV = (float)psCur->i32VAvg_100uV * 1e-4f;
            float fI = (float)psCur->i32IAvg_100uA * 1e-4f;
            float fP = fV * fI;
            xEl15FmtF(acBuf, sizeof(acBuf), fV, 3U, " V");
            vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 20), acBuf, COL_VOLT, el15FONT_MD);
            xEl15FmtF(acBuf, sizeof(acBuf), fI, (fI < 10.0f) ? 4U : 3U, " A");
            vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 36), acBuf, COL_CYAN, el15FONT_MD);
            xEl15FmtF(acBuf, sizeof(acBuf), fP, (fP >= 100.0f) ? 1U : 2U, " W");
            vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 52), acBuf, COL_POW, el15FONT_MD);
        }
        vDrawPill(psSt, 34, 132, 48, 16, COL_WARN, COL_DARK, "HOLD");
        snprintf(acBuf, sizeof(acBuf), "%us | %s", (unsigned)(u32Win_ms / 1000U), bAnyT2 ? "T2" : "T1");
        vEl15StripTextAa(psSt, 88, 132, acBuf, COL_TEXT, el15FONT_MD);
        vDrawFooter(psSt, "▲▼\tZoom\t◀▶\tPan\t↩\tLive");
    } else {
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fVolt_V, 2U, " V");
        vEl15StripTextAa(psSt, 34, 132, acBuf, COL_VOLT, el15FONT_MD);
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fCurr_A, 2U, " A");
        vEl15StripTextAa(psSt, 102, 132, acBuf, COL_CYAN, el15FONT_MD);
        xEl15FmtF(acBuf, sizeof(acBuf), psCtrl->sMeas.fPow_W, 1U, " W");
        vEl15StripTextAa(psSt, 170, 132, acBuf, COL_POW, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%us LIVE", (unsigned)(u32Win_ms / 1000U));
        vDrawPill(psSt, 240, 132, 74, 16, COL_PILL_BG, COL_TEXT, acBuf);
        vDrawFooter(psSt, "▲▼\tWin\tOK\tHold\t◀\tPan\t↩\tBack");
    }
}

// ###################################### 8. PROTECT CONFIG (Borderless + Dual Md10x16) ##########

static __attribute__((noinline)) void vRenderProtect(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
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
        if (i == 0U)      { xEl15FmtF(acVal, sizeof(acVal), psCtrl->sSafety.sCfg.fOvp_V, 1U, " V");  u16Vc = COL_VOLT; }
        else if (i == 1U) { xEl15FmtF(acVal, sizeof(acVal), psCtrl->sSafety.sCfg.fOcp_A, 1U, " A");  u16Vc = COL_CYAN; }
        else if (i == 2U) { xEl15FmtF(acVal, sizeof(acVal), psCtrl->sSafety.sCfg.fOpp_W, 1U, " W");  u16Vc = COL_POW; }
        else if (i == 3U) { xEl15FmtF(acVal, sizeof(acVal), psCtrl->sSafety.sCfg.fOtp_degC, 0U, " °C"); u16Vc = COL_WARN; }
        else if (i == 4U) {
            if (psCtrl->sSafety.sCfg.bUvpEnabled) {
                xEl15FmtF(acVal, sizeof(acVal), psCtrl->sSafety.sCfg.fUvp_V, 1U, " V");
                u16Vc = COL_VOLT;
            } else {
                snprintf(acVal, sizeof(acVal), "OFF");
                u16Vc = COL_MUTED;
            }
        } else {
            bool bTrip = bEl15SafetyIsTripped(&psCtrl->sSafety);
            snprintf(acVal, sizeof(acVal), "%s", bTrip ? "TRIPPED" : "READY");
            u16Vc = bTrip ? COL_CRIT : COL_GOOD;
        }
        vEl15StripTextRightAa(psSt, 309, (int16_t)(y + 2), acVal, u16Vc, el15FONT_MD);
    }
    vDrawFooter(psSt, "▲▼\tSelect\tOK\tEdit/Clr\t↩\tReturn");
}

// ###################################### 9. PROFILES (Borderless + Dual Md10x16) ################

static __attribute__((noinline)) void vFmtMilli(char *pcOut, size_t xSz, uint32_t u32M, uint8_t u8Dec, const char *pcUnit)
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

static __attribute__((noinline)) void vFmtProfSetpoint(const el15_profile_t *psP, char *pcOut, size_t xSz)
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

static __attribute__((noinline)) void vRenderProfiles(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8Sel = psUi->u8Focus % el15PROF_MAX;
    bool bEdit = (psUi->u8SubAction != 0U);

    vEl15StripRoundRect(psSt, 4, 23, 312, 18, COL_BLUE_BG);
    snprintf(acBuf, sizeof(acBuf), "SLOTS %u / %u", (unsigned)(u8Sel + 1U), (unsigned)el15PROF_MAX);
    vEl15StripTextAa(psSt, 11, 24, acBuf, COL_TEXT, el15FONT_MD);
    vDrawPill(psSt, 212, 24, 48, 16, !bEdit ? COL_GOOD_BG : COL_PILL_BG, !bEdit ? COL_DARK : COL_MUTED, "LOAD");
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
    vDrawFooter(psSt, bEdit ? "▲▼\tSlot\t◀▶\tMode\tOK\tEdit\t↩\tBack"
                            : "▲▼\tSlot\t◀▶\tMode\tOK\tLoad\t↩\tBack");
}

// ###################################### 9b. DIRECT PROFILE EDITOR (Borderless + Dual Md10x16) ##

static __attribute__((noinline)) void vDrawInlineVal(el15_strip_t *psSt, int16_t y,
                                                     const char *pcVal, uint16_t u16Col, uint8_t u8Style)
{
    char acOut[32];
    const char *pcDraw = pcVal;
    if (u8Style != 0U) {
        snprintf(acOut, sizeof(acOut), "◀ %s ▶", pcVal);
        pcDraw = acOut;
        if (u8Style == 2U) u16Col = COL_WARN;
    }
    vEl15StripTextRightAa(psSt, 306, y, pcDraw, u16Col, el15FONT_MD);
}

static __attribute__((noinline)) void vDrawInlineFooter(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                                                        bool bStepRow, const char *pcDefault)
{
    const char *pcF = pcDefault;
    if (bStepRow) {
        pcF = psUi->sInline.bActive ? "◀▶\tStep\tOK\tSave\t↩\tCancel"
                                    : "▲▼\tRow\t◀▶\tStep\tOK\tSave\t↩\tBack";
    }
    vDrawFooter(psSt, pcF);
}

static __attribute__((noinline)) void vRenderProfEdit(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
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
    vEl15StripTextRightAa(psSt, 309, 24, "OK TO SAVE", COL_GOOD, el15FONT_MD);

    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t i = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(44 + r * 21);
        vDrawListRow(psSt, y, 20, r, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), apcLbl[i], COL_TEXT, el15FONT_MD);

        bool bStep  = (i == 1U || i == 8U);
        bool bDraft = (bStep && psUi->sInline.bActive && psUi->sInline.u8Row == i);
        const char *pcVal = acBuf;
        uint16_t u16Vc = COL_TEXT;
        acBuf[0] = '\0';
        if (psP) {
            switch (i) {
            case 0U: snprintf(acBuf, sizeof(acBuf), "%.14s", psP->acName); u16Vc = COL_CYAN; break;
            case 1U: {
                uint8_t u8M = bDraft ? ((uint8_t)psUi->sInline.i32Draft % 6U) :
                              ((psP->eOpMode == EL15_OPMODE_BATT) ? 4U :
                               (psP->eOpMode == EL15_OPMODE_DCR)  ? 5U : ((uint8_t)psP->eFunc & 3U));
                pcVal = pcBootModeTag((uint8_t)(u8M + 1U));
                u16Vc = COL_GOOD;
                break;
            }
            case 2U: vFmtProfSetpoint(psP, acBuf, sizeof(acBuf)); u16Vc = COL_CYAN; break;
            case 3U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32BattCut_mV, 2U, " V"); u16Vc = COL_VOLT; break;
            case 4U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32Ovp_mV, 1U, " V"); u16Vc = COL_VOLT; break;
            case 5U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32Ocp_mA, 1U, " A"); u16Vc = COL_CYAN; break;
            case 6U: vFmtMilli(acBuf, sizeof(acBuf), psP->u32Opp_mW, 1U, " W"); u16Vc = COL_POW; break;
            case 7U: snprintf(acBuf, sizeof(acBuf), "%u °C", (unsigned)psP->u16Otp_degC); u16Vc = COL_WARN; break;
            case 8U: {
                bool b4W = bDraft ? (psUi->sInline.i32Draft != 0) : (psP->u8Sense4W != 0U);
                pcVal = b4W ? "4-WIRE" : "2-WIRE";
                u16Vc = COL_VOLT;
                break;
            }
            }
        }
        vDrawInlineVal(psSt, (int16_t)(y + 2), pcVal, u16Vc,
                       (bStep && i == u8Sel) ? (bDraft ? 2U : 1U) : 0U);
    }
    vDrawInlineFooter(psSt, psUi, (u8Sel == 1U || u8Sel == 8U), "▲▼\tField\tOK\tEdit\t↩\tSlots");
}

// ###################################### 10. COMM CONFIG (Borderless + Dual Md10x16) ############

static __attribute__((noinline)) void vRenderComm(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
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

        bool bStep  = (i == 1U || i == 4U || i == 5U);
        bool bDraft = (bStep && psUi->sInline.bActive && psUi->sInline.u8Row == i);
        const char *pcVal = "";
        uint16_t u16Vc = COL_TEXT;
        if (i == 0U) {
            pcVal = "ALWAYS ON"; u16Vc = COL_GOOD;
        } else if (i == 1U) {
            bool bEn = bDraft ? (psUi->sInline.i32Draft != 0) : psCtrl->bBtEnabled;
            pcVal = bEn ? "ENABLED" : "OFF"; u16Vc = bEn ? COL_GOOD : COL_MUTED;
        } else if (i == 2U) {
            pcVal = "BLE + SPP"; u16Vc = COL_CYAN;
        } else if (i == 3U) {
            pcVal = psCtrl->acBleName; u16Vc = COL_TEXT;
        } else if (i == 4U) {
            bool bFs = bDraft ? (psUi->sInline.i32Draft != 0) : psCtrl->bBtFailsafeOff;
            pcVal = bFs ? "LOAD OFF" : "HOLD"; u16Vc = bFs ? COL_WARN : COL_MUTED;
        } else {
            bool b4W = bDraft ? (psUi->sInline.i32Draft != 0) : psCtrl->bRemoteSense;
            pcVal = b4W ? "4-WIRE" : "2-WIRE"; u16Vc = COL_VOLT;
        }
        vDrawInlineVal(psSt, (int16_t)(y + 2), pcVal, u16Vc,
                       (bStep && i == u8Sel) ? (bDraft ? 2U : 1U) : 0U);
    }
    vDrawInlineFooter(psSt, psUi, (u8Sel == 1U || u8Sel == 4U || u8Sel == 5U), "▲▼\tSelect\tOK\tEdit\t↩\tReturn");
}

// ###################################### 11. SYSTEM CONFIG (Borderless + Dual Md10x16) ##########

static __attribute__((noinline)) void vRenderSystem(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                          const el15_ctrl_t *psCtrl, const el15_disp_pwr_t *psDisp)
{
    static const char *const apcLbl[7] = {
        "Brightness", "Dim Level",   "Screen Saver",
        "Buzzer",     "Boot Screen", "Auto Timer", "Factory *RST"
    };
    static const uint8_t k_au8SaverMin[5] = { 0U, 1U, 5U, 10U, 30U };
    char acVal[24];
    uint8_t u8Sel   = psUi->u8Focus % 7U;
    uint8_t u8First = (u8Sel >= 6U) ? (uint8_t)(u8Sel - 5U) : 0U;
    for (uint8_t r = 0U; r < 6U; r++) {
        uint8_t i = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(23 + r * 21);
        vDrawListRow(psSt, y, 20, r, (i == u8Sel));
        vEl15StripTextAa(psSt, 13, (int16_t)(y + 2), apcLbl[i], COL_TEXT, el15FONT_MD);

        bool bStep  = (i < 5U);
        bool bDraft = (bStep && psUi->sInline.bActive && psUi->sInline.u8Row == i);
        const char *pcVal = acVal;
        uint16_t u16Vc = COL_TEXT;
        if (i <= 1U) {
            uint8_t u8V = bDraft ? (uint8_t)psUi->sInline.i32Draft
                                 : (psDisp ? ((i == 0U) ? psDisp->u8ActiveLvl : psDisp->u8DimLvl)
                                           : ((i == 0U) ? 7U : 1U));
            snprintf(acVal, sizeof(acVal), "%u / 10", (unsigned)u8V);
            u16Vc = (i == 0U) ? COL_VOLT : COL_CYAN;
        } else if (i == 2U) {
            uint32_t u32Min = bDraft ? (uint32_t)k_au8SaverMin[(uint8_t)psUi->sInline.i32Draft % 5U]
                                     : (psDisp ? (psDisp->u32SleepDelay_ms / 60000U) : 30U);
            if (u32Min == 0U) pcVal = "OFF";
            else              snprintf(acVal, sizeof(acVal), "%u min", (unsigned)u32Min);
            u16Vc = (u32Min == 0U) ? COL_MUTED : COL_GOOD;
        } else if (i == 3U) {
            uint8_t u8B = bDraft ? (uint8_t)psUi->sInline.i32Draft : psCtrl->u8BuzzerLvl;
            if (u8B == 0U) pcVal = "OFF";
            else           snprintf(acVal, sizeof(acVal), "LVL %u", (unsigned)u8B);
            u16Vc = (u8B == 0U) ? COL_MUTED : COL_WARN;
        } else if (i == 4U) {
            uint8_t u8Bm = bDraft ? (uint8_t)psUi->sInline.i32Draft : psCtrl->u8BootMode;
            pcVal = pcBootModeTag(u8Bm);
            u16Vc = COL_CYAN;
        } else if (i == 5U) {
            if (psCtrl->u32TimerDur_ms == 0U) {
                pcVal = "OFF";
                u16Vc = COL_MUTED;
            } else {
                snprintf(acVal, sizeof(acVal), "%lus", (unsigned long)u32TimerDisp_s(psCtrl));
                u16Vc = COL_POW;
            }
        } else {
            pcVal = "EXEC";
            u16Vc = COL_CRIT;
        }
        vDrawInlineVal(psSt, (int16_t)(y + 2), pcVal, u16Vc,
                       (bStep && i == u8Sel) ? (bDraft ? 2U : 1U) : 0U);
    }
    vDrawScrollbar(psSt, 313, 24, 123, 6U, 7U, u8First);
    vDrawInlineFooter(psSt, psUi, (u8Sel < 5U), "▲▼\tSelect\tOK\tEdit\t↩\tReturn");
}

// ###################################### 12. DIAG INFO (Borderless Flat Cards) ##################

static __attribute__((noinline)) void vRenderDiag(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 3U;

    char acIdn[44];
    vEl15StripRoundRect(psSt, 4, 23, 312, 64, COL_CARD);
    snprintf(acIdn, sizeof(acIdn), "EL15-OPEN v%s HW%u.%u %.12s",
             EL15_FW_VERSION, (unsigned)(psCtrl->u8HwRev10 / 10U),
             (unsigned)(psCtrl->u8HwRev10 % 10U), psCtrl->acSerial);
    vEl15StripTextAa(psSt, 11, 24, acIdn, COL_TEXT, el15FONT_MD);
    vEl15StripTextAa(psSt, 11, 39, "AT32F403A 240MHz 224K/1024K", COL_MUTED, el15FONT_MD);
    vEl15StripTextAa(psSt, 11, 54,
                     s_bDiagStorageOk ? "LittleFS 304K  Bootloader SAFE" : "LittleFS FAIL  Bootloader SAFE",
                     s_bDiagStorageOk ? COL_MUTED : COL_CRIT, el15FONT_MD);
    bool bSelfPass = s_bDiagAdcOk && s_bDiagStorageOk && !bEl15SafetyIsTripped(&psCtrl->sSafety);
#if EL15_ENABLE_ATK_PROTO
    const char *pcProto = "USB + BLE/ATK";
#else
    const char *pcProto = "USB + BLE SCPI";
#endif
    snprintf(acIdn, sizeof(acIdn), "%s  %s", bSelfPass ? "SELF-TEST PASS" : "SELF-TEST FAIL", pcProto);
    vEl15StripTextAa(psSt, 11, 69, acIdn, bSelfPass ? COL_GOOD : COL_CRIT, el15FONT_MD);

    vDrawFocusCard(psSt, 4, 90, 100, 58, (u8F == 0U), true);
    vEl15StripTextCenterAa(psSt, 54, 94, "SYST:DIAG", COL_WARN, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 54, 111, psCtrl->bDiagUnlocked ? "OPEN" : "LOCK",
                           psCtrl->bDiagUnlocked ? COL_WARN : COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 54, 129, "Volatile", COL_MUTED, el15FONT_MD);

    vDrawFocusCard(psSt, 110, 90, 100, 58, (u8F == 1U), true);
    vEl15StripTextCenterAa(psSt, 160, 96, "SCPI HELP", COL_CYAN, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 160, 118, "9 TOPICS", COL_TEXT, el15FONT_MD);

    vDrawFocusCard(psSt, 216, 90, 100, 58, (u8F == 2U), true);
    vEl15StripTextCenterAa(psSt, 266, 94, "ENTER DFU", psCtrl->bDiagUnlocked ? COL_CRIT : COL_CYAN, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 266, 111, "2E3C:5745", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 266, 129, psCtrl->bDiagUnlocked ? "HOLD ⚙+OK" : "Lock DIAG",
                           COL_MUTED, el15FONT_MD);

    vDrawFooter(psSt, "◀▶\tFocus\tOK\tExec\t↩\tReturn");
}

// ###################################### 13. SCPI HELP 3x3 MATRIX (Borderless Tiles) ############

static __attribute__((noinline)) void vRenderScpiHelpMatrix(el15_strip_t *psSt, const el15_ui_state_t *psUi)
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
    vDrawFooter(psSt, "▲▼◀▶\tTopic\tOK\tRead\t↩\tReturn");
}

static __attribute__((noinline)) void vRenderScpiTopic(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8Topic = psUi->u8SubAction % el15HELP_TOPIC_COUNT;
    bool bDiag = psCtrl ? psCtrl->bDiagUnlocked : false;
    uint8_t u8Total = u8El15HelpVisibleCount(u8Topic, bDiag);
    const uint8_t u8VisRows = 7U;
    uint8_t u8MaxTop = (u8Total > u8VisRows) ? (uint8_t)(u8Total - u8VisRows) : 0U;
    uint8_t u8Top = (psUi->u8Focus > u8MaxTop) ? u8MaxTop : psUi->u8Focus;
    uint8_t u8End = (uint8_t)(u8Top + u8VisRows);
    if (u8End > u8Total) u8End = u8Total;

    vEl15StripRoundRect(psSt, 4, 23, 312, 125, COL_CARD);
    for (uint8_t r = 0U; r < u8VisRows; r++) {
        uint8_t u8Idx = (uint8_t)(u8Top + r);
        if (u8Idx >= u8Total) break;
        uint8_t u8Sty = el15HSTY_BODY;
        char acLn[el15HELP_LINE_BUF_SZ];
        if (xEl15HelpVisibleLine(u8Topic, bDiag, u8Idx, &u8Sty, acLn, sizeof(acLn)) == 0U) break;
        uint16_t u16Col = (u8Sty == el15HSTY_HEAD) ? COL_WARN
                        : ((u8Sty == el15HSTY_CODE) ? COL_CYAN : COL_MUTED);
        vEl15StripTextAa(psSt, 10, (int16_t)(26 + r * 17), acLn, u16Col, el15FONT_MD);
    }

    vDrawScrollbar(psSt, 310, 27, 117, u8VisRows, u8Total, u8Top);
    char acFoot[44];
    snprintf(acFoot, sizeof(acFoot), "▲▼\tLine\t◀▶\t%u-%u/%u\t↩\tTopics",
             (unsigned)(u8Top + 1U), (unsigned)u8End, (unsigned)u8Total);
    vDrawFooter(psSt, acFoot);
}

// ###################################### 14. FAULT OVERLAY (WCAG AA Crimson) ####################

static __attribute__((noinline)) void vRenderFault(el15_strip_t *psSt, const el15_ctrl_t *psCtrl)
{
    char acBuf[44];
    vEl15StripRoundCard(psSt, 10, 24, 300, 122, COL_CRIT_BG, COL_CRIT);
    vEl15StripRect(psSt, 11, 25, 298, 22, COL_CRIT);
    vEl15StripTextCenterAa(psSt, 160, 28, "PROTECTION TRIPPED - LOAD OFF", COL_TEXT, el15FONT_MD);

    uint16_t u16F = psCtrl->sSafety.u16LatchedFaults;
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

    vDrawFooter(psSt, "OK/↩\tClear Fault\t⏻\tLoad Blocked");
}

// ###################################### DIGIT-EDIT POPOVER (XL Hollow-Zero + Scrim) ############

static __attribute__((noinline)) void vRenderNumEditPopover(el15_strip_t *psSt, const el15_num_edit_t *psE)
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
        char acLo[12], acHi[12];
        xEl15FmtF(acLo, sizeof(acLo), (float)psE->i32Min / (float)i32Scale, 1U, NULL);
        xEl15FmtF(acHi, sizeof(acHi), (float)psE->i32Max / (float)i32Scale, 1U, psE->pcUnit ? psE->pcUnit : "");
        snprintf(acRng, sizeof(acRng), "%s-%s", acLo, acHi);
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

static __attribute__((noinline)) void vRenderTextEditPopover(el15_strip_t *psSt, const el15_text_edit_t *psT)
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

static uint8_t u8FocusHelpCardIdx(el15_screen_e eScr, const el15_ui_state_t *psUi)
{
    uint8_t f = psUi->u8Focus;
    switch (eScr) {
    case el15SCR_MENU:      return (uint8_t)(0U  + (f % 8U));
    case el15SCR_MODE:      { uint8_t m = f % 8U; return (m < 6U) ? (uint8_t)(8U + m) : ((m == 6U) ? 50U : 52U); }
    case el15SCR_PROT:      return (uint8_t)(14U + (f % 6U));
    case el15SCR_LOAD:      return (uint8_t)(20U + (f % 3U));
    case el15SCR_BATT:      return (uint8_t)(23U + (f % 4U));
    case el15SCR_DCR:       return (uint8_t)(27U + (f % 3U));
    case el15SCR_TRAN:      return 51U;
    case el15SCR_LIST:      return 53U;
    case el15SCR_MAIN:      return (uint8_t)(30U + (f % 2U));
    case el15SCR_SYSTEM:    { uint8_t m = f % 7U; return (m < 5U) ? (uint8_t)(32U + m) : ((m == 5U) ? 53U : 37U); }
    case el15SCR_COMM:      return (uint8_t)(38U + (f % 6U));
    case el15SCR_DIAG:      return (uint8_t)(44U + (f % 3U));
    case el15SCR_PROFILES:  return 47U;
    case el15SCR_PROF_EDIT: return 48U;
    case el15SCR_PLOT:      return 49U;
    default:                return (uint8_t)(el15HELP_FOCUS_COUNT - 1U);
    }
}

static __attribute__((noinline)) void vRenderHelpOverlay(el15_strip_t *psSt, el15_screen_e eScr, const el15_ui_state_t *psUi)
{
    vEl15StripDimRect(psSt, 0, 22, 320, 128);

    const int16_t px = 4, py = 23, pw = 312, ph = 125;
    if (psSt->i16Sy >= py + ph || psSt->i16Sy + psSt->i16Sh <= py) return;

    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRect(psSt, (int16_t)(px + 2), (int16_t)(py + 2), (int16_t)(pw - 4), 19, COL_BLUE_BG);

    // P4-RT-01: Skip BPE decode on strips outside the title + 5 body text rows [py+4 .. py+103)
    if (psSt->i16Sy < (int16_t)(py + 23 + 5 * 16) && (psSt->i16Sy + psSt->i16Sh) > (int16_t)(py + 4)) {
        // A3: Zero-SRAM BPE decode directly into stack buffer (<= 224 B stack, 0 B static SRAM)
        uint8_t u8Card = (psUi->u8HelpPage == 1U) ? u8FocusHelpCardIdx(eScr, psUi) : (uint8_t)(el15HELP_FOCUS_COUNT - 1U);
        char acCard[el15HELP_CARD_BUF_SZ];
        const char *pcBody = "";
        (void)xEl15HelpFocusCard(u8Card, acCard, sizeof(acCard), &pcBody);

        vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 4), acCard, COL_TEXT, el15FONT_MD);
        vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 8), (int16_t)(py + 4),
                              (psUi->u8HelpPage == 1U) ? "HELP 1/2" : "HELP 2/2", COL_KEY, el15FONT_MD);
        const char *p = pcBody;
        for (int i = 0; i < 5 && p && *p; i++) {
            char acLn[el15HELP_BODY_LINE_BUF_SZ];
            _Static_assert(sizeof(acLn) > el15HELP_MAX_BODY_LINE_LEN, "acLn smaller than longest focus body line");
            size_t k = 0U;
            while (*p && *p != '\n' && k + 1U < sizeof(acLn)) acLn[k++] = *p++;
            acLn[k] = '\0';
            while (*p && *p != '\n') p++; // P3-2: Skip remainder of any over-long line so tail never spills
            if (*p == '\n') p++;
            int16_t ly = (int16_t)(py + 23 + i * 16);
            if (ly + 16 > psSt->i16Sy && ly < psSt->i16Sy + psSt->i16Sh) {
                uint16_t col = (i == 4) ? COL_CYAN : ((i == 3) ? COL_MUTED : COL_TEXT);
                vEl15StripTextAa(psSt, (int16_t)(px + 8), ly, acLn, col, el15FONT_MD);
            }
        }
    }
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 19),
                           (psUi->u8HelpPage == 2U) ? "◀▶ Page 1/2  OK SCPI  ↩ Close"
                                                    : "◀▶ Page 2/2  OK/↩ Close",
                           COL_KEY, el15FONT_MD);
}

// ###################################### PUBLIC DISPATCH ########################################

static const char *pcScreenTopTag(el15_screen_e eScr, const el15_ui_state_t *psUi,
                                  const el15_ctrl_t *psCtrl,
                                  uint16_t *pu16Bg, uint16_t *pu16Fg)
{
    static const char *const k_apcScpiTag[el15HELP_TOPIC_COUNT] = {
        "IEEE", "LOAD", "PROT", "MEAS", "PROF", "DISP", "SYST", "LOG", "SYN"
    };
    switch (eScr) {
    case el15SCR_MAIN:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "IDLE";
    case el15SCR_MODE:       *pu16Bg = COL_GOOD_BG; *pu16Fg = COL_DARK; return "MODE";
    case el15SCR_LOAD:       *pu16Bg = u16FuncPillBg(psCtrl->eFunc, pu16Fg); return pcFuncTag(psCtrl->eFunc);
    case el15SCR_PLOT:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "PLOT";
    case el15SCR_BATT:       *pu16Bg = COL_WARN;    *pu16Fg = COL_DARK; return "BATT";
    case el15SCR_FAULT:      *pu16Bg = COL_CRIT;    *pu16Fg = COL_TEXT; return pcFuncTag(psCtrl->eFunc);
    case el15SCR_MENU:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "MENU";
    case el15SCR_DCR:        *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "DCR";
    case el15SCR_PROT:       *pu16Bg = COL_CRIT;    *pu16Fg = COL_TEXT; return "PROT";
    case el15SCR_COMM:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "COMM";
    case el15SCR_DIAG:       *pu16Bg = COL_POW;     *pu16Fg = COL_DARK; return "DIAG";
    case el15SCR_PROFILES:   *pu16Bg = COL_WARN;    *pu16Fg = COL_DARK; return "PROF";
    case el15SCR_SYSTEM:     *pu16Bg = COL_POW;     *pu16Fg = COL_DARK; return "SYS";
    case el15SCR_PROF_EDIT:  *pu16Bg = COL_WARN;    *pu16Fg = COL_DARK; return "EDIT";
    case el15SCR_SCPI_HELP:  *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "HELP";
    case el15SCR_SCPI_TOPIC: *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return k_apcScpiTag[psUi->u8SubAction % el15HELP_TOPIC_COUNT];
    case el15SCR_TRAN:       *pu16Bg = COL_POW;     *pu16Fg = COL_DARK; return "TRAN";
    case el15SCR_LIST:       *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "LIST";
    default:                 *pu16Bg = COL_CYAN;    *pu16Fg = COL_DARK; return "IDLE";
    }
}

void vEl15UiFrameBegin(el15_ui_frame_ctx_t *psCtx,
                       const el15_ui_state_t *psUi,
                       const el15_ctrl_t *psCtrl,
                       const el15_hist_t *psHist,
                       bool bTopBarOnly)
{
    if (!psCtx || !psUi || !psCtrl) {
        if (psCtx) psCtx->bActive = false;
        return;
    }
    psCtx->eScr        = bEl15SafetyIsTripped(&psCtrl->sSafety) ? el15SCR_FAULT : psUi->eScreen;
    psCtx->u16Bg       = COL_CYAN;
    psCtx->u16Fg       = COL_DARK;
    psCtx->pcTag       = pcScreenTopTag(psCtx->eScr, psUi, psCtrl, &psCtx->u16Bg, &psCtx->u16Fg);
    psCtx->i16Y        = 0;
    psCtx->i16YEnd     = bTopBarOnly ? 22 : (int16_t)el15LCD_H;
    psCtx->bTopBarOnly = bTopBarOnly;
    psCtx->bActive     = true;
    if (!bTopBarOnly && psCtx->eScr == el15SCR_PLOT) {
        vPreparePlotCache(psUi, psHist);
    }
}

bool bEl15UiFrameStep(el15_ui_frame_ctx_t *psCtx,
                      const el15_ui_state_t *psUi,
                      const el15_ctrl_t *psCtrl,
                      const el15_prof_store_t *psProf,
                      const el15_hist_t *psHist,
                      const el15_disp_pwr_t *psDisp,
                      uint16_t *pu16StripBuf,
                      el15_strip_flush_fn pfFlush,
                      void *pvUd)
{
    if (!psCtx || !psCtx->bActive || !psUi || !psCtrl || !pu16StripBuf || !pfFlush) {
        if (psCtx) psCtx->bActive = false;
        return false;
    }
    int16_t y = psCtx->i16Y;
    if (y >= psCtx->i16YEnd) {
        psCtx->bActive = false;
        return false;
    }
    int16_t sh = (int16_t)el15STRIP_H;
    if (y + sh > psCtx->i16YEnd) {
        sh = (int16_t)(psCtx->i16YEnd - y);
    }
    el15_strip_t sSt = { pu16StripBuf, (int16_t)el15LCD_W, y, sh };
    vEl15StripFill(&sSt, COL_BG);
    vDrawTopBar(&sSt, psCtx->pcTag, psCtx->u16Bg, psCtx->u16Fg, psCtrl);

    if (!psCtx->bTopBarOnly) {
        el15_screen_e eScr = psCtx->eScr;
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
        case el15SCR_TRAN:       vRenderTran(&sSt, psUi, psCtrl); break;
        case el15SCR_LIST:       vRenderList(&sSt, psUi, psCtrl); break;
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
    }
    pfFlush(y, sh, pu16StripBuf, pvUd);

    psCtx->i16Y = (int16_t)(y + sh);
    if (psCtx->i16Y >= psCtx->i16YEnd) {
        psCtx->bActive = false;
        return false;
    }
    return true;
}

void vEl15UiRenderTopBarOnly(const el15_ui_state_t *psUi,
                             const el15_ctrl_t *psCtrl,
                             uint16_t *pu16StripBuf,
                             el15_strip_flush_fn pfFlush,
                             void *pvUd)
{
    if (!psUi || !psCtrl || !pu16StripBuf || !pfFlush) return;
    el15_ui_frame_ctx_t sCtx;
    vEl15UiFrameBegin(&sCtx, psUi, psCtrl, NULL, true);
    while (bEl15UiFrameStep(&sCtx, psUi, psCtrl, NULL, NULL, NULL, pu16StripBuf, pfFlush, pvUd)) {}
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
    if (!psUi || !psCtrl || !pu16StripBuf || !pfFlush) return;
    el15_ui_frame_ctx_t sCtx;
    vEl15UiFrameBegin(&sCtx, psUi, psCtrl, psHist, false);
    while (bEl15UiFrameStep(&sCtx, psUi, psCtrl, psProf, psHist, psDisp, pu16StripBuf, pfFlush, pvUd)) {}
}
