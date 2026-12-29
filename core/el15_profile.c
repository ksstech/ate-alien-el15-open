// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_profile.c — Persistent predefined test profiles with CRC32 integrity
#include "el15_profile.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static uint32_t u32StoreCrc(const el15_prof_store_t *psStore)
{
    return u32El15Crc32(psStore, offsetof(el15_prof_store_t, u32Crc32));
}

void vEl15ProfInit(el15_prof_store_t *psStore)
{
    if (!psStore) {
        return;
    }
    memset(psStore, 0, sizeof(*psStore));
    psStore->u32Magic     = el15PROF_MAGIC;
    psStore->u8DefaultIdx = 0U;

    // Built-in safe default profile at slot 0
    el15_profile_t *psDef = &psStore->asProf[0];
    strncpy(psDef->acName, "DEFAULT CC", el15PROF_NAME_MAX - 1U);
    psDef->eFunc         = EL15_FUNC_CURR;
    psDef->eOpMode       = EL15_OPMODE_FIXED;
    psDef->u32Set_mA     = 1000U;
    psDef->u32Set_mV     = 60000U;
    psDef->u32Set_mOhm   = 7500000U;
    psDef->u32Set_mW     = 0U;
    psDef->u32Ovp_mV     = 62000U;
    psDef->u32Ocp_mA     = 12500U;
    psDef->u32Opp_mW     = 153000U;
    psDef->u16Otp_degC   = 85U;
    psDef->u32Uvp_mV     = 0U;
    psDef->u32BattCut_mV = 3000U;
    psDef->u32Timer_s    = 0U;
    psDef->u32DcrI1_mA   = 500U;
    psDef->u32DcrI2_mA   = 2000U;
    psDef->u8Sense4W     = 0U;
    psDef->u8Valid       = 1U;

    // Built-in Li-Ion 1S battery discharge preset at slot 1
    el15_profile_t *psBat = &psStore->asProf[1];
    *psBat = *psDef;
    strncpy(psBat->acName, "LI-ION 1S 1A", el15PROF_NAME_MAX - 1U);
    psBat->eOpMode       = EL15_OPMODE_BATT;
    psBat->u32Set_mA     = 1000U;
    psBat->u32Ovp_mV     = 4500U;
    psBat->u32BattCut_mV = 3000U;

    psStore->u32Crc32 = u32StoreCrc(psStore);
}

bool bEl15ProfVerify(const el15_prof_store_t *psStore)
{
    if (!psStore || psStore->u32Magic != el15PROF_MAGIC) {
        return false;
    }
    return psStore->u32Crc32 == u32StoreCrc(psStore);
}

int xEl15ProfSave(el15_prof_store_t *psStore, uint8_t u8Idx, const el15_profile_t *psProf)
{
    if (!psStore || !psProf || u8Idx >= el15PROF_MAX) {
        return -1;
    }
    el15_profile_t *psDst = &psStore->asProf[u8Idx];
    memset(psDst, 0, sizeof(*psDst));
    strncpy(psDst->acName, psProf->acName, el15PROF_NAME_MAX - 1U);
    psDst->eFunc         = psProf->eFunc;
    psDst->eOpMode       = psProf->eOpMode;
    psDst->u32Set_mV     = psProf->u32Set_mV;
    psDst->u32Set_mA     = psProf->u32Set_mA;
    psDst->u32Set_mOhm   = psProf->u32Set_mOhm;
    psDst->u32Set_mW     = psProf->u32Set_mW;
    psDst->u32Ovp_mV     = psProf->u32Ovp_mV;
    psDst->u32Ocp_mA     = psProf->u32Ocp_mA;
    psDst->u32Opp_mW     = psProf->u32Opp_mW;
    psDst->u32Uvp_mV     = psProf->u32Uvp_mV;
    psDst->u32BattCut_mV = psProf->u32BattCut_mV;
    psDst->u32Timer_s    = psProf->u32Timer_s;
    psDst->u32DcrI1_mA   = (psProf->u32DcrI1_mA >= 50U) ? psProf->u32DcrI1_mA : 500U;
    psDst->u32DcrI2_mA   = (psProf->u32DcrI2_mA >= 50U) ? psProf->u32DcrI2_mA : 2000U;
    psDst->u16Otp_degC   = psProf->u16Otp_degC;
    psDst->u8Sense4W     = psProf->u8Sense4W ? 1U : 0U;
    psDst->u8Valid       = 1U;
    psStore->u32Crc32    = u32StoreCrc(psStore);
    return 0;
}

int xEl15ProfDelete(el15_prof_store_t *psStore, uint8_t u8Idx)
{
    if (!bEl15ProfVerify(psStore) || u8Idx == 0U || u8Idx >= el15PROF_MAX) {
        return -1; // Keep slot 0 built-in default always valid
    }
    memset(&psStore->asProf[u8Idx], 0, sizeof(psStore->asProf[u8Idx]));
    if (psStore->u8HasLastUsed && psStore->u8LastUsedIdx == u8Idx) {
        psStore->u8HasLastUsed = 0U;
        psStore->u8LastUsedIdx = psStore->u8DefaultIdx;
    }
    psStore->u32Crc32 = u32StoreCrc(psStore);
    return 0;
}

uint8_t u8El15ProfStepValid(const el15_prof_store_t *psStore, uint8_t u8Cur, int8_t i8Dir)
{
    if (!bEl15ProfVerify(psStore)) {
        return 0U;
    }
    uint8_t u8Idx = u8Cur % el15PROF_MAX;
    for (uint8_t n = 0U; n < el15PROF_MAX; n++) {
        u8Idx = (i8Dir >= 0) ? (uint8_t)((u8Idx + 1U) % el15PROF_MAX)
                             : (uint8_t)((u8Idx + el15PROF_MAX - 1U) % el15PROF_MAX);
        if (psStore->asProf[u8Idx].u8Valid) {
            return u8Idx;
        }
    }
    return psStore->u8DefaultIdx;
}

static __attribute__((noinline)) uint32_t u32ToMilli(float fV)
{
    return (uint32_t)(fV * 1000.0f + 0.5f);
}

void __attribute__((noinline)) vEl15ProfFromCtrl(el15_profile_t *psOut, const el15_ctrl_t *psCtrl,
                                                 const char *pcName, uint8_t u8Slot)
{
    if (!psOut || !psCtrl) return;
    memset(psOut, 0, sizeof(*psOut));
    if (pcName && pcName[0]) {
        strncpy(psOut->acName, pcName, el15PROF_NAME_MAX - 1U);
    } else {
        snprintf(psOut->acName, sizeof(psOut->acName), "PROF P%u", (unsigned)u8Slot);
    }
    psOut->eFunc         = psCtrl->eFunc;
    psOut->eOpMode       = psCtrl->eOpMode;
    psOut->u32Set_mV     = u32ToMilli(psCtrl->fVolt_V);
    psOut->u32Set_mA     = u32ToMilli((psCtrl->eOpMode == EL15_OPMODE_BATT) ? psCtrl->fBatt_A : psCtrl->fCurr_A);
    psOut->u32Set_mOhm   = u32ToMilli(psCtrl->fRes_Ohm);
    psOut->u32Set_mW     = u32ToMilli(psCtrl->fPow_W);
    psOut->u32Ovp_mV     = u32ToMilli(psCtrl->sSafety.sCfg.fOvp_V);
    psOut->u32Ocp_mA     = u32ToMilli(psCtrl->sSafety.sCfg.fOcp_A);
    psOut->u32Opp_mW     = u32ToMilli(psCtrl->sSafety.sCfg.fOpp_W);
    psOut->u16Otp_degC   = (uint16_t)(psCtrl->sSafety.sCfg.fOtp_degC + 0.5f);
    psOut->u32Uvp_mV     = psCtrl->sSafety.sCfg.bUvpEnabled ? u32ToMilli(psCtrl->sSafety.sCfg.fUvp_V) : 0U;
    psOut->u32BattCut_mV = u32ToMilli(psCtrl->fBattCutoff_V);
    psOut->u32DcrI1_mA   = u32ToMilli(psCtrl->fDcrI1_A);
    psOut->u32DcrI2_mA   = u32ToMilli(psCtrl->fDcrI2_A);
    psOut->u8Sense4W     = psCtrl->bRemoteSense ? 1U : 0U;
    psOut->u8Valid       = 1U;
}

static __attribute__((noinline)) float fClampMilli(uint32_t v, uint32_t lo, uint32_t hi)
{
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return (float)v * 1e-3f;
}

int xEl15ProfSelect(el15_prof_store_t *psStore, uint8_t u8Idx, el15_ctrl_t *psCtrl)
{
    if (!bEl15ProfVerify(psStore) || !psCtrl || u8Idx >= el15PROF_MAX) {
        return -1;
    }
    const el15_profile_t *psP = &psStore->asProf[u8Idx];
    if (!psP->u8Valid || (unsigned)psP->eFunc > (unsigned)EL15_FUNC_POW ||
        (unsigned)psP->eOpMode > (unsigned)EL15_OPMODE_DCR) {
        return -1;
    }
    // P1: Force load OFF before applying integer-clamped profile parameters
    xEl15CtrlSetLoad(psCtrl, false);
    psCtrl->eFunc                    = psP->eFunc;
    psCtrl->eOpMode                  = psP->eOpMode;
    psCtrl->fCurr_A                  = fClampMilli(psP->u32Set_mA, 0U, 12000U);
    psCtrl->fVolt_V                  = fClampMilli(psP->u32Set_mV, 100U, 60000U);
    psCtrl->fRes_Ohm                 = fClampMilli(psP->u32Set_mOhm, 100U, 7500000U);
    psCtrl->fPow_W                   = fClampMilli(psP->u32Set_mW, 0U, 150000U);
    psCtrl->fBatt_A                  = fClampMilli(psP->u32Set_mA, 50U, 12000U);
    psCtrl->fBattCutoff_V           = fClampMilli(psP->u32BattCut_mV, 100U, 60000U);
    psCtrl->fDcrI1_A                = fClampMilli(psP->u32DcrI1_mA ? psP->u32DcrI1_mA : 500U, 50U, 12000U);
    psCtrl->fDcrI2_A                = fClampMilli(psP->u32DcrI2_mA ? psP->u32DcrI2_mA : 2000U, 50U, 12000U);
    psCtrl->bRemoteSense            = (psP->u8Sense4W != 0U);
    psCtrl->sSafety.sCfg.fOvp_V        = fClampMilli(psP->u32Ovp_mV, 500U, 62000U);
    psCtrl->sSafety.sCfg.fOcp_A        = fClampMilli(psP->u32Ocp_mA, 100U, 12500U);
    psCtrl->sSafety.sCfg.fOpp_W        = fClampMilli(psP->u32Opp_mW, 500U, 153000U);
    psCtrl->sSafety.sCfg.fOtp_degC        = fClampMilli((uint32_t)psP->u16Otp_degC * 1000U, 50000U, 90000U);
    psCtrl->sSafety.sCfg.fUvp_V        = fClampMilli(psP->u32Uvp_mV, 0U, 60000U);
    psCtrl->sSafety.sCfg.bUvpEnabled  = (psP->u32Uvp_mV > 0U);

    psStore->u8LastUsedIdx = u8Idx;
    psStore->u8HasLastUsed = 1U;
    psStore->u32Crc32      = u32StoreCrc(psStore);
    return 0;
}

const el15_profile_t *psEl15ProfModeBanner(const el15_prof_store_t *psStore, uint8_t *pu8Idx)
{
    if (!bEl15ProfVerify(psStore)) {
        return NULL;
    }
    uint8_t u8Idx = (psStore->u8HasLastUsed && psStore->u8LastUsedIdx < el15PROF_MAX &&
                     psStore->asProf[psStore->u8LastUsedIdx].u8Valid)
                        ? psStore->u8LastUsedIdx
                        : psStore->u8DefaultIdx;
    if (u8Idx >= el15PROF_MAX || !psStore->asProf[u8Idx].u8Valid) {
        return NULL;
    }
    if (pu8Idx) {
        *pu8Idx = u8Idx;
    }
    return &psStore->asProf[u8Idx];
}
