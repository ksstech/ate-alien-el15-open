// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_profile.c — Persistent predefined test profiles with CRC32 integrity
#include "el15_profile.h"

#include <stddef.h>
#include <string.h>

static uint32_t u32StoreCrc(const el15_prof_store_t *psStore)
{
    return el15_crc32(psStore, offsetof(el15_prof_store_t, u32Crc32));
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
    psStore->asProf[u8Idx]         = *psProf;
    psStore->asProf[u8Idx].u8Valid = 1U;
    psStore->asProf[u8Idx].acName[el15PROF_NAME_MAX - 1U] = '\0';
    psStore->u32Crc32              = u32StoreCrc(psStore);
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

int xEl15ProfSelect(el15_prof_store_t *psStore, uint8_t u8Idx, el15_ctrl_t *psCtrl)
{
    if (!bEl15ProfVerify(psStore) || !psCtrl || u8Idx >= el15PROF_MAX) {
        return -1;
    }
    const el15_profile_t *psP = &psStore->asProf[u8Idx];
    if (!psP->u8Valid) {
        return -1;
    }
    // P1: Force load OFF before applying profile parameters
    el15_ctrl_set_load(psCtrl, false);
    psCtrl->func                    = psP->eFunc;
    psCtrl->opmode                  = psP->eOpMode;
    psCtrl->curr_a                  = (double)psP->u32Set_mA / 1000.0;
    psCtrl->volt_v                  = (double)psP->u32Set_mV / 1000.0;
    psCtrl->res_ohm                 = (double)psP->u32Set_mOhm / 1000.0;
    psCtrl->pow_w                   = (double)psP->u32Set_mW / 1000.0;
    psCtrl->batt_a                  = (double)psP->u32Set_mA / 1000.0;
    psCtrl->batt_cutoff_v           = (double)psP->u32BattCut_mV / 1000.0;
    psCtrl->remote_sense            = (psP->u8Sense4W != 0U);
    psCtrl->safety.cfg.ovp_v        = (double)psP->u32Ovp_mV / 1000.0;
    psCtrl->safety.cfg.ocp_a        = (double)psP->u32Ocp_mA / 1000.0;
    psCtrl->safety.cfg.opp_w        = (double)psP->u32Opp_mW / 1000.0;
    psCtrl->safety.cfg.otp_c        = (double)psP->u16Otp_degC;
    psCtrl->safety.cfg.uvp_v        = (double)psP->u32Uvp_mV / 1000.0;
    psCtrl->safety.cfg.uvp_enabled  = (psP->u32Uvp_mV > 0U);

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
