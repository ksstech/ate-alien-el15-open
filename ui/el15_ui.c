// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap 13-screen Focus Ring strip UI renderer (320x170 RGB565)
// Implements consistent 3-state visual model (Default / Focused / Editing) across all screens.
#include "el15_ui.h"
#include "el15_config.h"

#include <math.h>
#include <stdio.h>

// RGB565 dark instrument palette (high contrast on 1.9" IPS LCD)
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

// Consistent 2-state focusable card: Default vs High-Contrast 2px Cyan Focus Ring
static void vDrawFocusCard(el15_strip_t *psSt, int16_t x, int16_t y, int16_t w, int16_t h, bool bFocused)
{
    if (bFocused) {
        vEl15StripRoundCard(psSt, x, y, w, h, COL_CARD_HI, COL_SEL);
        // Inner 2nd border line on top/bottom/left/right for unambiguous Focus Ring visibility
        vEl15StripRect(psSt, (int16_t)(x + 1), (int16_t)(y + 1), (int16_t)(w - 2), 1, COL_SEL);
        vEl15StripRect(psSt, (int16_t)(x + 1), (int16_t)(y + h - 2), (int16_t)(w - 2), 1, COL_SEL);
        vEl15StripRect(psSt, (int16_t)(x + 1), (int16_t)(y + 1), 2, (int16_t)(h - 2), COL_SEL);
        vEl15StripRect(psSt, (int16_t)(x + w - 2), (int16_t)(y + 1), 1, (int16_t)(h - 2), COL_SEL);
    } else {
        vEl15StripRoundCard(psSt, x, y, w, h, COL_CARD, COL_BORDER);
    }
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

static void vRenderMain(el15_strip_t *psSt, const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8F = psUi->u8Focus % 2U;

    // Top passive DUT voltmeter hero card (non-editable)
    vEl15StripRoundCard(psSt, 4, 23, 312, 58, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 12, 28, "STANDBY - PASSIVE VOLTMETER", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 308, 28, "LOAD OFF", COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3f V", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 304, 48, acBuf, COL_YELLOW, el15FONT_LG);

    // Focus 0: Persisted NVS Profile quick-launcher (L/R cycles P0..P9, OK loads & opens mode)
    vDrawFocusCard(psSt, 4, 85, 312, 32, (u8F == 0U));
    uint8_t u8PIdx = psUi->u8SubAction % el15PROF_MAX;
    const el15_profile_t *psP = (psProf && psProf->asProf[u8PIdx].u8Valid)
                                    ? &psProf->asProf[u8PIdx]
                                    : (psProf ? psEl15ProfModeBanner(psProf, &u8PIdx) : NULL);
    vDrawPill(psSt, 11, 94, 44, 14, COL_CYAN, COL_DARK, "PROF");
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "< P%u: %.13s >", (unsigned)u8PIdx, psP->acName);
        vEl15StripTextAa(psSt, 60, 93, acBuf, COL_TEXT, el15FONT_MD);
        snprintf(acBuf, sizeof(acBuf), "%.1fA", (double)psP->u32Set_mA / 1000.0);
        vEl15StripTextRightAa(psSt, 308, 93, acBuf, COL_GREEN, el15FONT_MD);
    } else {
        snprintf(acBuf, sizeof(acBuf), "< P%u: Empty >", (unsigned)u8PIdx);
        vEl15StripTextAa(psSt, 60, 93, acBuf, COL_MUTED, el15FONT_MD);
    }

    // Focus 1: Color-coded OxP protection summary card (OK opens PROTECT)
    vDrawFocusCard(psSt, 4, 121, 312, 30, (u8F == 1U));
    vEl15StripTextAa(psSt, 12, 128, "OxP:", COL_MUTED, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 56, 128, acBuf, COL_YELLOW, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextAa(psSt, 102, 128, acBuf, COL_CYAN, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 168, 128, acBuf, COL_MAGENTA, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextAa(psSt, 226, 128, acBuf, COL_AMBER, el15FONT_MD);

    vDrawFooter(psSt, (u8F == 0U) ? "U/D:Focus  L/R:Slot  OK:Load  Gear:Menu"
                                  : "U/D:Focus  OK:Edit OxP  Gear:Menu");
}

// ###################################### 2. HOME CC/CV/CR/CP ####################################

static void vRenderLoad(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    // Left 3 stacked hero readouts: VOLT (yellow), CURR (cyan), POW (magenta)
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

    // Focus 0: SETPOINT card (OK opens Digit-Edit Popover; shows amber/red conflict if > OxP)
    const char *pcConf = NULL;
    bool bConf = bEl15CtrlHasLimitConflict(psCtrl, &pcConf);
    vDrawFocusCard(psSt, 202, 24, 114, 42, (u8F == 0U));
    if (bConf && pcConf) {
        vEl15StripTextAa(psSt, 209, 28, pcConf, COL_RED, el15FONT_SM);
    } else {
        snprintf(acBuf, sizeof(acBuf), "SET (%s)", pcFuncTag(psCtrl->func));
        vEl15StripTextAa(psSt, 209, 28, acBuf, (u8F == 0U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    }
    double dSet = (psCtrl->func == EL15_FUNC_CURR) ? psCtrl->curr_a :
                  (psCtrl->func == EL15_FUNC_VOLT) ? psCtrl->volt_v :
                  (psCtrl->func == EL15_FUNC_RES)  ? psCtrl->res_ohm : psCtrl->pow_w;
    const char *pcU = (psCtrl->func == EL15_FUNC_CURR) ? "A" :
                      (psCtrl->func == EL15_FUNC_VOLT) ? "V" :
                      (psCtrl->func == EL15_FUNC_RES)  ? "Ω" : "W";
    snprintf(acBuf, sizeof(acBuf), "%.2f %s", dSet, pcU);
    vEl15StripTextRightAa(psSt, 310, 44, acBuf, bConf ? COL_AMBER : COL_TEXT, el15FONT_MD);

    // Focus 1: TIME / Ah-Wh / PLOT card (OK opens GRAPHS)
    vDrawFocusCard(psSt, 202, 70, 114, 39, (u8F == 1U));
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextAa(psSt, 208, 73, "PLOT >", (u8F == 1U) ? COL_SEL : COL_CYAN, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 311, 73, acBuf, COL_TEXT, el15FONT_SM);

    snprintf(acBuf, sizeof(acBuf), "%.2f/%.1f", psCtrl->meas.ah, psCtrl->meas.wh);
    vEl15StripTextAa(psSt, 208, 84, "Ah/Wh", COL_MUTED, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 311, 84, acBuf, COL_GREEN, el15FONT_SM);

    vEl15StripTextAa(psSt, 208, 95, "RES", COL_MUTED, el15FONT_SM);
    if (isfinite(psCtrl->meas.meas_r)) {
        snprintf(acBuf, sizeof(acBuf), "%.2fΩ", psCtrl->meas.meas_r);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- Ω");
    }
    vEl15StripTextRightAa(psSt, 311, 95, acBuf, COL_TEXT, el15FONT_SM);

    // Focus 2: OxP Protection summary card (OK opens PROTECT)
    vDrawFocusCard(psSt, 202, 113, 114, 36, (u8F == 2U));
    snprintf(acBuf, sizeof(acBuf), "V:%.0fV", psCtrl->safety.cfg.ovp_v);
    vEl15StripTextAa(psSt, 208, 117, acBuf, COL_YELLOW, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "I:%.1fA", psCtrl->safety.cfg.ocp_a);
    vEl15StripTextRightAa(psSt, 311, 117, acBuf, COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "P:%.0fW", psCtrl->safety.cfg.opp_w);
    vEl15StripTextAa(psSt, 208, 132, acBuf, COL_MAGENTA, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "T:%.0f°C", psCtrl->safety.cfg.otp_c);
    vEl15StripTextRightAa(psSt, 311, 132, acBuf, COL_AMBER, el15FONT_SM);

    static const char *const apcHint[3] = {
        "U/D:Focus  OK:Edit Set  Back:Mode",
        "U/D:Focus  OK:Open Plot  Back:Mode",
        "U/D:Focus  OK:Edit OxP  Back:Mode"
    };
    vDrawFooter(psSt, apcHint[u8F]);
}

// ###################################### 3. HOME BATT (4 Focusable Cards) #######################

static void vRenderBatt(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 4U;

    // Top row: Live Battery Voltage & Discharge Current hero cards (compact 46 px height)
    vEl15StripRoundCard(psSt, 4, 23, 154, 46, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 10, 26, "BATT VOLT", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 152, 41, acBuf, COL_YELLOW, el15FONT_LG);

    vEl15StripRoundCard(psSt, 162, 23, 154, 46, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 168, 26, "LIVE CURR", COL_MUTED, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.3fA", psCtrl->meas.meas_i);
    vEl15StripTextRightAa(psSt, 310, 41, acBuf, COL_CYAN, el15FONT_LG);

    // Middle compact telemetry bar: Ah, Wh, Elapsed Time
    vEl15StripRoundCard(psSt, 4, 73, 312, 22, COL_BAR, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "%.3fAh", psCtrl->meas.ah);
    vEl15StripTextAa(psSt, 10, 77, acBuf, COL_GREEN, el15FONT_MD);
    snprintf(acBuf, sizeof(acBuf), "%.2fWh", psCtrl->meas.wh);
    vEl15StripTextCenterAa(psSt, 160, 77, acBuf, COL_MAGENTA, el15FONT_MD);
    uint32_t u32Sec = (uint32_t)psCtrl->meas.elapsed_s;
    snprintf(acBuf, sizeof(acBuf), "%02u:%02u:%02u",
             (unsigned)(u32Sec / 3600U), (unsigned)((u32Sec / 60U) % 60U), (unsigned)(u32Sec % 60U));
    vEl15StripTextRightAa(psSt, 310, 77, acBuf, COL_TEXT, el15FONT_MD);

    // Bottom 4 interactive focusable cards (L/R moves cyan Focus Ring, OK edits/acts)
    // Card 0: DISCH I setpoint (flags red if > OCP)
    bool bOcpConf = (psCtrl->batt_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 4, 99, 75, 52, (u8F == 0U));
    vEl15StripTextCenterAa(psSt, 41, 105, bOcpConf ? ">OCP!" : "DISCH I",
                           bOcpConf ? COL_RED : ((u8F == 0U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fA", psCtrl->batt_a);
    vEl15StripTextCenterAa(psSt, 41, 125, acBuf, bOcpConf ? COL_RED : COL_CYAN, el15FONT_MD);

    // Card 1: CUTOFF V (flags red if > OVP)
    bool bOvpConf = (psCtrl->batt_cutoff_v > psCtrl->safety.cfg.ovp_v + 1e-6);
    vDrawFocusCard(psSt, 83, 99, 75, 52, (u8F == 1U));
    vEl15StripTextCenterAa(psSt, 120, 105, bOvpConf ? ">OVP!" : "CUTOFF",
                           bOvpConf ? COL_RED : ((u8F == 1U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2fV", psCtrl->batt_cutoff_v);
    vEl15StripTextCenterAa(psSt, 120, 125, acBuf, bOvpConf ? COL_RED : COL_AMBER, el15FONT_MD);

    // Card 2: RESET Ah/Wh/Time
    vDrawFocusCard(psSt, 162, 99, 75, 52, (u8F == 2U));
    vEl15StripTextCenterAa(psSt, 199, 105, "Ah / Wh", (u8F == 2U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 199, 125, "RESET", COL_RED, el15FONT_MD);

    // Card 3: GRAPHS
    vDrawFocusCard(psSt, 241, 99, 75, 52, (u8F == 3U));
    vEl15StripTextCenterAa(psSt, 278, 105, "GRAPHS", (u8F == 3U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 278, 125, "PLOT>", COL_CYAN, el15FONT_MD);

    static const char *const apcHint[4] = {
        "L/R:Focus  OK:Edit Disch I  Back:Mode",
        "L/R:Focus  OK:Edit Cutoff V  Back:Mode",
        "L/R:Focus  OK:Clear Ah/Wh  Back:Mode",
        "L/R:Focus  OK:Open Plot  Back:Mode"
    };
    vDrawFooter(psSt, apcHint[u8F]);
}

// ###################################### 4. HOME DCR (3 Focusable Cards) ########################

static void vRenderDcr(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    char acBuf[32];
    uint8_t u8F = psUi->u8Focus % 3U;

    vEl15StripRoundCard(psSt, 6, 23, 308, 64, COL_CARD_HI, COL_BORDER);
    vEl15StripTextAa(psSt, 14, 28, "DC INTERNAL RESISTANCE", COL_CYAN, el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "V_OPEN: %.3fV", psCtrl->meas.meas_v);
    vEl15StripTextRightAa(psSt, 306, 28, acBuf, COL_YELLOW, el15FONT_SM);
    if (isfinite(psCtrl->meas.dcr_ohm)) {
        snprintf(acBuf, sizeof(acBuf), "%.1f mΩ", psCtrl->meas.dcr_ohm * 1000.0);
    } else {
        snprintf(acBuf, sizeof(acBuf), "--- mΩ");
    }
    vEl15StripTextRightAa(psSt, 302, 52, acBuf, COL_TEXT, el15FONT_LG);

    // Focus 0: I1 PULSE (flags red if > OCP)
    bool bI1Conf = (psCtrl->dcr_i1_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 6, 92, 100, 58, (u8F == 0U));
    vEl15StripTextCenterAa(psSt, 56, 99, bI1Conf ? "I1 >OCP!" : "I1 PULSE",
                           bI1Conf ? COL_RED : ((u8F == 0U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->dcr_i1_a);
    vEl15StripTextCenterAa(psSt, 56, 121, acBuf, bI1Conf ? COL_RED : COL_CYAN, el15FONT_MD);

    // Focus 1: I2 PULSE (flags red if > OCP)
    bool bI2Conf = (psCtrl->dcr_i2_a > psCtrl->safety.cfg.ocp_a + 1e-6);
    vDrawFocusCard(psSt, 110, 92, 100, 58, (u8F == 1U));
    vEl15StripTextCenterAa(psSt, 160, 99, bI2Conf ? "I2 >OCP!" : "I2 PULSE",
                           bI2Conf ? COL_RED : ((u8F == 1U) ? COL_SEL : COL_MUTED), el15FONT_SM);
    snprintf(acBuf, sizeof(acBuf), "%.2f A", psCtrl->dcr_i2_a);
    vEl15StripTextCenterAa(psSt, 160, 121, acBuf, bI2Conf ? COL_RED : COL_GREEN, el15FONT_MD);

    // Focus 2: RUN PULSE
    vDrawFocusCard(psSt, 214, 92, 100, 58, (u8F == 2U));
    vEl15StripTextCenterAa(psSt, 264, 99, "MEASURE", (u8F == 2U) ? COL_SEL : COL_MUTED, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 264, 121, "RUN >", COL_AMBER, el15FONT_MD);

    static const char *const apcHint[3] = {
        "L/R:Focus  OK:Edit I1  Back:Mode",
        "L/R:Focus  OK:Edit I2  Back:Mode",
        "L/R:Focus  OK:Run Pulse  Back:Mode"
    };
    vDrawFooter(psSt, apcHint[u8F]);
}

// ###################################### 5. MENU 2x4 GRID (Zero Duplication) ####################

static void vRenderMenu(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcTitle[8] = {
        "MODE", "PROTECT", "GRAPHS", "PROFILES",
        "SENSE", "COMM", "SYSTEM", "DIAG"
    };
    static const uint16_t au16Col[8] = {
        COL_GREEN, COL_RED, COL_CYAN, COL_AMBER,
        COL_YELLOW, COL_CYAN, COL_MAGENTA, COL_RED
    };

    uint8_t u8Sel = psUi->u8Focus % 8U;
    for (uint8_t i = 0U; i < 8U; i++) {
        int16_t r = (int16_t)(i / 4U);
        int16_t c = (int16_t)(i % 4U);
        int16_t x = (int16_t)(6 + c * 78);
        int16_t y = (int16_t)(25 + r * 62);
        bool bSel = (i == u8Sel);
        vDrawFocusCard(psSt, x, y, 74, 56, bSel);
        vEl15StripRoundRect(psSt, (int16_t)(x + 25), (int16_t)(y + 7), 24, 12, au16Col[i]);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 24), apcTitle[i], COL_TEXT, el15FONT_SM);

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
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 37), (int16_t)(y + 39), pcSub,
                               (i == 4U && psCtrl->remote_sense) ? COL_YELLOW : COL_MUTED, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D/L/R:Tile  OK:Open  Back:Return");
}

// ###################################### 6. MODE SELECTOR #######################################

static void vRenderMode(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    vEl15StripRoundCard(psSt, 6, 22, 308, 20, COL_BLUE_BG, COL_CYAN);
    vDrawPill(psSt, 10, 25, 44, 13, COL_CYAN, COL_DARK, "PROF");
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psProf ? psEl15ProfModeBanner(psProf, &u8Idx) : NULL;
    if (psP) {
        snprintf(acBuf, sizeof(acBuf), "%.16s", psP->acName);
        vEl15StripTextAa(psSt, 60, 26, acBuf, COL_TEXT, el15FONT_SM);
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

    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(45 + i * 18);
        bool bSel = (i == u8Sel);
        vDrawFocusCard(psSt, 6, y, 308, 16, bSel);
        vDrawPill(psSt, 10, (int16_t)(y + 2), 34, 12, au16Col[i], COL_DARK, apcCode[i]);
        vEl15StripTextAa(psSt, 50, (int16_t)(y + 2), apcName[i], COL_TEXT, el15FONT_SM);
        vEl15StripTextRightAa(psSt, 308, (int16_t)(y + 2), apcRng[i], COL_MUTED, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Mode  OK:Open  Back:Return");
}

// ###################################### 7. GRAPHS V/I/P ########################################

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
        vDrawFooter(psSt, "U/D:Zoom  L/R:Pan  Back:Live");
    } else {
        snprintf(acBuf, sizeof(acBuf), "V:%.2fV", psCtrl->meas.meas_v);
        vEl15StripTextAa(psSt, 28, 140, acBuf, COL_YELLOW, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "I:%.2fA", psCtrl->meas.meas_i);
        vEl15StripTextAa(psSt, 98, 140, acBuf, COL_CYAN, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "P:%.1fW", psCtrl->meas.meas_p);
        vEl15StripTextAa(psSt, 164, 140, acBuf, COL_MAGENTA, el15FONT_SM);
        snprintf(acBuf, sizeof(acBuf), "Win:%us", (unsigned)(u32Win_ms / 1000U));
        vEl15StripTextRightAa(psSt, 312, 140, acBuf, COL_TEXT, el15FONT_SM);
        vDrawFooter(psSt, "U/D:Win  OK:Hold  L:Inspect  Back");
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
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(24 + i * 21);
        vDrawFocusCard(psSt, 6, y, 308, 19, (i == u8Sel));
        vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        if (i == 0U)      { snprintf(acVal, sizeof(acVal), "%.1f V", psCtrl->safety.cfg.ovp_v); u16Vc = COL_YELLOW; }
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
    vDrawFooter(psSt, "U/D:Select  OK:Edit/Clear  Back:Return");
}

// ###################################### 9. PROFILES (P0..P9 Load/Save) #########################

static void vRenderProfiles(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_prof_store_t *psProf)
{
    char acBuf[40];
    uint8_t u8Sel = psUi->u8Focus % el15PROF_MAX;
    bool bSave = (psUi->u8SubAction != 0U);

    // Header strip with Load / Save action indicator
    vEl15StripRoundCard(psSt, 6, 22, 308, 18, COL_BLUE_BG, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "NVS PROFILES (%u/%u)", (unsigned)(u8Sel + 1U), (unsigned)el15PROF_MAX);
    vEl15StripTextAa(psSt, 12, 25, acBuf, COL_TEXT, el15FONT_SM);
    vDrawPill(psSt, 224, 24, 40, 14, !bSave ? COL_GREEN : COL_PILL_BG, !bSave ? COL_DARK : COL_MUTED, "LOAD");
    vDrawPill(psSt, 268, 24, 42, 14, bSave ? COL_AMBER : COL_PILL_BG, bSave ? COL_DARK : COL_MUTED, "SAVE");

    // 5-row scrolling window over P0..P9
    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t u8Idx = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(44 + r * 22);
        vDrawFocusCard(psSt, 6, y, 308, 20, (u8Idx == u8Sel));
        const el15_profile_t *psP = (psProf && psProf->asProf[u8Idx].u8Valid) ? &psProf->asProf[u8Idx] : NULL;
        if (psP) {
            const char *pcM = (psP->eOpMode == EL15_OPMODE_BATT) ? "BATT" :
                              (psP->eOpMode == EL15_OPMODE_DCR)  ? "DCR"  : pcFuncTag(psP->eFunc);
            snprintf(acBuf, sizeof(acBuf), "P%u  %.14s", (unsigned)u8Idx, psP->acName);
            vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), acBuf, COL_TEXT, el15FONT_SM);
            vDrawPill(psSt, 198, (int16_t)(y + 3), 36, 14, COL_PILL_BG, COL_CYAN, pcM);
            snprintf(acBuf, sizeof(acBuf), "%.2fA", (double)psP->u32Set_mA / 1000.0);
            vEl15StripTextRightAa(psSt, 306, (int16_t)(y + 4), acBuf, COL_GREEN, el15FONT_SM);
        } else {
            snprintf(acBuf, sizeof(acBuf), "P%u  (Empty slot)", (unsigned)u8Idx);
            vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), acBuf, COL_MUTED, el15FONT_SM);
        }
    }
    vDrawFooter(psSt, bSave ? "U/D:Slot  L/R:Mode  OK:Save  Back"
                            : "U/D:Slot  L/R:Mode  OK:Load  Back");
}

// ###################################### 10. COMM CONFIG ########################################

static void vRenderComm(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    static const char *const apcLbl[6] = {
        "USB-C SCPI-CDC", "Bluetooth Radio", "BT Profile",
        "BT Name",        "BT Disconnect",   "Remote Sense (XT30)"
    };
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(24 + i * 21);
        vDrawFocusCard(psSt, 6, y, 308, 19, (i == u8Sel));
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
    vDrawFooter(psSt, "U/D:Select  OK:Toggle  Back:Return");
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
    uint8_t u8Sel = psUi->u8Focus % 6U;
    for (uint8_t i = 0U; i < 6U; i++) {
        int16_t y = (int16_t)(24 + i * 21);
        vDrawFocusCard(psSt, 6, y, 308, 19, (i == u8Sel));
        vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        if (i == 0U) {
            snprintf(acVal, sizeof(acVal), "%u / 10", (unsigned)(psDisp ? psDisp->u8ActiveLvl : 7U));
            u16Vc = COL_YELLOW;
        } else if (i == 1U) {
            snprintf(acVal, sizeof(acVal), "%u / 10", (unsigned)(psDisp ? psDisp->u8DimLvl : 1U));
            u16Vc = COL_CYAN;
        } else if (i == 2U) {
            uint32_t u32Min = psDisp ? (psDisp->u32SleepDelay_ms / 60000U) : 30U;
            if (u32Min == 0U) snprintf(acVal, sizeof(acVal), "OFF");
            else              snprintf(acVal, sizeof(acVal), "%u min", (unsigned)u32Min);
            u16Vc = (u32Min == 0U) ? COL_MUTED : COL_GREEN;
        } else if (i == 3U) {
            if (psCtrl->buzzer_level == 0U) snprintf(acVal, sizeof(acVal), "OFF");
            else                            snprintf(acVal, sizeof(acVal), "LVL %u", (unsigned)psCtrl->buzzer_level);
            u16Vc = (psCtrl->buzzer_level == 0U) ? COL_MUTED : COL_AMBER;
        } else if (i == 4U) {
            snprintf(acVal, sizeof(acVal), "%s", pcBootModeTag(psCtrl->boot_mode));
            u16Vc = COL_CYAN;
        } else {
            snprintf(acVal, sizeof(acVal), "EXEC");
            u16Vc = COL_RED;
        }
        vEl15StripTextRightAa(psSt, 306, (int16_t)(y + 4), acVal, u16Vc, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Select  OK:Edit/Cycle  Back:Return");
}

// ###################################### 12. DIAG INFO (2 Focusable Cards) ######################

static void vRenderDiag(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 2U;

    vEl15StripRoundCard(psSt, 6, 24, 308, 58, COL_CARD, COL_BORDER);
    vEl15StripTextAa(psSt, 14, 28, "ALIENTEK,EL15-OPEN,HW0001,v" EL15_FW_VERSION, COL_TEXT, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 41, "MCU: AT32F403A @ 240MHz  RAM: 224KB", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 54, "FLASH: 1024KB  LFS: 304KB  BL: SAFE", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 67, "SELF-TEST: PASS  SCPI: USB + BLE/ATK", COL_GREEN, el15FONT_SM);

    vDrawFocusCard(psSt, 6, 88, 150, 60, (u8F == 0U));
    vEl15StripTextCenterAa(psSt, 81, 95, "SYST:DIAG", COL_AMBER, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 81, 111, psCtrl->diag_unlocked ? "UNLOCKED" : "LOCKED",
                           psCtrl->diag_unlocked ? COL_AMBER : COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 81, 132, "Volatile (*RST)", COL_MUTED, el15FONT_SM);

    vDrawFocusCard(psSt, 164, 88, 150, 60, (u8F == 1U));
    vEl15StripTextCenterAa(psSt, 239, 95, "ENTER DFU", psCtrl->diag_unlocked ? COL_RED : COL_CYAN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 239, 111, "2E3C:5745", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 239, 132, psCtrl->diag_unlocked ? "OK:Reboot DFU" : "Unlock DIAG 1st",
                           COL_MUTED, el15FONT_SM);

    vDrawFooter(psSt, "L/R:Focus  OK:Execute  Back:Return");
}

// ###################################### 13. FAULT OVERLAY ######################################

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

    vDrawFooter(psSt, "OK / Back: Clear  Load Blocked");
}

// ###################################### DIGIT-EDIT POPOVER #####################################

static void vRenderNumEditPopover(el15_strip_t *psSt, const el15_num_edit_t *psE)
{
    if (!psE || !psE->bActive || psE->u8TotalDigs == 0U || psE->u8TotalDigs > 7U) return;

    const int16_t px = 20, py = 32, pw = 280, ph = 108;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRoundRect(psSt, (int16_t)(px + 1), (int16_t)(py + 1), (int16_t)(pw - 2), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 5), psE->pcTitle ? psE->pcTitle : "Edit Value", COL_TEXT, el15FONT_SM);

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

    uint8_t au8Dig[8];
    int32_t i32V = (psE->i32Val < 0) ? 0 : psE->i32Val;
    for (uint8_t i = 0U; i < psE->u8TotalDigs; i++) {
        au8Dig[i] = (uint8_t)(i32V % 10);
        i32V /= 10;
    }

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

// ###################################### TEXT-EDIT POPOVER (Profile Name) #######################

static void vRenderTextEditPopover(el15_strip_t *psSt, const el15_text_edit_t *psT)
{
    if (!psT || !psT->bActive || psT->u8Len == 0U || psT->u8Len > el15TEXT_EDIT_MAX) return;

    const int16_t px = 10, py = 32, pw = 300, ph = 108;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRoundRect(psSt, (int16_t)(px + 1), (int16_t)(py + 1), (int16_t)(pw - 2), 20, COL_BLUE_BG);
    vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 5), psT->pcTitle ? psT->pcTitle : "Edit Name", COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, (int16_t)(px + pw - 8), (int16_t)(py + 5), "A-Z 0-9 SYM", COL_MUTED, el15FONT_SM);

    const int16_t i16Cell = 16;
    int16_t i16TotalW = (int16_t)(psT->u8Len * i16Cell);
    int16_t cx = (int16_t)(px + (pw - i16TotalW) / 2);
    int16_t cy = (int16_t)(py + 48);

    for (uint8_t i = 0U; i < psT->u8Len; i++) {
        bool bSel = (i == psT->u8CursorPos);
        if (bSel) {
            vEl15StripRoundCard(psSt, (int16_t)(cx - 1), (int16_t)(cy - 4), 14, 24, COL_CARD_HI, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 3), (int16_t)(cy - 9), 6, 2, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(cy - 11), 2, 2, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 3), (int16_t)(cy + 23), 6, 2, COL_SEL);
            vEl15StripRect(psSt, (int16_t)(cx + 5), (int16_t)(cy + 25), 2, 2, COL_SEL);
        } else {
            vEl15StripRect(psSt, (int16_t)(cx + 1), (int16_t)(cy + 18), 10, 1, COL_BORDER);
        }
        char ch = psT->acText[i];
        if (ch < 0x20 || ch > 0x7E) ch = ' ';
        char acCh[2] = { ch, '\0' };
        vEl15StripTextAa(psSt, (int16_t)(cx + 1), cy, acCh, bSel ? COL_SEL : COL_TEXT, el15FONT_MD);
        cx = (int16_t)(cx + i16Cell);
    }

    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 16),
                           "L/R:Pos  U/D:Char  OK:Save  Back:Esc", COL_MUTED, el15FONT_SM);
}

// ###################################### CONTEXT HELP OVERLAY (Hold Gear) #######################

static void vRenderHelpOverlay(el15_strip_t *psSt, el15_screen_e eScr, uint8_t u8Page)
{
    const int16_t px = 8, py = 22, pw = 304, ph = 130;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRoundRect(psSt, (int16_t)(px + 1), (int16_t)(py + 1), (int16_t)(pw - 2), 19, COL_BLUE_BG);

    const char *pcTitle = "HELP: GLOBAL & SCPI (2/2)";
    const char *apcLines[6] = { "", "", "", "", "", "" };

    if (u8Page == 1U) {
        switch (eScr) {
        case el15SCR_MAIN:
            pcTitle = "HELP: IDLE / STANDBY (1/2)";
            apcLines[0] = "U/D : Switch Focus (PROF vs OxP)";
            apcLines[1] = "L/R : Cycle saved Profiles (P0..P7)";
            apcLines[2] = "OK  : Load profile or edit OxP limits";
            apcLines[3] = "Back: Open MODE selector";
            apcLines[4] = "Gear: Open MENU  (Hold = Help)";
            break;
        case el15SCR_LOAD:
            pcTitle = "HELP: CC/CV/CR/CP LOAD (1/2)";
            apcLines[0] = "U/D : Focus SET / PLOT / OxP card";
            apcLines[1] = "OK  : Edit setpoint or open Plot/OxP";
            apcLines[2] = "NOTE: Setpoint > OxP blocks Load ON";
            apcLines[3] = "Back: Return to MODE selector";
            apcLines[4] = "Pwr : Load ON/OFF (Hold = Lock Keys)";
            break;
        case el15SCR_BATT:
            pcTitle = "HELP: BATTERY TEST (1/2)";
            apcLines[0] = "L/R : Focus Disch I / Cutoff / Rst / Plot";
            apcLines[1] = "OK  : Edit & save value / Reset / Plot";
            apcLines[2] = "NOTE: Cutoff stops discharge safely";
            apcLines[3] = "Back: Return to MODE selector";
            apcLines[4] = "Pwr : Load ON/OFF (Hold = Lock Keys)";
            break;
        case el15SCR_DCR:
            pcTitle = "HELP: DCR RESISTANCE (1/2)";
            apcLines[0] = "L/R : Focus I1 / I2 / RUN PULSE";
            apcLines[1] = "OK  : Edit pulse current or run test";
            apcLines[2] = "NOTE: 4W XT30 improves mOhm accuracy";
            apcLines[3] = "Back: Return to MODE selector";
            apcLines[4] = "Gear: Open MENU  (Hold = Help)";
            break;
        case el15SCR_PLOT:
            pcTitle = "HELP: GRAPHS / PLOT (1/2)";
            apcLines[0] = "U/D : Window 5/15/30/60/300s (no clear)";
            apcLines[1] = "OK  : Toggle LIVE <-> HOLD snapshot";
            apcLines[2] = "L/R : Pan cursor (T1 200Hz -> T2 10Hz)";
            apcLines[3] = "Back: Exit HOLD -> LIVE -> Previous";
            apcLines[4] = "Pwr : Emergency Load OFF works in HOLD";
            break;
        case el15SCR_PROFILES:
            pcTitle = "HELP: NVS PROFILES (1/2)";
            apcLines[0] = "U/D : Select slot P0..P7";
            apcLines[1] = "L/R : Toggle LOAD vs SAVE mode";
            apcLines[2] = "OK  : Load slot OR Name & Save to Flash";
            apcLines[3] = "SCPI: PROF:SAV <0..7>,\"NAME\"";
            apcLines[4] = "Back: Return to MENU";
            break;
        default:
            pcTitle = "HELP: MENU & SETTINGS (1/2)";
            apcLines[0] = "U/D/L/R : Move cyan Focus Ring";
            apcLines[1] = "OK      : Open / Popover / Save Flash";
            apcLines[2] = "Popover : L/R Pos, U/D Val, OK Save";
            apcLines[3] = "Back    : Abort edit or go 1 level up";
            apcLines[4] = "Home    : Active screen (Hold = Sleep)";
            break;
        }
    } else {
        apcLines[0] = "Gear : MENU      | Hold 1s: HELP";
        apcLines[1] = "Home : Operating | Hold 1s: LCD Sleep";
        apcLines[2] = "Pwr  : Load OFF  | Hold 1s: Key Lock";
        apcLines[3] = "Back : 1 lvl up  | Popover: Abort";
        apcLines[4] = "SCPI : SYST:HELP:HEAD? / SYNT? / JSON?";
    }

    vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 4), pcTitle, COL_TEXT, el15FONT_SM);
    for (int i = 0; i < 5; i++) {
        uint16_t col = (i == 4) ? COL_CYAN : COL_TEXT;
        vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 27 + i * 16), apcLines[i], col, el15FONT_SM);
    }
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 15),
                           "L/R:Page (1/2)   OK / Back:Close", COL_AMBER, el15FONT_SM);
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
    uint16_t u16Col = COL_CYAN;
    switch (eScr) {
    case el15SCR_MAIN:     pcTag = "IDLE"; u16Col = COL_CYAN; break;
    case el15SCR_MODE:     pcTag = "MODE"; u16Col = COL_GREEN; break;
    case el15SCR_LOAD:     pcTag = pcFuncTag(psCtrl->func); u16Col = COL_GREEN; break;
    case el15SCR_PLOT:     pcTag = "PLOT"; u16Col = COL_CYAN; break;
    case el15SCR_BATT:     pcTag = "BATT"; u16Col = COL_AMBER; break;
    case el15SCR_FAULT:    pcTag = pcFuncTag(psCtrl->func); u16Col = COL_RED; break;
    case el15SCR_MENU:     pcTag = "MENU"; u16Col = COL_CYAN; break;
    case el15SCR_DCR:      pcTag = "DCR";  u16Col = COL_CYAN; break;
    case el15SCR_PROT:     pcTag = "PROT"; u16Col = COL_RED; break;
    case el15SCR_COMM:     pcTag = "COMM"; u16Col = COL_CYAN; break;
    case el15SCR_DIAG:     pcTag = "DIAG"; u16Col = COL_MAGENTA; break;
    case el15SCR_PROFILES: pcTag = "PROF"; u16Col = COL_AMBER; break;
    case el15SCR_SYSTEM:   pcTag = "SYS";  u16Col = COL_MAGENTA; break;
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
        case el15SCR_MAIN:     vRenderMain(&sSt, psUi, psCtrl, psProf); break;
        case el15SCR_MODE:     vRenderMode(&sSt, psUi, psProf); break;
        case el15SCR_LOAD:     vRenderLoad(&sSt, psUi, psCtrl); break;
        case el15SCR_PLOT:     vRenderPlot(&sSt, psUi, psCtrl, psHist); break;
        case el15SCR_BATT:     vRenderBatt(&sSt, psUi, psCtrl); break;
        case el15SCR_FAULT:    vRenderFault(&sSt, psCtrl); break;
        case el15SCR_MENU:     vRenderMenu(&sSt, psUi, psCtrl); break;
        case el15SCR_DCR:      vRenderDcr(&sSt, psUi, psCtrl); break;
        case el15SCR_PROT:     vRenderProtect(&sSt, psUi, psCtrl); break;
        case el15SCR_COMM:     vRenderComm(&sSt, psUi, psCtrl); break;
        case el15SCR_DIAG:     vRenderDiag(&sSt, psUi, psCtrl); break;
        case el15SCR_PROFILES: vRenderProfiles(&sSt, psUi, psProf); break;
        case el15SCR_SYSTEM:   vRenderSystem(&sSt, psUi, psCtrl, psDisp); break;
        }
        if (eScr != el15SCR_FAULT && psUi->u8HelpPage > 0U) {
            vRenderHelpOverlay(&sSt, eScr, psUi->u8HelpPage);
        } else if (eScr != el15SCR_FAULT && psUi->sTextEdit.bActive) {
            vRenderTextEditPopover(&sSt, &psUi->sTextEdit);
        } else if (eScr != el15SCR_FAULT && psUi->sEdit.bActive) {
            vRenderNumEditPopover(&sSt, &psUi->sEdit);
        }
        if (psUi->pcToast) {
            uint16_t u16Bg = psUi->bToastGood ? COL_GREEN_BG : COL_AMBER_BG;
            uint16_t u16Fg = psUi->bToastGood ? COL_GREEN    : COL_AMBER;
            vEl15StripRect(&sSt, 0, 155, 320, 15, u16Bg);
            vEl15StripRect(&sSt, 0, 155, 320, 1, u16Fg);
            vEl15StripTextCenterAa(&sSt, 160, 157, psUi->pcToast, u16Fg, el15FONT_SM);
        }
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
}
