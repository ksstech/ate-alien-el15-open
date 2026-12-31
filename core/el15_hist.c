// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_hist.c — Thin EL15 wrapper over z-comp/graphing Layer 1 (graph_ring)
#include "el15_hist.h"

#include <string.h>

__attribute__((noinline)) void vEl15HistInit(el15_hist_t *psH)
{
    if (!psH) {
        return;
    }
    const graph_ring_cfg_t sCfg = {
        .u8NumCh        = 2U,
        .u16T1Period_ms = 5U,
        .u32T1Cap       = el15HIST_T1_CAP,
        .pi32T1Buf      = psH->ai32T1,
        .u16T2Decim     = el15HIST_T2_DECIM,
        .u32T2Cap       = el15HIST_T2_CAP,
        .u16T2Div       = 10U, // 0.1 mV/mA -> 1 mV/mA
        .psT2Buf        = psH->asT2,
    };
    vGraphRingInit(&psH->sRing, &sCfg);
    psH->eWindow_s = el15WIN_60S;
}

void vEl15HistPush(el15_hist_t *psH, int32_t i32Volt_100uV, int32_t i32Curr_100uA)
{
    if (!psH) {
        return;
    }
    int32_t ai32Sample[2] = { i32Volt_100uV, i32Curr_100uA };
    vGraphRingPush(&psH->sRing, ai32Sample);
}

bool bEl15HistCopy(el15_hist_t *psDst, const el15_hist_t *psSrc)
{
    if (!psDst || !psSrc) {
        return false;
    }
    if (psDst->sRing.sCfg.pi32T1Buf != psDst->ai32T1 || psDst->sRing.sCfg.psT2Buf != psDst->asT2) {
        vEl15HistInit(psDst);
    }
    if (!bGraphRingCopy(&psDst->sRing, &psSrc->sRing)) {
        return false;
    }
    psDst->eWindow_s = psSrc->eWindow_s;
    return true;
}

int xEl15HistSetWindow(el15_hist_t *psH, uint32_t u32Win_s)
{
    if (!psH) {
        return -1;
    }
    switch (u32Win_s) {
    case 5U:   psH->eWindow_s = el15WIN_5S;   return 0;
    case 15U:  psH->eWindow_s = el15WIN_15S;  return 0;
    case 30U:  psH->eWindow_s = el15WIN_30S;  return 0;
    case 60U:  psH->eWindow_s = el15WIN_60S;  return 0;
    case 300U: psH->eWindow_s = el15WIN_300S; return 0;
    default:   return -1;
    }
}

el15_hist_win_e eEl15HistGetWindow(const el15_hist_t *psH)
{
    return psH ? psH->eWindow_s : el15WIN_60S;
}

uint32_t u32El15HistMaxAge_ms(const el15_hist_t *psH)
{
    return psH ? u32GraphRingMaxAge_ms(&psH->sRing) : 0U;
}

void vEl15HistQuerySpanCol(const el15_hist_t *psH, uint32_t u32RightAge_ms,
                           uint32_t u32Win_ms, uint16_t u16Col, uint16_t u16Cols,
                           el15_hist_col_t *psOut)
{
    if (!psOut) {
        return;
    }
    memset(psOut, 0, sizeof(*psOut));
    if (!psH) {
        return;
    }
    graph_col_t sCol;
    vGraphRingQuerySpanCol(&psH->sRing, u32RightAge_ms, u32Win_ms, u16Col, u16Cols, &sCol);
    psOut->bValid        = sCol.bValid;
    psOut->bIsTier2      = sCol.bIsTier2;
    psOut->i32VMin_100uV = sCol.asCh[0].i32Min;
    psOut->i32VMax_100uV = sCol.asCh[0].i32Max;
    psOut->i32VAvg_100uV = sCol.asCh[0].i32Avg;
    psOut->i32IMin_100uA = sCol.asCh[1].i32Min;
    psOut->i32IMax_100uA = sCol.asCh[1].i32Max;
    psOut->i32IAvg_100uA = sCol.asCh[1].i32Avg;
}

void vEl15HistQueryCol(const el15_hist_t *psH, uint16_t u16Col, uint16_t u16Cols, el15_hist_col_t *psOut)
{
    if (!psH) {
        if (psOut) memset(psOut, 0, sizeof(*psOut));
        return;
    }
    vEl15HistQuerySpanCol(psH, 0U, (uint32_t)psH->eWindow_s * 1000U, u16Col, u16Cols, psOut);
}

bool bEl15HistReadT1(const el15_hist_t *psH, uint32_t u32OldestIdx, el15_hist_t1_t *psOut)
{
    int32_t ai32S[2];
    if (!psH || !psOut || !bGraphRingReadT1(&psH->sRing, u32OldestIdx, ai32S)) {
        return false;
    }
    psOut->i32Volt_100uV = ai32S[0];
    psOut->i32Curr_100uA = ai32S[1];
    return true;
}

bool bEl15HistReadT2(const el15_hist_t *psH, uint32_t u32OldestIdx, el15_hist_t2_t *psOut)
{
    graph_env16_t asE[2];
    if (!psH || !psOut || !bGraphRingReadT2(&psH->sRing, u32OldestIdx, asE)) {
        return false;
    }
    psOut->u16VMin_mV = asE[0].u16Min;
    psOut->u16VMax_mV = asE[0].u16Max;
    psOut->u16VAvg_mV = asE[0].u16Avg;
    psOut->u16IMin_mA = asE[1].u16Min;
    psOut->u16IMax_mA = asE[1].u16Max;
    psOut->u16IAvg_mA = asE[1].u16Avg;
    return true;
}
