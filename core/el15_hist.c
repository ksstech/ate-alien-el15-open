// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_hist.c — 2-tier non-clearing 5/15/30/60/300 s history ring buffer
#include "el15_hist.h"

#include <limits.h>
#include <string.h>

static uint16_t u16ClampMilli(int32_t i32Val_100u)
{
    if (i32Val_100u <= 0) {
        return 0U;
    }
    int32_t i32M = (i32Val_100u + 5) / 10;
    return (i32M > 65535) ? 65535U : (uint16_t)i32M;
}

void vEl15HistInit(el15_hist_t *psH)
{
    if (!psH) {
        return;
    }
    memset(psH, 0, sizeof(*psH));
    psH->eWindow_s = el15WIN_60S;
}

void vEl15HistPush(el15_hist_t *psH, int32_t i32Volt_100uV, int32_t i32Curr_100uA)
{
    if (!psH) {
        return;
    }
    // Tier 1: raw 200 Hz sample
    psH->asT1[psH->u32T1Head].i32Volt_100uV = i32Volt_100uV;
    psH->asT1[psH->u32T1Head].i32Curr_100uA = i32Curr_100uA;
    psH->u32T1Head = (psH->u32T1Head + 1U) % el15HIST_T1_CAP;
    if (psH->u32T1Count < el15HIST_T1_CAP) {
        psH->u32T1Count++;
    }

    // Tier 2: preserve min/max/avg across every 20 samples (10 Hz)
    if (psH->u32AccCount == 0U) {
        psH->i32AccVMin = i32Volt_100uV;
        psH->i32AccVMax = i32Volt_100uV;
        psH->i32AccIMin = i32Curr_100uA;
        psH->i32AccIMax = i32Curr_100uA;
        psH->i32AccVSum = i32Volt_100uV;
        psH->i32AccISum = i32Curr_100uA;
    } else {
        if (i32Volt_100uV < psH->i32AccVMin) psH->i32AccVMin = i32Volt_100uV;
        if (i32Volt_100uV > psH->i32AccVMax) psH->i32AccVMax = i32Volt_100uV;
        if (i32Curr_100uA < psH->i32AccIMin) psH->i32AccIMin = i32Curr_100uA;
        if (i32Curr_100uA > psH->i32AccIMax) psH->i32AccIMax = i32Curr_100uA;
        psH->i32AccVSum += i32Volt_100uV;
        psH->i32AccISum += i32Curr_100uA;
    }
    psH->u32AccCount++;

    if (psH->u32AccCount >= el15HIST_T2_DECIM) {
        el15_hist_t2_t *psB = &psH->asT2[psH->u32T2Head];
        psB->u16VMin_mV = u16ClampMilli(psH->i32AccVMin);
        psB->u16VMax_mV = u16ClampMilli(psH->i32AccVMax);
        psB->u16VAvg_mV = u16ClampMilli(psH->i32AccVSum / (int32_t)el15HIST_T2_DECIM);
        psB->u16IMin_mA = u16ClampMilli(psH->i32AccIMin);
        psB->u16IMax_mA = u16ClampMilli(psH->i32AccIMax);
        psB->u16IAvg_mA = u16ClampMilli(psH->i32AccISum / (int32_t)el15HIST_T2_DECIM);

        psH->u32T2Head = (psH->u32T2Head + 1U) % el15HIST_T2_CAP;
        if (psH->u32T2Count < el15HIST_T2_CAP) {
            psH->u32T2Count++;
        }
        psH->u32AccCount = 0U;
    }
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
    if (!psH) return 0U;
    uint32_t u32T1_ms = (psH->u32T1Count > 0U) ? ((psH->u32T1Count - 1U) * 5U) : 0U;
    uint32_t u32T2_ms = (psH->u32T2Count > 0U) ? (psH->u32T2Count * 100U) : 0U;
    return (u32T2_ms > u32T1_ms) ? u32T2_ms : u32T1_ms;
}

void vEl15HistQuerySpanCol(const el15_hist_t *psH, uint32_t u32RightAge_ms,
                           uint32_t u32Win_ms, uint16_t u16Col, uint16_t u16Cols,
                           el15_hist_col_t *psOut)
{
    if (!psOut) return;
    memset(psOut, 0, sizeof(*psOut));
    if (!psH || u16Cols == 0U || u16Col >= u16Cols || u32Win_ms == 0U) return;

    uint32_t u32LeftAge_ms = u32RightAge_ms + u32Win_ms;
    bool bUseT1 = (u32LeftAge_ms <= (el15HIST_T1_CAP * 5U)) && (psH->u32T1Count > 0U) &&
                  (u32RightAge_ms < (psH->u32T1Count * 5U));

    if (bUseT1) {
        uint32_t u32Span = u32Win_ms / 5U;
        if (u32Span == 0U) u32Span = 1U;
        uint32_t u32BaseAge = u32RightAge_ms / 5U;
        uint32_t u32Start = ((uint32_t)u16Col * u32Span) / u16Cols;
        uint32_t u32End   = (((uint32_t)u16Col + 1U) * u32Span) / u16Cols;
        if (u32End <= u32Start) u32End = u32Start + 1U;

        int32_t vMin = INT32_MAX, vMax = INT32_MIN, iMin = INT32_MAX, iMax = INT32_MIN;
        int32_t vSum = 0, iSum = 0;
        uint32_t n = 0U;
        for (uint32_t k = u32Start; k < u32End; k++) {
            uint32_t u32Age = u32BaseAge + (u32Span - 1U) - k;
            if (u32Age >= psH->u32T1Count) continue;
            uint32_t u32Idx = (psH->u32T1Head + el15HIST_T1_CAP - 1U - u32Age) % el15HIST_T1_CAP;
            int32_t v = psH->asT1[u32Idx].i32Volt_100uV;
            int32_t i = psH->asT1[u32Idx].i32Curr_100uA;
            if (v < vMin) vMin = v;
            if (v > vMax) vMax = v;
            if (i < iMin) iMin = i;
            if (i > iMax) iMax = i;
            int32_t vc = (v > 700000) ? 700000 : ((v < -700000) ? -700000 : v);
            int32_t ic = (i > 700000) ? 700000 : ((i < -700000) ? -700000 : i);
            vSum += vc;
            iSum += ic;
            n++;
        }
        if (n > 0U) {
            psOut->i32VMin_100uV = vMin;
            psOut->i32VMax_100uV = vMax;
            psOut->i32VAvg_100uV = vSum / (int32_t)n;
            psOut->i32IMin_100uA = iMin;
            psOut->i32IMax_100uA = iMax;
            psOut->i32IAvg_100uA = iSum / (int32_t)n;
            psOut->bValid        = true;
            psOut->bIsTier2      = false;
        }
    } else {
        if (psH->u32T2Count == 0U) return;
        uint32_t u32Span = u32Win_ms / 100U;
        if (u32Span == 0U) u32Span = 1U;
        uint32_t u32BaseAge = u32RightAge_ms / 100U;
        uint32_t u32Start = ((uint32_t)u16Col * u32Span) / u16Cols;
        uint32_t u32End   = (((uint32_t)u16Col + 1U) * u32Span) / u16Cols;
        if (u32End <= u32Start) u32End = u32Start + 1U;

        int32_t vMin = INT32_MAX, vMax = INT32_MIN, iMin = INT32_MAX, iMax = INT32_MIN;
        uint32_t vSum_mV = 0U, iSum_mA = 0U;
        uint32_t n = 0U;
        for (uint32_t k = u32Start; k < u32End; k++) {
            uint32_t u32Age = u32BaseAge + (u32Span - 1U) - k;
            if (u32Age >= psH->u32T2Count) continue;
            uint32_t u32Idx = (psH->u32T2Head + el15HIST_T2_CAP - 1U - u32Age) % el15HIST_T2_CAP;
            const el15_hist_t2_t *psB = &psH->asT2[u32Idx];
            int32_t bVMin = (int32_t)psB->u16VMin_mV * 10;
            int32_t bVMax = (int32_t)psB->u16VMax_mV * 10;
            int32_t bIMin = (int32_t)psB->u16IMin_mA * 10;
            int32_t bIMax = (int32_t)psB->u16IMax_mA * 10;
            if (bVMin < vMin) vMin = bVMin;
            if (bVMax > vMax) vMax = bVMax;
            if (bIMin < iMin) iMin = bIMin;
            if (bIMax > iMax) iMax = bIMax;
            vSum_mV += (uint32_t)psB->u16VAvg_mV;
            iSum_mA += (uint32_t)psB->u16IAvg_mA;
            n++;
        }
        if (n > 0U) {
            psOut->i32VMin_100uV = vMin;
            psOut->i32VMax_100uV = vMax;
            psOut->i32VAvg_100uV = (int32_t)((vSum_mV * 10U) / n);
            psOut->i32IMin_100uA = iMin;
            psOut->i32IMax_100uA = iMax;
            psOut->i32IAvg_100uA = (int32_t)((iSum_mA * 10U) / n);
            psOut->bValid        = true;
            psOut->bIsTier2      = true;
        }
    }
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
    if (!psH || !psOut || u32OldestIdx >= psH->u32T1Count) {
        return false;
    }
    uint32_t u32Start = (psH->u32T1Count < el15HIST_T1_CAP) ? 0U : psH->u32T1Head;
    uint32_t u32Idx   = (u32Start + u32OldestIdx) % el15HIST_T1_CAP;
    *psOut = psH->asT1[u32Idx];
    return true;
}

bool bEl15HistReadT2(const el15_hist_t *psH, uint32_t u32OldestIdx, el15_hist_t2_t *psOut)
{
    if (!psH || !psOut || u32OldestIdx >= psH->u32T2Count) {
        return false;
    }
    uint32_t u32Start = (psH->u32T2Count < el15HIST_T2_CAP) ? 0U : psH->u32T2Head;
    uint32_t u32Idx   = (u32Start + u32OldestIdx) % el15HIST_T2_CAP;
    *psOut = psH->asT2[u32Idx];
    return true;
}
