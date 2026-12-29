// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_tran.c — Transient / dynamic load pulse engine (zero-heap, zero 64-bit div)
#include "el15_tran.h"

#include <stddef.h>
#include <string.h>

static float fClampF(float fV, float fLo, float fHi)
{
    return (fV < fLo) ? fLo : ((fV > fHi) ? fHi : fV);
}

static uint32_t u32ClampU(uint32_t u32V, uint32_t u32Lo, uint32_t u32Hi)
{
    return (u32V < u32Lo) ? u32Lo : ((u32V > u32Hi) ? u32Hi : u32V);
}

static uint16_t u16TakeChunkPr(uint32_t *pu32Rem)
{
    uint32_t u32R = *pu32Rem;
    if (u32R == 0U) {
        return 0U;
    }
    uint32_t u32Chunk = u32R;
    if (u32Chunk > el15TRAN_CHUNK_MAX) {
        u32Chunk = el15TRAN_CHUNK_MAX;
        if ((u32R - u32Chunk) < 2UL) {
            u32Chunk -= 2UL;
        }
    }
    *pu32Rem = u32R - u32Chunk;
    return (uint16_t)((u32Chunk >= 2UL) ? (u32Chunk - 1U) : 1U);
}

bool bEl15TranConfigChanged(const el15_tran_rt_t *psRt, const el15_ctrl_t *psCtrl)
{
    if (!psRt || !psCtrl || !psRt->bArmed) {
        return false;
    }
    return memcmp(&psRt->sArmedCfg, &psCtrl->sTran, offsetof(el15_tran_cfg_t, u8ActiveLvl)) != 0;
}

void vEl15TranDisarm(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl)
{
    if (psRt) {
        psRt->bArmed      = false;
        psRt->u32RemTicks = 0U;
        psRt->u8CurLvl    = (uint8_t)EL15_TRAN_LVL_OFF;
    }
    if (psCtrl) {
        psCtrl->sTran.u8ActiveLvl = (uint8_t)EL15_TRAN_LVL_OFF;
    }
}

bool bEl15TranArm(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl, const el15_cal_t *psCal,
                  uint32_t *pu32InitDac, uint16_t *pu16FirstPr)
{
    if (pu32InitDac) *pu32InitDac = el15DAC_HARD_OFF;
    if (pu16FirstPr) *pu16FirstPr = 0U;
    if (!psRt || !psCtrl || !psCal) {
        return false;
    }
    if (!psCtrl->bLoadOn || psCtrl->eOpMode != EL15_OPMODE_TRAN ||
        bEl15SafetyIsTripped(&psCtrl->sSafety) || bEl15CtrlHasLimitConflict(psCtrl, NULL)) {
        vEl15TranDisarm(psRt, psCtrl);
        return false;
    }

    const el15_tran_cfg_t *psCfg = &psCtrl->sTran;
    float fA = psCfg->fLevelA_A;
    float fB = psCfg->fLevelB_A;
    bool bBank2 = (((fA > fB) ? fA : fB) > el15DAC_BANK2_THRESH_A);

    // P1: Precompute both levels on the same bank so TMR5 ISR never toggles PA1 mid-pulse
    uint32_t u32DacA = u32El15CalCcDacForBank(psCal, fA, bBank2);
    uint32_t u32DacB = u32El15CalCcDacForBank(psCal, fB, bBank2);

    float fFreq = fClampF(psCfg->fFreq_Hz, EL15_TRAN_FREQ_MIN, EL15_TRAN_FREQ_MAX);
    float fDuty = fClampF(psCfg->fDuty_pct, EL15_TRAN_DUTY_MIN, EL15_TRAN_DUTY_MAX);
    float fPw   = fClampF(psCfg->fPwidth_s, EL15_TRAN_PW_MIN, EL15_TRAN_PW_MAX);

    uint32_t u32Per    = u32ClampU((uint32_t)((float)el15TRAN_TMR_HZ / fFreq + 0.5f), 200UL, 1000000UL);
    uint32_t u32TicksB = u32ClampU((uint32_t)((float)u32Per * (fDuty * 0.01f) + 0.5f), 2UL, u32Per - 2UL);
    uint32_t u32Pulse  = u32ClampU((uint32_t)(fPw * (float)el15TRAN_TMR_HZ + 0.5f), 100UL, 1000000UL);

    psRt->bArmed        = true;
    psRt->bBank2        = bBank2;
    psRt->eMode         = psCfg->eMode;
    psRt->u32DacA       = u32DacA;
    psRt->u32DacB       = u32DacB;
    psRt->u32TicksA     = u32Per - u32TicksB;
    psRt->u32TicksB     = u32TicksB;
    psRt->u32PulseTicks = u32Pulse;
    psRt->u32RemTicks   = 0U;
    psRt->sArmedCfg     = *psCfg;
    psRt->u8CurLvl      = (uint8_t)EL15_TRAN_LVL_A;
    psCtrl->sTran.u8ActiveLvl = (uint8_t)EL15_TRAN_LVL_A;

    if (pu32InitDac) {
        *pu32InitDac = u32DacA;
    }
    if (psRt->eMode == EL15_TRAN_CONT) {
        psRt->u32RemTicks = psRt->u32TicksA;
        if (pu16FirstPr) {
            *pu16FirstPr = u16TakeChunkPr(&psRt->u32RemTicks);
        }
    }
    return true;
}

bool bEl15TranTrigger(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl,
                      uint32_t *pu32OutDac, uint16_t *pu16Pr)
{
    if (pu16Pr) *pu16Pr = 0U;
    if (!psRt || !psCtrl || !psRt->bArmed || !psCtrl->bLoadOn ||
        psCtrl->eOpMode != EL15_OPMODE_TRAN || bEl15SafetyIsTripped(&psCtrl->sSafety)) {
        return false;
    }
    if (psRt->eMode == EL15_TRAN_CONT) {
        return false;
    }
    bool bToB = (psRt->eMode == EL15_TRAN_PULS) || (psRt->u8CurLvl != (uint8_t)EL15_TRAN_LVL_B);
    psRt->u8CurLvl          = (uint8_t)(bToB ? EL15_TRAN_LVL_B : EL15_TRAN_LVL_A);
    psCtrl->sTran.u8ActiveLvl = psRt->u8CurLvl;
    if (pu32OutDac) *pu32OutDac = bToB ? psRt->u32DacB : psRt->u32DacA;
    if (psRt->eMode == EL15_TRAN_PULS) {
        psRt->u32RemTicks = psRt->u32PulseTicks;
        if (pu16Pr) *pu16Pr = u16TakeChunkPr(&psRt->u32RemTicks);
    }
    return true;
}

bool bEl15TranIsrTick(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl,
                      uint32_t *pu32OutDac, uint16_t *pu16NextPr, bool *pbWriteDac)
{
    if (pu16NextPr) *pu16NextPr = 0U;
    if (pbWriteDac) *pbWriteDac = false;
    if (!psRt || !psCtrl || !psRt->bArmed || !psCtrl->bLoadOn ||
        bEl15SafetyIsTripped(&psCtrl->sSafety)) {
        vEl15TranDisarm(psRt, psCtrl);
        if (pu32OutDac) *pu32OutDac = el15DAC_HARD_OFF;
        if (pbWriteDac) *pbWriteDac = true;
        return false;
    }

    if (psRt->u32RemTicks > 0U) {
        if (pu16NextPr) *pu16NextPr = u16TakeChunkPr(&psRt->u32RemTicks);
        return true;
    }

    bool bCont = (psRt->eMode == EL15_TRAN_CONT);
    if (!bCont && psRt->eMode != EL15_TRAN_PULS) {
        return false;
    }
    bool bToB = bCont && (psRt->u8CurLvl != (uint8_t)EL15_TRAN_LVL_B);
    psRt->u8CurLvl          = (uint8_t)(bToB ? EL15_TRAN_LVL_B : EL15_TRAN_LVL_A);
    psCtrl->sTran.u8ActiveLvl = psRt->u8CurLvl;
    if (pu32OutDac) *pu32OutDac = bToB ? psRt->u32DacB : psRt->u32DacA;
    if (pbWriteDac) *pbWriteDac = true;
    if (bCont) {
        psRt->u32RemTicks = bToB ? psRt->u32TicksB : psRt->u32TicksA;
        if (pu16NextPr) *pu16NextPr = u16TakeChunkPr(&psRt->u32RemTicks);
        return true;
    }
    return false;
}
