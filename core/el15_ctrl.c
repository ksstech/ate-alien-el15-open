// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ctrl.c — EL15 load control state machine
#include "el15_ctrl.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

uint32_t u32El15Crc32Step(uint32_t u32Crc, const void *pvData, size_t xLen)
{
    const uint8_t *pu8P = (const uint8_t *)pvData;
    for (size_t xI = 0U; xI < xLen; xI++) {
        u32Crc ^= (uint32_t)pu8P[xI];
        for (int iB = 0; iB < 8; iB++) {
            uint32_t u32Mask = -(u32Crc & 1U);
            u32Crc = (u32Crc >> 1) ^ (0xEDB88320U & u32Mask);
        }
    }
    return u32Crc;
}

uint32_t u32El15Crc32(const void *pvData, size_t xLen)
{
    return ~u32El15Crc32Step(0xFFFFFFFFU, pvData, xLen);
}

int xEl15HexNib(char cCh)
{
    if (cCh >= '0' && cCh <= '9') return cCh - '0';
    if (cCh >= 'a' && cCh <= 'f') return cCh - 'a' + 10;
    if (cCh >= 'A' && cCh <= 'F') return cCh - 'A' + 10;
    return -1;
}

int xEl15HexDecode(const char *pcHex, uint8_t *pu8Out, uint32_t u32Cap)
{
    if (!pcHex || !pu8Out) return -1;
    uint32_t u32N = 0U;
    while (*pcHex) {
        int iHi = xEl15HexNib(pcHex[0]);
        int iLo = (pcHex[1] != '\0') ? xEl15HexNib(pcHex[1]) : -1;
        if (iHi < 0 || iLo < 0 || u32N >= u32Cap) return -1;
        pu8Out[u32N++] = (uint8_t)((iHi << 4) | iLo);
        pcHex += 2;
    }
    return (int)u32N;
}

static uint32_t u32SlotCrc(const el15_state_slot_t *psSlot)
{
    return u32El15Crc32(psSlot, offsetof(el15_state_slot_t, u32Crc32));
}

// Exact binary shift-subtract drain: splits 64-bit sub-unit remainder into (whole, micro)
// without pulling libgcc __udivmoddi4 / __aeabi_uldivmod (G-02, G-03).
static void vAccumMicro(uint32_t *pu32Whole, uint32_t *pu32Micro,
                        uint64_t *pu64Rem, uint64_t u64Add, uint32_t u32Unit)
{
    uint64_t u64R = *pu64Rem + u64Add;
    uint32_t u32Inc = 0U;
    if (u64R >= (uint64_t)u32Unit) {
        uint64_t u64Step = (uint64_t)u32Unit;
        uint32_t u32Bit  = 1U;
        while (u32Bit < 0x40000000U && (u64Step << 1) <= u64R) {
            u64Step <<= 1;
            u32Bit  <<= 1;
        }
        while (u32Bit > 0U) {
            if (u64R >= u64Step) {
                u64R   -= u64Step;
                u32Inc += u32Bit;
            }
            u64Step >>= 1;
            u32Bit  >>= 1;
        }
    }
    *pu64Rem = u64R;
    uint32_t u32M = *pu32Micro + u32Inc;
    while (u32M >= 1000000UL) {
        u32M -= 1000000UL;
        (*pu32Whole)++;
    }
    *pu32Micro = u32M;
}

size_t xEl15FmtF(char *pcBuf, size_t xCap, float fVal, uint8_t u8Dec, const char *pcSuffix)
{
    if (!pcBuf || xCap == 0U) return 0U;
    size_t xPos = 0U;
    if (!isfinite(fVal)) {
        const char *pcTag = isnan(fVal) ? "nan" : "inf";
        while (*pcTag && xPos + 1U < xCap) pcBuf[xPos++] = *pcTag++;
        pcBuf[xPos] = '\0';
        return xPos;
    }
    if (u8Dec > 6U) u8Dec = 6U;
    if (fVal < 0.0f) {
        if (xPos + 1U < xCap) pcBuf[xPos++] = '-';
        fVal = -fVal;
    }
    if (fVal >= 4294967294.0f) {
        const char *pcMax = "9.91E+37";
        while (*pcMax && xPos + 1U < xCap) pcBuf[xPos++] = *pcMax++;
        pcBuf[xPos] = '\0';
        return xPos;
    }
    static const uint32_t k_au32Pow10[7] = { 1U, 10U, 100U, 1000U, 10000U, 100000U, 1000000U };
    uint32_t u32Scale = k_au32Pow10[u8Dec];
    uint32_t u32Int   = (uint32_t)fVal;
    uint32_t u32Frac  = (uint32_t)((fVal - (float)u32Int) * (float)u32Scale + 0.5f);
    if (u32Frac >= u32Scale) {
        u32Int++;
        u32Frac -= u32Scale;
    }
    char acDig[12];
    int iN = 0;
    do { acDig[iN++] = (char)('0' + (u32Int % 10U)); u32Int /= 10U; } while (u32Int && iN < 12);
    while (iN-- > 0 && xPos + 1U < xCap) pcBuf[xPos++] = acDig[iN];
    if (u8Dec > 0U && xPos + 1U < xCap) {
        pcBuf[xPos++] = '.';
        for (uint32_t u32D = u32Scale / 10U; u32D > 0U && xPos + 1U < xCap; u32D /= 10U) {
            pcBuf[xPos++] = (char)('0' + (u32Frac / u32D) % 10U);
        }
    }
    if (pcSuffix) {
        while (*pcSuffix && xPos + 1U < xCap) pcBuf[xPos++] = *pcSuffix++;
    }
    pcBuf[xPos] = '\0';
    return xPos;
}

void __attribute__((noinline)) vEl15CtrlResetCounters(el15_ctrl_t *psCtrl)
{
    if (!psCtrl) return;
    psCtrl->sMeas.u32Charge_Ah        = 0U;
    psCtrl->sMeas.u32Charge_uAh       = 0U;
    psCtrl->sMeas.u64ChargeRem_pAs    = 0ULL;
    psCtrl->sMeas.u32Energy_Wh        = 0U;
    psCtrl->sMeas.u32Energy_uWh       = 0U;
    psCtrl->sMeas.u64EnergyRem_100pWs = 0ULL;
    psCtrl->sMeas.u32Elapsed_s        = 0U;
    psCtrl->sMeas.u32Elapsed_us       = 0U;
    psCtrl->sMeas.fIResid_uA          = 0.0f;
    psCtrl->sMeas.fPResid_100uW       = 0.0f;
    psCtrl->sMeas.fCharge_Ah          = 0.0f;
    psCtrl->sMeas.fEnergy_Wh          = 0.0f;
    psCtrl->sMeas.fElapsed_s          = 0.0f;
}

void vEl15CtrlReset(el15_ctrl_t *psCtrl)
{
    if (!psCtrl) {
        return;
    }
    psCtrl->bLoadOn            = false;
    psCtrl->bLoadStartedRemote = false;
    psCtrl->bBattCutoffEvent   = false;
    psCtrl->bTimerDoneEvent    = false;
    psCtrl->bListDoneEvent     = false;
    psCtrl->u16Leak_ms         = 0U;
    psCtrl->eFunc              = EL15_FUNC_CURR;
    psCtrl->eOpMode            = EL15_OPMODE_FIXED;
    psCtrl->fCurr_A            = 0.0f;
    psCtrl->fVolt_V            = 60.0f; // Least-load end
    psCtrl->fRes_Ohm           = 7500.0f;
    psCtrl->fPow_W             = 0.0f;
    psCtrl->fBatt_A            = 1.0f;
    psCtrl->fBattCutoff_V      = 3.0f;
    psCtrl->fDcrI1_A           = 0.5f;
    psCtrl->fDcrI2_A           = 2.0f;
    psCtrl->sTran.eMode        = EL15_TRAN_CONT;
    psCtrl->sTran.fLevelA_A    = 0.1f;
    psCtrl->sTran.fLevelB_A    = 1.0f;
    psCtrl->sTran.fFreq_Hz     = 10.0f;
    psCtrl->sTran.fDuty_pct    = 50.0f;
    psCtrl->sTran.fPwidth_s    = 0.05f;
    psCtrl->sTran.u8ActiveLvl  = (uint8_t)EL15_TRAN_LVL_OFF;
    psCtrl->u32TimerDur_ms     = 0U;
    psCtrl->u32TimerRem_ms     = 0U;
    psCtrl->sList.u8Count      = 2U;
    psCtrl->sList.u16Repeat    = 1U;
    psCtrl->sList.u8ActiveStep = 0U;
    psCtrl->sList.u16ActiveCyc = 0U;
    psCtrl->sList.u32StepRem_ms = 0U;
    psCtrl->sList.bRunning     = false;
    for (uint8_t u8I = 0U; u8I < EL15_LIST_MAX_STEPS; u8I++) {
        psCtrl->sList.asSteps[u8I].eFunc       = EL15_FUNC_CURR;
        psCtrl->sList.asSteps[u8I].fLevel      = (u8I == 1U) ? 1.5f : 0.5f;
        psCtrl->sList.asSteps[u8I].u32Dwell_ms = 2000UL;
    }
    psCtrl->u8BuzzerLvl        = 1U;
    psCtrl->u8BootMode         = 0U;
    psCtrl->bPanelLocked       = false;
    psCtrl->bRemoteSense       = false;
    psCtrl->bDiagUnlocked      = false; // Always re-lock on *RST
    psCtrl->bEcoEnabled        = true;  // #2: Guarded WFI + fan soft-start ON by default
    vEl15PopupClear(&psCtrl->sPopup, true);
    vEl15CtrlResetCounters(psCtrl);
    psCtrl->sMeas.fDcr_Ohm     = NAN;
    vEl15SafetySetDefaults(&psCtrl->sSafety.sCfg);
    if (psCtrl->sSafety.pfGateOff) {
        psCtrl->sSafety.pfGateOff();
    }
}

void vEl15CtrlInit(el15_ctrl_t *psCtrl, void (*pfGateOff)(void))
{
    if (!psCtrl) {
        return;
    }
    memset(psCtrl, 0, sizeof(*psCtrl));
    vEl15SafetyInit(&psCtrl->sSafety, pfGateOff);
    psCtrl->bBtEnabled     = true;
    psCtrl->bBtFailsafeOff = true; // P1 default: force Load OFF on remote link drop
    strncpy(psCtrl->acBleName, "EL15", sizeof(psCtrl->acBleName) - 1U);
    psCtrl->u8HwRev10 = 20U;
    strncpy(psCtrl->acSerial, "SN000000", sizeof(psCtrl->acSerial) - 1U);
    psCtrl->sMeas.fTemp_degC = 25.0f;
    vEl15CtrlReset(psCtrl);
}

bool bEl15ListStepValidHw(el15_func_e eFunc, float fLevel, uint32_t u32Dwell_ms)
{
    static const float k_afMin[4] = { EL15_CURR_MIN, EL15_VOLT_MIN, EL15_RES_MIN, EL15_POW_MIN };
    static const float k_afMax[4] = { EL15_CURR_MAX, EL15_VOLT_MAX, EL15_RES_MAX, EL15_POW_MAX };
    uint8_t u8F = (uint8_t)eFunc;
    if (u8F >= 4U || !isfinite(fLevel) || u32Dwell_ms < EL15_LIST_DWELL_MIN_MS || u32Dwell_ms > EL15_LIST_DWELL_MAX_MS) {
        return false;
    }
    return (fLevel >= k_afMin[u8F] && fLevel <= k_afMax[u8F]);
}

uint8_t __attribute__((noinline)) u8El15ListStepConflict(const el15_ctrl_t *psCtrl, uint8_t u8Idx)
{
    if (!psCtrl || u8Idx >= EL15_LIST_MAX_STEPS) return 2U;
    const el15_list_step_t *psS = &psCtrl->sList.asSteps[u8Idx];
    if (!bEl15ListStepValidHw(psS->eFunc, psS->fLevel, psS->u32Dwell_ms)) return 2U;
    float fLim = (psS->eFunc == EL15_FUNC_CURR) ? psCtrl->sSafety.sCfg.fOcp_A :
                 (psS->eFunc == EL15_FUNC_VOLT) ? psCtrl->sSafety.sCfg.fOvp_V :
                 (psS->eFunc == EL15_FUNC_POW)  ? psCtrl->sSafety.sCfg.fOpp_W : 1e9f;
    return (psS->fLevel > fLim + 1e-5f) ? 1U : 0U;
}

bool bEl15CtrlHasLimitConflict(const el15_ctrl_t *psCtrl, const char **ppcMsg)
{
    if (!psCtrl) return false;
    const char *pcErr = NULL;
    float fOcp_A = psCtrl->sSafety.sCfg.fOcp_A + 1e-5f;
    float fOvp_V = psCtrl->sSafety.sCfg.fOvp_V + 1e-5f;
    float fOpp_W = psCtrl->sSafety.sCfg.fOpp_W + 1e-5f;

    if (psCtrl->eOpMode == EL15_OPMODE_FIXED) {
        if (psCtrl->eFunc == EL15_FUNC_VOLT && psCtrl->fVolt_V > fOvp_V)      pcErr = "SET > OVP!";
        else if (psCtrl->eFunc == EL15_FUNC_CURR && psCtrl->fCurr_A > fOcp_A) pcErr = "SET > OCP!";
        else if (psCtrl->eFunc == EL15_FUNC_POW  && psCtrl->fPow_W  > fOpp_W) pcErr = "SET > OPP!";
    } else if (psCtrl->eOpMode == EL15_OPMODE_BATT) {
        if (psCtrl->fBatt_A > fOcp_A)             pcErr = "DISCH > OCP!";
        else if (psCtrl->fBattCutoff_V > fOvp_V)  pcErr = "CUT > OVP!";
    } else if (psCtrl->eOpMode == EL15_OPMODE_DCR) {
        if (psCtrl->fDcrI1_A > fOcp_A || psCtrl->fDcrI2_A > fOcp_A) pcErr = "PULSE > OCP!";
    } else if (psCtrl->eOpMode == EL15_OPMODE_TRAN) {
        if (psCtrl->sTran.fLevelA_A > fOcp_A || psCtrl->sTran.fLevelB_A > fOcp_A) {
            pcErr = "TRAN > OCP!";
        } else if (psCtrl->sTran.fLevelA_A > EL15_CURR_MAX + 1e-5f || psCtrl->sTran.fLevelB_A > EL15_CURR_MAX + 1e-5f) {
            pcErr = "TRAN > MAX!";
        } else if (psCtrl->sTran.fLevelA_A <= 0.0f && psCtrl->sTran.fLevelB_A <= 0.0f) {
            pcErr = "TRAN I=0!";
        }
    } else if (psCtrl->eOpMode == EL15_OPMODE_LIST) {
        if (psCtrl->sList.u8Count < 1U || psCtrl->sList.u8Count > EL15_LIST_MAX_STEPS) {
            pcErr = "LIST ERR!";
        } else {
            for (uint8_t u8I = 0U; u8I < psCtrl->sList.u8Count && !pcErr; u8I++) {
                uint8_t u8Cf = u8El15ListStepConflict(psCtrl, u8I);
                if (u8Cf == 2U)      pcErr = "LIST ERR!";
                else if (u8Cf == 1U) pcErr = "LIST > OxP!";
            }
        }
    }
    if (pcErr) {
        if (ppcMsg) *ppcMsg = pcErr;
        return true;
    }
    return false;
}

static void __attribute__((noinline)) vCtrlStopLoad(el15_ctrl_t *psCtrl, bool bCallGate)
{
    psCtrl->bLoadOn            = false;
    psCtrl->bLoadStartedRemote = false;
    psCtrl->sList.bRunning     = false;
    psCtrl->sList.u32StepRem_ms = 0U;
    psCtrl->u32TimerRem_ms     = 0U;
    if (bCallGate && psCtrl->sSafety.pfGateOff) {
        psCtrl->sSafety.pfGateOff();
    }
}

int __attribute__((noinline)) xEl15CtrlSetLoad(el15_ctrl_t *psCtrl, bool bOn)
{
    if (!psCtrl) {
        return -1;
    }
    if (bOn && (bEl15SafetyIsTripped(&psCtrl->sSafety) || bEl15CtrlHasLimitConflict(psCtrl, NULL))) {
        // P1: Refuse to turn load ON while any fault is latched or setpoint exceeds OxP limit
        vCtrlStopLoad(psCtrl, true);
        return -1;
    }
    bool bWasOn = psCtrl->bLoadOn;
    psCtrl->bLoadOn = bOn;
    if (bOn) {
        if (!bWasOn) {
            psCtrl->bTimerDoneEvent = false;
            psCtrl->bListDoneEvent  = false;
            psCtrl->u32TimerRem_ms  = (psCtrl->eOpMode != EL15_OPMODE_DCR) ? psCtrl->u32TimerDur_ms : 0U;
            if (psCtrl->eOpMode == EL15_OPMODE_LIST) {
                psCtrl->sList.bRunning      = true;
                psCtrl->sList.u8ActiveStep  = 0U;
                psCtrl->sList.u16ActiveCyc  = 1U;
                psCtrl->sList.u32StepRem_ms = psCtrl->sList.asSteps[0].u32Dwell_ms;
            } else {
                psCtrl->sList.bRunning      = false;
                psCtrl->sList.u32StepRem_ms = 0U;
            }
        }
    } else {
        vCtrlStopLoad(psCtrl, true);
    }
    return 0;
}

void __attribute__((noinline)) vEl15CtrlSetFunc(el15_ctrl_t *psCtrl, el15_func_e eFunc)
{
    if (!psCtrl) {
        return;
    }
    // P1 (A-05): Always force load OFF before changing regulation mode
    (void)xEl15CtrlSetLoad(psCtrl, false);
    psCtrl->eFunc   = eFunc;
    psCtrl->eOpMode = EL15_OPMODE_FIXED;
}

void __attribute__((noinline)) vEl15CtrlSetOpMode(el15_ctrl_t *psCtrl, el15_opmode_e eMode)
{
    if (!psCtrl) {
        return;
    }
    // P1 (A-05): Always force load OFF before changing operating mode
    (void)xEl15CtrlSetLoad(psCtrl, false);
    psCtrl->eOpMode = eMode;
}

int xEl15CtrlSave(el15_ctrl_t *psCtrl, uint8_t u8Slot)
{
    if (!psCtrl || u8Slot >= EL15_SAV_SLOTS) {
        return -1;
    }
    el15_state_slot_t *psS = &psCtrl->asSav[u8Slot];
    // A-23: Zero explicit and implicit struct padding before CRC32
    memset(psS, 0, sizeof(*psS));
    psS->bValid        = true;
    psS->eFunc         = psCtrl->eFunc;
    psS->eOpMode       = psCtrl->eOpMode;
    psS->fCurr_A       = psCtrl->fCurr_A;
    psS->fVolt_V       = psCtrl->fVolt_V;
    psS->fRes_Ohm      = psCtrl->fRes_Ohm;
    psS->fPow_W        = psCtrl->fPow_W;
    psS->fBatt_A       = psCtrl->fBatt_A;
    psS->fBattCutoff_V = psCtrl->fBattCutoff_V;
    psS->u32Crc32      = u32SlotCrc(psS);
    return 0;
}

static bool bInRngF(float fVal, float fLo, float fHi)
{
    return isfinite(fVal) && fVal >= fLo && fVal <= fHi;
}

int xEl15CtrlRecall(el15_ctrl_t *psCtrl, uint8_t u8Slot)
{
    if (!psCtrl || u8Slot >= EL15_SAV_SLOTS) {
        return -1;
    }
    const el15_state_slot_t *psS = &psCtrl->asSav[u8Slot];
    if (!psS->bValid || psS->u32Crc32 != u32SlotCrc(psS)) {
        return -1;
    }
    // A-05: Validate recalled enums and numeric bounds before applying
    if (psS->eFunc > EL15_FUNC_POW || psS->eOpMode > EL15_OPMODE_LIST ||
        !bInRngF(psS->fCurr_A, EL15_CURR_MIN, EL15_CURR_MAX) ||
        !bInRngF(psS->fVolt_V, EL15_VOLT_MIN, EL15_VOLT_MAX) ||
        !bInRngF(psS->fRes_Ohm, EL15_RES_MIN, EL15_RES_MAX) ||
        !bInRngF(psS->fPow_W, EL15_POW_MIN, EL15_POW_MAX) ||
        !bInRngF(psS->fBatt_A, EL15_CURR_MIN, EL15_CURR_MAX) ||
        !bInRngF(psS->fBattCutoff_V, EL15_VOLT_MIN, EL15_VOLT_MAX)) {
        return -1;
    }
    // P1 (A-05): Force load OFF before recalling stored mode/setpoints
    (void)xEl15CtrlSetLoad(psCtrl, false);
    psCtrl->eFunc         = psS->eFunc;
    psCtrl->eOpMode       = psS->eOpMode;
    psCtrl->fCurr_A       = psS->fCurr_A;
    psCtrl->fVolt_V       = psS->fVolt_V;
    psCtrl->fRes_Ohm      = psS->fRes_Ohm;
    psCtrl->fPow_W        = psS->fPow_W;
    psCtrl->fBatt_A       = psS->fBatt_A;
    psCtrl->fBattCutoff_V = psS->fBattCutoff_V;
    return 0;
}

uint16_t u16El15CtrlUpdateMeas(el15_ctrl_t *psCtrl, float fVolt_V, float fCurr_A,
                               float fTemp_degC, float fDt_s,
                               uint16_t u16HwFaultFlags)
{
    if (!psCtrl) {
        return 0U;
    }

    // C-03: Off-state leakage fault (> 50 mA sustained >= 100 ms while load is OFF)
    uint16_t u16EffHwFlt = u16HwFaultFlags;
    if (!psCtrl->bLoadOn && isfinite(fCurr_A) && fabsf(fCurr_A) > 0.05f) {
        uint32_t u32Dt_ms = (fDt_s > 0.0f) ? (uint32_t)(fDt_s * 1000.0f + 0.5f) : 5U;
        if (u32Dt_ms == 0U) u32Dt_ms = 1U;
        if ((uint32_t)psCtrl->u16Leak_ms + u32Dt_ms >= 100U) {
            psCtrl->u16Leak_ms = 100U;
            u16EffHwFlt |= EL15_FLT_LEAK;
        } else {
            psCtrl->u16Leak_ms = (uint16_t)(psCtrl->u16Leak_ms + u32Dt_ms);
        }
    } else {
        psCtrl->u16Leak_ms = 0U;
    }

    uint16_t u16Flt = u16El15SafetyCheck(&psCtrl->sSafety, fVolt_V, fCurr_A, fTemp_degC, psCtrl->bLoadOn, u16EffHwFlt);
    if (u16Flt != EL15_FLT_NONE || bEl15SafetyIsTripped(&psCtrl->sSafety)) {
        vCtrlStopLoad(psCtrl, false);
    }

    psCtrl->sMeas.fVolt_V    = fVolt_V;
    psCtrl->sMeas.fCurr_A    = fCurr_A;
    psCtrl->sMeas.fPow_W     = fVolt_V * fCurr_A;
    psCtrl->sMeas.fRes_Ohm   = (fabsf(fCurr_A) >= 1e-4f) ? (fVolt_V / fCurr_A) : NAN;
    psCtrl->sMeas.fTemp_degC = fTemp_degC;

    // A-02 + A-23: Force 100% fan on NTC/OTP fault; otherwise 2.0 degC hysteresis steps (0..5)
    if ((psCtrl->sSafety.u16ActiveFaults & (EL15_FLT_NTC | EL15_FLT_OTP)) != 0U ||
        !isfinite(fTemp_degC) || fTemp_degC >= (psCtrl->sSafety.sCfg.fOtp_degC - 10.0f)) {
        psCtrl->sMeas.u8FanSpeed = 5U;
    } else {
        static const float k_afUp_degC[5]   = { 35.0f, 45.0f, 55.0f, 65.0f, 75.0f };
        static const float k_afDown_degC[5] = { 33.0f, 43.0f, 53.0f, 63.0f, 73.0f };
        uint8_t u8Sp = psCtrl->sMeas.u8FanSpeed;
        if (u8Sp > 5U) u8Sp = 5U;
        while (u8Sp < 5U && fTemp_degC >= k_afUp_degC[u8Sp]) u8Sp++;
        while (u8Sp > 0U && fTemp_degC < k_afDown_degC[u8Sp - 1U]) u8Sp--;
        psCtrl->sMeas.u8FanSpeed = u8Sp;
    }

    if (psCtrl->bLoadOn && fDt_s > 0.0f && isfinite(fDt_s) && isfinite(fVolt_V) && isfinite(fCurr_A)) {
        // A2/G-02/G-03/G-05: Clamped, error-feedback 64-bit integer Ah/Wh/time integrators
        float fDtClamp_s = (fDt_s > 1.0f) ? 1.0f : fDt_s;
        float fI_A       = (fCurr_A > 0.0f) ? fCurr_A : 0.0f;
        if (fI_A > EL15_HW_CURR_MAX) fI_A = EL15_HW_CURR_MAX;
        float fP_W       = fabsf(fVolt_V) * fI_A;
        if (fP_W > (EL15_HW_VOLT_MAX * EL15_HW_CURR_MAX)) {
            fP_W = EL15_HW_VOLT_MAX * EL15_HW_CURR_MAX;
        }
        uint32_t u32Dt_us = (uint32_t)(fDtClamp_s * 1000000.0f + 0.5f);
        float fQ_uA = fI_A * 1000000.0f + psCtrl->sMeas.fIResid_uA;
        if (fQ_uA < 0.0f) fQ_uA = 0.0f;
        uint32_t u32I_uA = (uint32_t)fQ_uA;
        psCtrl->sMeas.fIResid_uA = fQ_uA - (float)u32I_uA;
        float fE_100uW = fP_W * 10000.0f + psCtrl->sMeas.fPResid_100uW;
        if (fE_100uW < 0.0f) fE_100uW = 0.0f;
        uint32_t u32P_100uW = (uint32_t)fE_100uW;
        psCtrl->sMeas.fPResid_100uW = fE_100uW - (float)u32P_100uW;

        psCtrl->sMeas.u32Elapsed_us += u32Dt_us;
        while (psCtrl->sMeas.u32Elapsed_us >= 1000000UL) {
            psCtrl->sMeas.u32Elapsed_us -= 1000000UL;
            psCtrl->sMeas.u32Elapsed_s++;
        }
        vAccumMicro(&psCtrl->sMeas.u32Charge_Ah, &psCtrl->sMeas.u32Charge_uAh, &psCtrl->sMeas.u64ChargeRem_pAs,
                    (uint64_t)u32I_uA * (uint64_t)u32Dt_us, 3600000000UL);
        vAccumMicro(&psCtrl->sMeas.u32Energy_Wh, &psCtrl->sMeas.u32Energy_uWh, &psCtrl->sMeas.u64EnergyRem_100pWs,
                    (uint64_t)u32P_100uW * (uint64_t)u32Dt_us, 36000000UL);

        psCtrl->sMeas.fElapsed_s = (float)psCtrl->sMeas.u32Elapsed_s + (float)psCtrl->sMeas.u32Elapsed_us * 1e-6f;
        psCtrl->sMeas.fCharge_Ah = (float)psCtrl->sMeas.u32Charge_Ah +
                                   ((float)psCtrl->sMeas.u32Charge_uAh + (float)(uint32_t)psCtrl->sMeas.u64ChargeRem_pAs * (1.0f / 3.6e9f)) * 1e-6f;
        psCtrl->sMeas.fEnergy_Wh = (float)psCtrl->sMeas.u32Energy_Wh +
                                   ((float)psCtrl->sMeas.u32Energy_uWh + (float)(uint32_t)psCtrl->sMeas.u64EnergyRem_100pWs * (1.0f / 3.6e7f)) * 1e-6f;
        if (psCtrl->eOpMode == EL15_OPMODE_BATT && fVolt_V <= psCtrl->fBattCutoff_V) {
            psCtrl->bBattCutoffEvent = true; // A-23: Notify UI/display wake + beep
            vCtrlStopLoad(psCtrl, true);
        } else {
            uint32_t u32Dt_ms = (u32Dt_us + 500UL) / 1000UL;
            if (u32Dt_ms == 0U) u32Dt_ms = 1U;
            // C-08: Timed auto-stop countdown (integer ms, zero float drift)
            if (psCtrl->u32TimerDur_ms > 0U && psCtrl->eOpMode != EL15_OPMODE_DCR) {
                if (u32Dt_ms >= psCtrl->u32TimerRem_ms) {
                    psCtrl->bTimerDoneEvent = true;
                    vCtrlStopLoad(psCtrl, true);
                } else {
                    psCtrl->u32TimerRem_ms -= u32Dt_ms;
                }
            }
            // C-08: Programmable sequence LIST step/cycle advancement
            if (psCtrl->bLoadOn && psCtrl->eOpMode == EL15_OPMODE_LIST && psCtrl->sList.bRunning) {
                if (u32Dt_ms >= psCtrl->sList.u32StepRem_ms) {
                    uint8_t u8Next = (uint8_t)(psCtrl->sList.u8ActiveStep + 1U);
                    if (u8Next >= psCtrl->sList.u8Count) {
                        if (psCtrl->sList.u16Repeat > 0U && psCtrl->sList.u16ActiveCyc >= psCtrl->sList.u16Repeat) {
                            psCtrl->bListDoneEvent = true;
                            vCtrlStopLoad(psCtrl, true);
                        } else {
                            psCtrl->sList.u8ActiveStep  = 0U;
                            psCtrl->sList.u16ActiveCyc  = (psCtrl->sList.u16ActiveCyc < 65535U) ? (uint16_t)(psCtrl->sList.u16ActiveCyc + 1U) : 1U;
                            psCtrl->sList.u32StepRem_ms = psCtrl->sList.asSteps[0].u32Dwell_ms;
                        }
                    } else {
                        psCtrl->sList.u8ActiveStep  = u8Next;
                        psCtrl->sList.u32StepRem_ms = psCtrl->sList.asSteps[u8Next].u32Dwell_ms;
                    }
                } else {
                    psCtrl->sList.u32StepRem_ms -= u32Dt_ms;
                }
            }
        }
    }
    return u16Flt;
}

uint8_t u8El15FanSlewStep(uint8_t u8Cur_pct, uint8_t u8Target_pct,
                          bool bEcoEnabled, bool bThermalFloor)
{
    if (bThermalFloor) {
        return 100U;
    }
    if (u8Target_pct > 100U) {
        u8Target_pct = 100U;
    }
    if (!bEcoEnabled || u8Target_pct <= u8Cur_pct) {
        return u8Target_pct;
    }
    if (u8Cur_pct == 0U) {
        return (u8Target_pct < 25U) ? u8Target_pct : 25U;
    }
    uint8_t u8Next_pct = (uint8_t)(u8Cur_pct + 5U);
    return (u8Next_pct > u8Target_pct) ? u8Target_pct : u8Next_pct;
}

uint32_t u32El15CtrlOperCond(const el15_ctrl_t *psCtrl)
{
    if (!psCtrl) {
        return 0U;
    }
    uint32_t u32Reg = 0U;
    if (psCtrl->bLoadOn)                    u32Reg |= (1U << 12); // Output/load active
    if (psCtrl->eOpMode == EL15_OPMODE_BATT) u32Reg |= (1U << 14); // Battery test mode
    return u32Reg;
}

uint32_t u32El15CtrlQuesCond(const el15_ctrl_t *psCtrl)
{
    if (!psCtrl) {
        return 0U;
    }
    return (uint32_t)u16El15SafetyFaults(&psCtrl->sSafety);
}

__attribute__((noinline)) int xEl15PopupShow(el15_popup_t *psPop, const char *pcText,
                                             int32_t i32Sec, int32_t i32Beep_ms, uint32_t u32Now_ms)
{
    if (!psPop || !pcText || !pcText[0]) return -224;
    if ((uint32_t)i32Sec > el15POPUP_MAX_SEC || (uint32_t)i32Beep_ms > el15POPUP_MAX_BEEP_MS) return -222;
    uint8_t u8Lines = 1U, u8Len = 0U;
    size_t xLen = 0U;
    for (const char *p = pcText; *p; p++, xLen++) {
        if ((uint8_t)*p < 0x20U || (uint8_t)*p > 0x7EU) return -224;
        if (xLen >= el15POPUP_TEXT_CAP - 1U) return -222;
        if (*p == '|') {
            if (++u8Lines > el15POPUP_MAX_LINES) return -222;
            u8Len = 0U;
        } else if (++u8Len > el15POPUP_MAX_LINE_LEN) {
            return -222;
        }
    }
    memcpy(psPop->acText, pcText, xLen + 1U);
    psPop->u16Seconds = (uint16_t)i32Sec;
    psPop->u16Beep_ms = (uint16_t)i32Beep_ms;
    psPop->u32End_ms  = u32Now_ms + ((uint32_t)i32Sec * 1000UL);
    psPop->u16Rem_s   = (uint16_t)i32Sec;
    psPop->u8Active   = 1U;
    psPop->u8Ack      = 0U;
    psPop->u8GoFired  = (i32Sec == 0) ? 1U : 0U;
    psPop->u8LineCnt  = u8Lines;
    psPop->bDirty     = true;
    psPop->bInitBeep  = (i32Beep_ms > 0);
    return 0;
}

__attribute__((noinline)) uint16_t u16El15PopupRem_s(const el15_popup_t *psPop, uint32_t u32Now_ms)
{
    if (!psPop || !psPop->u8Active || psPop->u8GoFired) {
        return 0U;
    }
    int32_t i32Rem_ms = (int32_t)(psPop->u32End_ms - u32Now_ms);
    if (i32Rem_ms <= 0) {
        return 0U;
    }
    return (uint16_t)(((uint32_t)i32Rem_ms + 999UL) / 1000UL);
}

uint16_t u16El15PopupTick(el15_popup_t *psPop, uint32_t u32Now_ms)
{
    if (!psPop || !psPop->u8Active) {
        return 0U;
    }
    uint16_t u16Beep = 0U;
    if (psPop->bInitBeep) {
        psPop->bInitBeep = false;
        u16Beep = psPop->u16Beep_ms;
    }
    if (!psPop->u8GoFired) {
        uint16_t u16Rem = u16El15PopupRem_s(psPop, u32Now_ms);
        if (u16Rem != psPop->u16Rem_s) {
            psPop->u16Rem_s = u16Rem;
            psPop->bDirty   = true;
        }
        if (u16Rem == 0U) {
            psPop->u8GoFired = 1U;
            psPop->bDirty    = true;
            if (psPop->u16Beep_ms > u16Beep) {
                u16Beep = psPop->u16Beep_ms;
            }
        }
    }
    return u16Beep;
}

bool bEl15PopupAck(el15_popup_t *psPop)
{
    if (!psPop || !psPop->u8Active) {
        return false;
    }
    psPop->u8Active = 0U;
    psPop->u8Ack    = 1U;
    psPop->u16Rem_s = 0U;
    psPop->bDirty   = true;
    return true;
}

__attribute__((noinline)) void vEl15PopupClear(el15_popup_t *psPop, bool bResetAck)
{
    if (!psPop) {
        return;
    }
    if (psPop->u8Active) {
        psPop->bDirty = true;
    }
    psPop->u8Active  = 0U;
    psPop->u16Rem_s  = 0U;
    psPop->u8GoFired = 0U;
    psPop->bInitBeep = false;
    if (bResetAck) {
        psPop->u8Ack = 0U;
    }
}
