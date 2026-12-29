// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_sess_log.c — P1-safe RAM-buffered adaptive session log producer (G-07 / P3-1)
#include "el15_sess_log.h"

#include <math.h>
#include <string.h>

_Static_assert((el15SESS_BUF_CAP & 1U) == 0U && el15SESS_BUF_CAP >= 4U,
               "el15SESS_BUF_CAP must be even and >= 4 for uniform 2:1 fold decimation");

static int32_t i32ClampScaled(float fVal, float fScale, int32_t i32Min, int32_t i32Max)
{
    if (!isfinite(fVal)) return 0;
    float fS = fVal * fScale;
    if (fS >= (float)i32Max) return i32Max;
    if (fS <= (float)i32Min) return i32Min;
    return (int32_t)(fS + ((fS >= 0.0f) ? 0.5f : -0.5f));
}

// Exact 32-bit micro-unit conversion with UINT32_MAX saturation (no libgcc 64-bit helpers)
static uint32_t u32SatMicro(uint32_t u32Whole, uint32_t u32Micro)
{
    if (u32Whole > 4294UL || (u32Whole == 4294UL && u32Micro > 967295UL)) {
        return UINT32_MAX;
    }
    return u32Whole * 1000000UL + u32Micro;
}

static el15_sess_rec_t sMakeRec(const el15_ctrl_t *psCtrl, uint32_t u32Now_ms,
                                uint32_t u32Ah_uAh, uint32_t u32Wh_uWh, bool bSummary)
{
    el15_sess_rec_t sR;
    memset(&sR, 0, sizeof(sR));
    sR.u32Time_ms    = u32Now_ms;
    sR.i32Volt_100uV = i32ClampScaled(psCtrl->sMeas.fVolt_V, 10000.0f, -1000000L, 1000000L);
    sR.i32Curr_100uA = i32ClampScaled(psCtrl->sMeas.fCurr_A, 10000.0f, -1000000L, 1000000L);
    sR.u32Ah_uAh     = u32Ah_uAh;
    sR.u32Wh_uWh     = u32Wh_uWh;
    sR.i16Temp_cC    = (int16_t)i32ClampScaled(psCtrl->sMeas.fTemp_degC, 100.0f, -4000L, 15000L);
    uint8_t u8F = 0U;
    if (psCtrl->bLoadOn)                         u8F |= el15SESS_FLG_LOAD_ON;
    if (psCtrl->bRemoteSense)                    u8F |= el15SESS_FLG_SENSE_4W;
    if (bEl15SafetyIsTripped(&psCtrl->sSafety)) u8F |= el15SESS_FLG_FAULT;
    if (bSummary)                                u8F |= el15SESS_FLG_SUMMARY;
    sR.u8Flags = u8F;
    return sR;
}

static void vFoldDecimate(el15_sess_log_t *psLog)
{
    uint16_t u16Keep = (uint16_t)((psLog->u16Count + 1U) / 2U);
    for (uint16_t k = 0U; k < u16Keep; k++) {
        psLog->asBuf[k] = psLog->asBuf[k * 2U];
    }
    psLog->u16Count = u16Keep;
    if (psLog->u32Period_ms <= 0x40000000UL) {
        psLog->u32Period_ms <<= 1;
    }
}

void vEl15SessLogInit(el15_sess_log_t *psLog)
{
    if (!psLog) return;
    memset(psLog, 0, sizeof(*psLog));
    psLog->u32Period_ms = el15SESS_BASE_PERIOD_MS;
}

void vEl15SessLogTick(el15_sess_log_t *psLog, const el15_ctrl_t *psCtrl, uint32_t u32Now_ms)
{
    if (!psLog || !psCtrl) return;

    uint32_t u32Ah = u32SatMicro(psCtrl->sMeas.u32Charge_Ah, psCtrl->sMeas.u32Charge_uAh);
    uint32_t u32Wh = u32SatMicro(psCtrl->sMeas.u32Energy_Wh, psCtrl->sMeas.u32Energy_uWh);

    if (psCtrl->bLoadOn) {
        if (!psLog->bRunActive) {
            // Start of new load run; discard stale unflushed buffer if previous run wasn't flushed yet
            psLog->bRunActive       = true;
            psLog->bFlushPending    = false;
            psLog->u16Count         = 0U;
            psLog->u32Period_ms     = el15SESS_BASE_PERIOD_MS;
            psLog->u32LastSample_ms = u32Now_ms;
            psLog->u32LastAh_uAh    = u32Ah;
            psLog->u32LastWh_uWh    = u32Wh;
            psLog->asBuf[psLog->u16Count++] = sMakeRec(psCtrl, u32Now_ms, u32Ah, u32Wh, false);
        } else {
            psLog->u32LastAh_uAh = u32Ah;
            psLog->u32LastWh_uWh = u32Wh;
            if ((uint32_t)(u32Now_ms - psLog->u32LastSample_ms) >= psLog->u32Period_ms) {
                // Reserve final slot for run-end summary record (u16Count <= el15SESS_BUF_CAP - 1)
                if (psLog->u16Count >= (el15SESS_BUF_CAP - 1U)) {
                    vFoldDecimate(psLog);
                }
                if ((uint32_t)(u32Now_ms - psLog->u32LastSample_ms) >= psLog->u32Period_ms) {
                    psLog->u32LastSample_ms = u32Now_ms;
                    psLog->asBuf[psLog->u16Count++] = sMakeRec(psCtrl, u32Now_ms, u32Ah, u32Wh, false);
                }
            }
        }
    } else if (psLog->bRunActive) {
        // Load just transitioned ON -> OFF (BATT cutoff, DCR done, fault, INP OFF, *RST, or failsafe).
        // If *RST cleared counters before this tick, preserve last captured exact integer totals.
        uint32_t u32EndAh = (u32Ah == 0U && psLog->u32LastAh_uAh > 0U) ? psLog->u32LastAh_uAh : u32Ah;
        uint32_t u32EndWh = (u32Wh == 0U && psLog->u32LastWh_uWh > 0U) ? psLog->u32LastWh_uWh : u32Wh;
        if (psLog->u16Count >= el15SESS_BUF_CAP) {
            vFoldDecimate(psLog);
        }
        psLog->asBuf[psLog->u16Count++] = sMakeRec(psCtrl, u32Now_ms, u32EndAh, u32EndWh, true);
        psLog->bRunActive    = false;
        psLog->bFlushPending = true;
    }
}

int xEl15SessLogFlush(el15_sess_log_t *psLog, const el15_ctrl_t *psCtrl, el15_storage_t *psSt)
{
    if (!psLog || !psCtrl || !psSt || !psSt->bMounted || !psLog->bFlushPending) {
        return 0;
    }
    // P1 HARD GATE: NEVER program or erase Flash while load is ON
    if (psCtrl->bLoadOn) {
        return 0;
    }
    uint32_t u32N = (uint32_t)psLog->u16Count;
    if (u32N == 0U) {
        psLog->bFlushPending = false;
        return 0;
    }
    int iRc = xEl15StorageAppendSessionBatch(psSt, psLog->asBuf, u32N);
    psLog->u16Count      = 0U;
    psLog->bFlushPending = false;
    return (iRc == 0) ? (int)u32N : iRc;
}
