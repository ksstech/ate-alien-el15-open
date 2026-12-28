// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.c — Option A zero-heap 13-screen Focus Ring strip UI renderer (320x170 RGB565)
// Implements consistent 3-state visual model (Default / Focused / Editing) across all screens.
#include "el15_ui.h"
#include "el15_config.h"
#include "el15_help.h"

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

    // Focus 0: Persisted NVS Profile quick-launcher (L/R cycles valid P0..P7, OK loads & opens mode)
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

    vEl15StripRoundCard(psSt, 6, 22, 308, 18, COL_BLUE_BG, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "NVS PROFILES (%u/%u)", (unsigned)(u8Sel + 1U), (unsigned)el15PROF_MAX);
    vEl15StripTextAa(psSt, 12, 25, acBuf, COL_TEXT, el15FONT_SM);
    vDrawPill(psSt, 224, 24, 40, 14, !bEdit ? COL_GREEN : COL_PILL_BG, !bEdit ? COL_DARK : COL_MUTED, "LOAD");
    vDrawPill(psSt, 268, 24, 42, 14, bEdit ? COL_AMBER : COL_PILL_BG, bEdit ? COL_DARK : COL_MUTED, "EDIT");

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
            vFmtProfSetpoint(psP, acBuf, sizeof(acBuf));
            vEl15StripTextRightAa(psSt, 306, (int16_t)(y + 4), acBuf, COL_GREEN, el15FONT_SM);
        } else {
            snprintf(acBuf, sizeof(acBuf), "P%u  (Empty - EDIT to add)", (unsigned)u8Idx);
            vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), acBuf, COL_MUTED, el15FONT_SM);
        }
    }
    vDrawFooter(psSt, bEdit ? "U/D:Slot  L/R:Mode  OK:Edit  Back"
                            : "U/D:Slot  L/R:Mode  OK:Load  Back");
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
    vEl15StripRoundCard(psSt, 6, 22, 308, 18, COL_BLUE_BG, COL_BORDER);
    snprintf(acBuf, sizeof(acBuf), "EDIT PROFILE P%u (%u/9)", (unsigned)u8Slot, (unsigned)(u8Sel + 1U));
    vEl15StripTextAa(psSt, 12, 25, acBuf, COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 308, 25, "AUTO-SAVE", COL_GREEN, el15FONT_SM);

    uint8_t u8First = (u8Sel >= 5U) ? (uint8_t)(u8Sel - 4U) : 0U;
    for (uint8_t r = 0U; r < 5U; r++) {
        uint8_t i = (uint8_t)(u8First + r);
        int16_t y = (int16_t)(44 + r * 22);
        vDrawFocusCard(psSt, 6, y, 308, 20, (i == u8Sel));
        vEl15StripTextAa(psSt, 14, (int16_t)(y + 4), apcLbl[i], COL_TEXT, el15FONT_SM);

        uint16_t u16Vc = COL_TEXT;
        acBuf[0] = '\0';
        if (psP) {
            switch (i) {
            case 0U: snprintf(acBuf, sizeof(acBuf), "%.14s", psP->acName); u16Vc = COL_CYAN; break;
            case 1U:
                snprintf(acBuf, sizeof(acBuf), "%s",
                         (psP->eOpMode == EL15_OPMODE_BATT) ? "BATT" :
                         (psP->eOpMode == EL15_OPMODE_DCR)  ? "DCR"  : pcFuncTag(psP->eFunc));
                u16Vc = COL_GREEN;
                break;
            case 2U: vFmtProfSetpoint(psP, acBuf, sizeof(acBuf)); u16Vc = COL_CYAN; break;
            case 3U: snprintf(acBuf, sizeof(acBuf), "%.2f V", (double)psP->u32BattCut_mV / 1000.0); u16Vc = COL_AMBER; break;
            case 4U: snprintf(acBuf, sizeof(acBuf), "%.1f V", (double)psP->u32Ovp_mV / 1000.0); u16Vc = COL_YELLOW; break;
            case 5U: snprintf(acBuf, sizeof(acBuf), "%.1f A", (double)psP->u32Ocp_mA / 1000.0); u16Vc = COL_CYAN; break;
            case 6U: snprintf(acBuf, sizeof(acBuf), "%.1f W", (double)psP->u32Opp_mW / 1000.0); u16Vc = COL_MAGENTA; break;
            case 7U: snprintf(acBuf, sizeof(acBuf), "%u °C", (unsigned)psP->u16Otp_degC); u16Vc = COL_AMBER; break;
            case 8U: snprintf(acBuf, sizeof(acBuf), "%s", psP->u8Sense4W ? "4-WIRE" : "2-WIRE"); u16Vc = COL_YELLOW; break;
            }
        }
        vEl15StripTextRightAa(psSt, 306, (int16_t)(y + 4), acBuf, u16Vc, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D:Field  OK:Edit/Cycle  Back:Profiles");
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

// ###################################### 12. DIAG INFO (3 Focusable Cards) ######################

static void vRenderDiag(el15_strip_t *psSt, const el15_ui_state_t *psUi, const el15_ctrl_t *psCtrl)
{
    uint8_t u8F = psUi->u8Focus % 3U;

    char acIdn[44];
    vEl15StripRoundCard(psSt, 6, 24, 308, 58, COL_CARD, COL_BORDER);
    snprintf(acIdn, sizeof(acIdn), "EL15-OPEN v%s  HW%u.%u  %.12s",
             EL15_FW_VERSION, (unsigned)(psCtrl->hw_rev10 / 10U),
             (unsigned)(psCtrl->hw_rev10 % 10U), psCtrl->serial);
    vEl15StripTextAa(psSt, 14, 28, acIdn, COL_TEXT, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 41, "MCU: AT32F403A @ 240MHz  RAM: 224KB", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 54, "FLASH: 1024KB  LFS: 304KB  BL: SAFE", COL_MUTED, el15FONT_SM);
    vEl15StripTextAa(psSt, 14, 67, "SELF-TEST: PASS  SCPI: USB + BLE/ATK", COL_GREEN, el15FONT_SM);

    vDrawFocusCard(psSt, 6, 88, 100, 60, (u8F == 0U));
    vEl15StripTextCenterAa(psSt, 56, 95, "SYST:DIAG", COL_AMBER, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 56, 111, psCtrl->diag_unlocked ? "OPEN" : "LOCK",
                           psCtrl->diag_unlocked ? COL_AMBER : COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 56, 132, "Volatile", COL_MUTED, el15FONT_SM);

    vDrawFocusCard(psSt, 110, 88, 100, 60, (u8F == 1U));
    vEl15StripTextCenterAa(psSt, 160, 95, "SCPI HELP", COL_CYAN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 160, 111, "9 TOPICS", COL_TEXT, el15FONT_MD);
    vEl15StripTextCenterAa(psSt, 160, 132, "Cmd Ref", COL_MUTED, el15FONT_SM);

    vDrawFocusCard(psSt, 214, 88, 100, 60, (u8F == 2U));
    vEl15StripTextCenterAa(psSt, 264, 95, "ENTER DFU", psCtrl->diag_unlocked ? COL_RED : COL_CYAN, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 264, 111, "2E3C:5745", COL_TEXT, el15FONT_SM);
    vEl15StripTextCenterAa(psSt, 264, 132, psCtrl->diag_unlocked ? "OK:Reboot" : "Lock DIAG",
                           COL_MUTED, el15FONT_SM);

    vDrawFooter(psSt, "L/R:Focus  OK:Execute  Back:Return");
}

// ###################################### 13. SCPI HELP 3x3 MATRIX & TOPIC VIEWER ################

static void vRenderScpiHelpMatrix(el15_strip_t *psSt, const el15_ui_state_t *psUi)
{
    static const uint16_t au16Col[9] = {
        COL_CYAN, COL_GREEN, COL_RED,
        COL_YELLOW, COL_AMBER, COL_MAGENTA,
        COL_CYAN, COL_GREEN, COL_AMBER
    };
    uint8_t u8Sel = psUi->u8Focus % el15HELP_TOPIC_COUNT;
    for (uint8_t i = 0U; i < el15HELP_TOPIC_COUNT; i++) {
        const el15_help_topic_t *t = psEl15HelpTopic(i);
        if (!t) continue;
        int16_t r = (int16_t)(i / 3U);
        int16_t c = (int16_t)(i % 3U);
        int16_t x = (int16_t)(6 + c * 104);
        int16_t y = (int16_t)(24 + r * 43);
        bool bSel = (i == u8Sel);
        vDrawFocusCard(psSt, x, y, 100, 39, bSel);
        vEl15StripRect(psSt, (int16_t)(x + 4), (int16_t)(y + 4), 92, 3, au16Col[i]);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 50), (int16_t)(y + 10), t->pcTitle, COL_TEXT, el15FONT_SM);
        vEl15StripTextCenterAa(psSt, (int16_t)(x + 50), (int16_t)(y + 24), t->pcSub, COL_MUTED, el15FONT_SM);
    }
    vDrawFooter(psSt, "U/D/L/R:Topic  OK:Read  Back:Return");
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
    vEl15StripRoundCard(psSt, 6, 22, 308, 18, COL_BLUE_BG, COL_BORDER);
    snprintf(acHdr, sizeof(acHdr), "SCPI: %s (%u-%u/%u)",
             t ? t->pcTitle : "HELP", (unsigned)(u8Top + 1U), (unsigned)u8End, (unsigned)u8Total);
    vEl15StripTextAa(psSt, 12, 25, acHdr, COL_TEXT, el15FONT_SM);
    vEl15StripTextRightAa(psSt, 308, 25, bDiag ? "DIAG:ON" : "DIAG:OFF",
                          bDiag ? COL_AMBER : COL_MUTED, el15FONT_SM);

    vEl15StripRoundCard(psSt, 6, 43, 308, 108, COL_CARD, COL_BORDER);
    for (uint8_t r = 0U; r < u8VisRows; r++) {
        uint8_t u8Idx = (uint8_t)(u8Top + r);
        if (u8Idx >= u8Total) break;
        uint8_t u8Sty = el15HSTY_BODY;
        const char *pcLn = pcEl15HelpVisibleLine(u8Topic, bDiag, u8Idx, &u8Sty);
        if (!pcLn) break;
        uint16_t u16Col = (u8Sty == el15HSTY_HEAD) ? COL_AMBER
                        : ((u8Sty == el15HSTY_CODE) ? COL_CYAN : COL_TEXT);
        vEl15StripTextAa(psSt, 12, (int16_t)(48 + r * 17), pcLn, u16Col, el15FONT_SM);
    }

    // Compact scrollbar on right inner edge when content scrolls
    if (u8Total > u8VisRows) {
        int16_t sbY = 47, sbH = 100;
        vEl15StripRect(psSt, 309, sbY, 3, sbH, COL_GRID);
        int16_t thH = (int16_t)((sbH * (int16_t)u8VisRows) / (int16_t)u8Total);
        if (thH < 12) thH = 12;
        int16_t thY = (int16_t)(sbY + ((sbH - thH) * (int16_t)u8Top) / (int16_t)u8MaxTop);
        vEl15StripRect(psSt, 309, thY, 3, thH, COL_SEL);
    }
    vDrawFooter(psSt, "U/D:Line  L/R:Page  Back:Topics");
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

// ###################################### FOCUS-LINKED CONTEXT HELP (ISO 9241-13) ################

typedef struct {
    const char *pcTitle;
    const char *apcL[5];
} el15_help_card_t;

static void vResolveFocusHelp(el15_screen_e eScr, const el15_ui_state_t *psUi, el15_help_card_t *psOut)
{
    uint8_t f = psUi->u8Focus;
    static const el15_help_card_t kMenu[8] = {
        { "HELP: MENU > MODE (1/2)", {
            "Select load mode: CC, CV, CR, CP,",
            "Battery Test (BATT), or DCR Pulse.",
            "Switching mode forces Load OFF (P1).",
            "OK: Open mode list  | Back: Return",
            "SCPI: FUNC <mode> ; FUNC:MODE <op>" } },
        { "HELP: MENU > PROTECT (1/2)", {
            "Configure latched safety trip limits:",
            "OVP, OCP, OPP, OTP, UVP & Fault Clear.",
            "Keep limits 5-20% above setpoint.",
            "OK: Open limits     | Back: Return",
            "SCPI: VOLT:PROT / CURR:PROT / POW:PROT" } },
        { "HELP: MENU > GRAPHS (1/2)", {
            "Live & frozen V/I/P trend plot.",
            "5/15/30/60/300s switch never clears.",
            "T1: 200Hz (15s)  T2: 10Hz min/max.",
            "OK: Open plot       | Back: Return",
            "SCPI: DISP:PLOT:WIND <5|15|30|60|300>" } },
        { "HELP: MENU > PROFILES (1/2)", {
            "8 named NVS test profiles (P0..P7).",
            "Use L/R to pick LOAD or EDIT mode.",
            "EDIT sets Name, Mode, Setpoint & OxP.",
            "OK: Open profiles   | Back: Return",
            "SCPI: PROF:LOAD / PROF:SAV / PROF:LIST?" } },
        { "HELP: MENU > SENSE (1/2)", {
            "Toggle 2-Wire (banana) vs 4-Wire",
            "(XT30 Kelvin remote voltage sense).",
            "Compensates lead drop; OVP stays at",
            "input terminals. OK toggles & saves.",
            "SCPI: VOLT:SENS INT | EXT" } },
        { "HELP: MENU > COMM (1/2)", {
            "USB-C CDC is always active for SCPI.",
            "Toggle BLE+SPP radio & 4-Wire sense.",
            "BT auto-demuxes SCPI and atk-xtool.",
            "OK: Open comm cfg   | Back: Return",
            "SCPI: SYST:COMM:BLE:ENAB / NAME" } },
        { "HELP: MENU > SYSTEM (1/2)", {
            "Configure LCD Brightness, Dim Level,",
            "Screen Saver delay, Buzzer, Boot",
            "Screen, or Factory Reset (*RST).",
            "All changes persist to LittleFS.",
            "SCPI: DISP:BRIG / SAV:TIM / BOOT:MODE" } },
        { "HELP: MENU > DIAG (1/2)", {
            "View firmware version, MCU/Flash",
            "health, volatile SYST:DIAG unlock,",
            "and bootloader DFU entry.",
            "SYST:DIAG resets locked on *RST.",
            "SCPI: *IDN? / DIAG:HW? / SYST:DIAG" } },
    };
    static const el15_help_card_t kMode[6] = {
        { "HELP: MODE > CC (1/2)", {
            "Constant Current (0.000 - 12.000 A).",
            "Sinks fixed current regardless of V.",
            "Setpoint capped at OCP limit.",
            "OK: Enter CC mode (Load OFF first).",
            "SCPI: FUNC CURR ; CURR <amps>" } },
        { "HELP: MODE > CV (1/2)", {
            "Constant Voltage (0.10 - 60.00 V).",
            "Sinks current to hold DUT at target V.",
            "Lower CV = higher load! Cap <= OVP.",
            "OK: Enter CV mode (Load OFF first).",
            "SCPI: FUNC VOLT ; VOLT <volts>" } },
        { "HELP: MODE > CR (1/2)", {
            "Constant Resistance (0.1 - 7500 Ohm).",
            "Sinks I = V / R like a power resistor.",
            "Default 7500 Ohm = minimum load.",
            "OK: Enter CR mode (Load OFF first).",
            "SCPI: FUNC RES ; RES <ohms>" } },
        { "HELP: MODE > CP (1/2)", {
            "Constant Power (0.00 - 150.00 W).",
            "Sinks I = P / V up to 150 W max.",
            "Setpoint capped at OPP limit.",
            "OK: Enter CP mode (Load OFF first).",
            "SCPI: FUNC POW ; POW <watts>" } },
        { "HELP: MODE > BATT (1/2)", {
            "Battery Capacity Discharge Test.",
            "Integrates Ah/Wh at fixed Disch I",
            "and stops Load when V <= Cutoff V.",
            "OK: Enter BATT test (Load OFF first).",
            "SCPI: FUNC:MODE BATT ; BATT:LEV / CUT" } },
        { "HELP: MODE > DCR (1/2)", {
            "DC Internal Resistance (mOhm).",
            "Applies 2-step I1/I2 pulse: R=dV/dI.",
            "Use 4-Wire XT30 sense for accuracy.",
            "OK: Enter DCR test (Load OFF first).",
            "SCPI: FUNC:MODE DCR ; MEAS:DCR?" } },
    };
    static const el15_help_card_t kProt[6] = {
        { "HELP: PROTECT > OVP (1/2)", {
            "Over-Voltage Protection (0.5-62.0 V).",
            "Latches Load OFF if DUT V > OVP.",
            "Set 5-20% above CV / expected DUT V.",
            "OK: Edit & save to Flash.",
            "SCPI: VOLT:PROT <volts>" } },
        { "HELP: PROTECT > OCP (1/2)", {
            "Over-Current Protection (0.1-12.5 A).",
            "Latches Load OFF if I > OCP.",
            "Set 10-20% above CC / BATT / DCR I.",
            "OK: Edit & save to Flash.",
            "SCPI: CURR:PROT <amps>" } },
        { "HELP: PROTECT > OPP (1/2)", {
            "Over-Power Protection (0.5-153.0 W).",
            "Protects 150 W MOSFET stage from",
            "excess power dissipation.",
            "OK: Edit & save to Flash.",
            "SCPI: POW:PROT <watts>" } },
        { "HELP: PROTECT > OTP (1/2)", {
            "Over-Temperature Trip (50 - 90 C).",
            "Monitored continuously on heatsink",
            "NTC (PA6). Latches Load OFF on trip.",
            "OK: Edit & save to Flash.",
            "SCPI: SYST:TEMP:PROT <degC>" } },
        { "HELP: PROTECT > UVP (1/2)", {
            "Under-Voltage Protection (0 = OFF).",
            "When > 0 V and Load ON, trips if",
            "input drops below UVP threshold.",
            "OK: Edit (0.00 disables) & save.",
            "SCPI: VOLT:OFF <volts>" } },
        { "HELP: PROTECT > CLEAR (1/2)", {
            "Clears latched fault register once",
            "the physical fault condition is gone.",
            "Load ON stays blocked while tripped.",
            "OK: Clear latched faults now.",
            "SCPI: INP:PROT:CLE ; INP:PROT:TRIP?" } },
    };
    static const el15_help_card_t kLoad[3] = {
        { "HELP: LOAD > SETPOINT (1/2)", {
            "Edit target value for active mode.",
            "Popover caps max at active OxP limit.",
            "Red SET > OxP! warning blocks Load ON.",
            "OK: Open Digit Popover & save.",
            "SCPI: CURR / VOLT / RES / POW" } },
        { "HELP: LOAD > PLOT & TIME (1/2)", {
            "Shows elapsed timer, Ah/Wh & load R.",
            "Press OK to open live V/I/P waveform",
            "without clearing recorded history.",
            "Back from PLOT returns to this screen.",
            "SCPI: MEAS:AHO? / MEAS:WHO? / ETIM?" } },
        { "HELP: LOAD > OxP SUMMARY (1/2)", {
            "Displays active OVP/OCP/OPP/OTP.",
            "Press OK to jump directly to PROTECT",
            "and edit safety thresholds.",
            "Back from PROTECT returns right here.",
            "SCPI: VOLT:PROT? ; CURR:PROT?" } },
    };
    static const el15_help_card_t kBatt[4] = {
        { "HELP: BATT > DISCH I (1/2)", {
            "Constant battery discharge current",
            "(0.05 - 12.00 A, capped at OCP).",
            "Red >OCP! warns if current > OCP.",
            "OK: Open Digit Popover & save.",
            "SCPI: BATT:LEV <amps>" } },
        { "HELP: BATT > CUTOFF V (1/2)", {
            "End-of-discharge voltage (0.1-60 V).",
            "Automatically turns Load OFF when",
            "battery V drops to/below Cutoff V.",
            "OK: Open Digit Popover & save.",
            "SCPI: BATT:CUT <volts>" } },
        { "HELP: BATT > RESET Ah/Wh (1/2)", {
            "Clears accumulated Ah, Wh, and",
            "elapsed discharge timer to zero.",
            "Does not change Disch I or Cutoff V.",
            "OK: Zero battery counters now.",
            "SCPI: MEAS:AHO? ; MEAS:WHO?" } },
        { "HELP: BATT > GRAPHS (1/2)", {
            "Opens live 5-300 s discharge curve.",
            "Hold trace with OK to inspect voltage",
            "sag with exact cursor popup.",
            "OK: Open GRAPHS  | Back: Return here.",
            "SCPI: DISP:PLOT:WIND <sec>" } },
    };
    static const el15_help_card_t kDcr[3] = {
        { "HELP: DCR > I1 PULSE (1/2)", {
            "Low current step for 2-pulse DCR.",
            "Range 0.05 - 12.00 A (capped at OCP).",
            "Keep I1 < I2 (e.g. 0.50 A / 2.00 A).",
            "OK: Open Digit Popover & save.",
            "SCPI: MEAS:DCR?" } },
        { "HELP: DCR > I2 PULSE (1/2)", {
            "High current step for 2-pulse DCR.",
            "R_int = (V1 - V2) / (I2 - I1).",
            "Use 4W XT30 leads for mOhm accuracy.",
            "OK: Open Digit Popover & save.",
            "SCPI: VOLT:SENS EXT ; MEAS:DCR?" } },
        { "HELP: DCR > RUN PULSE (1/2)", {
            "Runs a brief 2-step load pulse to",
            "calculate DC internal resistance.",
            "Requires DAC calibration enabled.",
            "OK: Trigger measurement.",
            "SCPI: MEAS:DCR?" } },
    };
    static const el15_help_card_t kMain[2] = {
        { "HELP: IDLE > PROFILE (1/2)", {
            "Quick-launch saved NVS profiles.",
            "L/R steps across valid slots (P0..P7).",
            "OK loads profile & opens its mode.",
            "Create/edit slots in MENU > PROFILES.",
            "SCPI: PROF:LOAD <0..7> ; PROF:LIST?" } },
        { "HELP: IDLE > OxP LIMITS (1/2)", {
            "Active OVP / OCP / OPP / OTP summary.",
            "Passive voltmeter runs with Load OFF.",
            "OK jumps directly to PROTECT editor.",
            "Back from PROTECT returns to IDLE.",
            "SCPI: VOLT:PROT? ; CURR:PROT?" } },
    };
    static const el15_help_card_t kSys[6] = {
        { "HELP: SYS > BRIGHTNESS (1/2)", {
            "Active LCD backlight level (1 - 10).",
            "Maps linearly to 1 kHz PWM (19-100%).",
            "Lower levels reduce USB-C power draw.",
            "OK: Open Digit Popover & save.",
            "SCPI: DISP:BRIG <1..10>" } },
        { "HELP: SYS > DIM LEVEL (1/2)", {
            "Backlight level while dimmed (0-10).",
            "0 = backlight OFF during dim period.",
            "Any key or fault wakes immediately.",
            "OK: Open Digit Popover & save.",
            "SCPI: DISP:DIM:LEV <0..10>" } },
        { "HELP: SYS > SCREEN SAVER (1/2)", {
            "Idle time before LCD sleep (0% BL).",
            "Cycles: OFF / 1 / 5 / 10 / 30 min.",
            "Tip: Hold Home 1s to sleep now.",
            "OK: Cycle delay & save to Flash.",
            "SCPI: DISP:SAV:TIM <sec>" } },
        { "HELP: SYS > BUZZER (1/2)", {
            "Audible feedback volume (OFF, 1..4).",
            "Drives onboard buzzer on PA10.",
            "Persists across reboots in LittleFS.",
            "OK: Cycle level & save to Flash.",
            "SCPI: SYST:ERR?" } },
        { "HELP: SYS > BOOT SCREEN (1/2)", {
            "Screen displayed after power-up:",
            "MAIN (standby) or CC/CV/CR/CP/BATT/DCR.",
            "Load ALWAYS powers up OFF (P1 safe).",
            "OK: Cycle boot screen & save.",
            "SCPI: SYST:BOOT:MODE <screen>" } },
        { "HELP: SYS > FACTORY *RST (1/2)", {
            "Restores default setpoints, OxP,",
            "brightness, and locks SYST:DIAG.",
            "Does NOT erase saved NVS profiles.",
            "OK: Reset defaults now & save.",
            "SCPI: *RST" } },
    };
    static const el15_help_card_t kComm[6] = {
        { "HELP: COMM > USB-CDC (1/2)", {
            "Single-cable USB-C power + SCPI.",
            "Always active at 1209:E115 CDC-ACM.",
            "Supports hands-free SRAM SCPI OTA.",
            "Read-only status row.",
            "SCPI: *IDN? ; SYST:HELP:HEAD?" } },
        { "HELP: COMM > BLE RADIO (1/2)", {
            "Enables/disables onboard BT module.",
            "Advertises BLE FFF0 + Classic SPP.",
            "Turning OFF saves ~15-20 mA USB draw.",
            "OK: Toggle radio & save to Flash.",
            "SCPI: SYST:COMM:BLE:ENAB ON|OFF" } },
        { "HELP: COMM > BT PROFILE (1/2)", {
            "Dual-mode BLE + SPP serial bridge.",
            "Auto-demuxes ASCII SCPI and binary",
            "atk-xtool frames simultaneously.",
            "Read-only status row.",
            "SCPI: SYST:COMM:BLE:ENAB?" } },
        { "HELP: COMM > BT NAME (1/2)", {
            "Bluetooth broadcast name (<= 9 ch).",
            "Configure via SCPI command below.",
            "Takes effect on BT radio re-init.",
            "Default: EL15.",
            "SCPI: SYST:COMM:BLE:NAME \"NAME\"" } },
        { "HELP: COMM > FAILSAFE (1/2)", {
            "Action if remote link drops while",
            "load is running: P1 default forces",
            "Load OFF for bench safety.",
            "Read-only P1 policy.",
            "SCPI: INP OFF" } },
        { "HELP: COMM > SENSE 4W (1/2)", {
            "Switches 2-Wire banana vs 4-Wire",
            "XT30 Kelvin voltage sensing.",
            "Eliminates high-current lead IR drop.",
            "OK: Toggle 2W/4W & save to Flash.",
            "SCPI: VOLT:SENS INT | EXT" } },
    };
    static const el15_help_card_t kDiag[3] = {
        { "HELP: DIAG > SYST:DIAG (1/2)", {
            "Volatile gate required before DFU",
            "or SCPI OTA firmware commits.",
            "Automatically re-locks on *RST/boot.",
            "OK: Toggle LOCK / OPEN.",
            "SCPI: SYST:DIAG ON | OFF" } },
        { "HELP: DIAG > SCPI HELP (1/2)", {
            "Opens 3x3 categorized SCPI Command",
            "& Syntax Reference (9 topics),",
            "matching ate-atorch-t3-open.",
            "OK: Open 9-topic SCPI matrix.",
            "SCPI: SYST:HELP:TOP? ; SYST:HELP?" } },
        { "HELP: DIAG > ENTER DFU (1/2)", {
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
        psOut->pcTitle = (psUi->u8SubAction == 0U) ? "HELP: PROFILES (LOAD) (1/2)"
                                                   : "HELP: PROFILES (EDIT) (1/2)";
        psOut->apcL[0] = "U/D : Select slot P0..P7.";
        psOut->apcL[1] = "L/R : Switch LOAD vs EDIT mode.";
        psOut->apcL[2] = (psUi->u8SubAction == 0U) ? "OK  : Load slot & open its mode."
                                                   : "OK  : Open direct field editor.";
        psOut->apcL[3] = "Empty slots can be created in EDIT.";
        psOut->apcL[4] = "SCPI: PROF:LOAD / PROF:SAV / PROF:LIST?";
        return;
    case el15SCR_PROF_EDIT:
        psOut->pcTitle = "HELP: EDIT PROFILE (1/2)";
        psOut->apcL[0] = "Edit Name, Mode, Setpoint, Cutoff,";
        psOut->apcL[1] = "OVP, OCP, OPP, OTP & 2W/4W directly.";
        psOut->apcL[2] = "Each OK saves to Flash without";
        psOut->apcL[3] = "disturbing the live load.";
        psOut->apcL[4] = "Back: Return to PROFILES list.";
        return;
    case el15SCR_PLOT:
        psOut->pcTitle = (psUi->psPlot && psUi->psPlot->bPaused) ? "HELP: PLOT (HOLD) (1/2)"
                                                                 : "HELP: PLOT (LIVE) (1/2)";
        psOut->apcL[0] = "U/D : Window 5/15/30/60/300s (no clr)";
        psOut->apcL[1] = "OK  : Toggle LIVE <-> HOLD snapshot";
        psOut->apcL[2] = "L/R : Pan cursor (T1 200Hz -> T2 10Hz)";
        psOut->apcL[3] = "Back: HOLD -> LIVE -> Previous screen";
        psOut->apcL[4] = "SCPI: DISP:PLOT:WIND <5|15|30|60|300>";
        return;
    default:
        psOut->pcTitle = "HELP: INSTRUMENT (1/2)";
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
    const int16_t px = 8, py = 22, pw = 304, ph = 130;
    vEl15StripRoundCard(psSt, px, py, pw, ph, COL_BAR, COL_SEL);
    vEl15StripRoundRect(psSt, (int16_t)(px + 1), (int16_t)(py + 1), (int16_t)(pw - 2), 19, COL_BLUE_BG);

    el15_help_card_t sCard;
    if (psUi->u8HelpPage == 1U) {
        vResolveFocusHelp(eScr, psUi, &sCard);
    } else {
        sCard.pcTitle  = "HELP: GLOBAL & SCPI (2/2)";
        sCard.apcL[0]  = "Gear : MENU      | Hold 1s: HELP";
        sCard.apcL[1]  = "Home : Operating | Hold 1s: LCD Sleep";
        sCard.apcL[2]  = "Pwr  : Load OFF  | Hold 1s: Key Lock";
        sCard.apcL[3]  = "Back : 1 lvl up  | Popover: Abort";
        sCard.apcL[4]  = "SCPI : SYST:HELP:HEAD? / SYNT? / JSON?";
    }

    vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 4), sCard.pcTitle, COL_TEXT, el15FONT_SM);
    for (int i = 0; i < 5; i++) {
        uint16_t col = (i == 4) ? COL_CYAN : COL_TEXT;
        vEl15StripTextAa(psSt, (int16_t)(px + 8), (int16_t)(py + 27 + i * 16), sCard.apcL[i], col, el15FONT_SM);
    }
    vEl15StripTextCenterAa(psSt, (int16_t)(px + pw / 2), (int16_t)(py + ph - 15),
                           (psUi->u8HelpPage == 2U) ? "L/R:Page   OK:SCPI Ref   Back:Close"
                                                    : "L/R:Page (1/2)   OK / Back:Close",
                           COL_AMBER, el15FONT_SM);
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
    case el15SCR_PROFILES:   pcTag = "PROF"; u16Col = COL_AMBER; break;
    case el15SCR_SYSTEM:     pcTag = "SYS";  u16Col = COL_MAGENTA; break;
    case el15SCR_PROF_EDIT:  pcTag = "EDIT"; u16Col = COL_AMBER; break;
    case el15SCR_SCPI_HELP:  pcTag = "HELP"; u16Col = COL_CYAN; break;
    case el15SCR_SCPI_TOPIC: pcTag = "SCPI"; u16Col = COL_CYAN; break;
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
            uint16_t u16Bg = psUi->bToastGood ? COL_GREEN_BG : COL_AMBER_BG;
            uint16_t u16Fg = psUi->bToastGood ? COL_GREEN    : COL_AMBER;
            vEl15StripRect(&sSt, 0, 155, 320, 15, u16Bg);
            vEl15StripRect(&sSt, 0, 155, 320, 1, u16Fg);
            vEl15StripTextCenterAa(&sSt, 160, 157, psUi->pcToast, u16Fg, el15FONT_SM);
        }
        pfFlush(y, sh, pu16StripBuf, pvUd);
    }
}
