// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.
// graph_ring.c — Layer 1: zero-heap caller-backed 1-tier / 2-tier multi-channel history ring
#include "graph_ring.h"

#include <limits.h>
#include <string.h>

static __attribute__((noinline)) uint16_t u16ScaleToU16(int32_t i32Val, uint16_t u16Div)
{
    if (i32Val <= 0) {
        return 0U;
    }
    uint32_t u32V = (uint32_t)i32Val;
    uint32_t u32D = (u16Div == 0U) ? 1U : (uint32_t)u16Div;
    uint32_t u32Scaled;
    if (u32D == 1U) {
        u32Scaled = u32V;
    } else {
        uint32_t u32Half = u32D / 2U;
        if (u32V > (UINT32_MAX - u32Half)) {
            u32Scaled = (u32V / u32D);
        } else {
            u32Scaled = (u32V + u32Half) / u32D;
        }
    }
    return (u32Scaled > 65535U) ? 65535U : (uint16_t)u32Scaled;
}

static bool bHasTier2(const graph_ring_t *psR)
{
    return (psR != NULL) && (psR->sCfg.u32T2Cap > 0U) &&
           (psR->sCfg.u16T2Decim > 0U) && (psR->sCfg.psT2Buf != NULL);
}

static __attribute__((noinline)) int32_t i32ClampForSum(int32_t i32Val, uint32_t u32MaxSamples)
{
    uint32_t u32Div = (u32MaxSamples == 0U) ? 1U : u32MaxSamples;
    int32_t i32Lim  = (int32_t)((uint32_t)INT32_MAX / u32Div);
    if (i32Val > i32Lim) return i32Lim;
    if (i32Val < -i32Lim) return -i32Lim;
    return i32Val;
}

void vGraphRingInit(graph_ring_t *psR, const graph_ring_cfg_t *psCfg)
{
    if (!psR || !psCfg) {
        return;
    }
    memset(psR, 0, sizeof(*psR));
    psR->sCfg = *psCfg;
    if (psR->sCfg.u8NumCh == 0U) {
        psR->sCfg.u8NumCh = 1U;
    } else if (psR->sCfg.u8NumCh > graphMAX_CH) {
        psR->sCfg.u8NumCh = graphMAX_CH;
    }
    if (psR->sCfg.u16T1Period_ms == 0U) {
        psR->sCfg.u16T1Period_ms = 1U;
    }
    if (psR->sCfg.u16T2Div == 0U) {
        psR->sCfg.u16T2Div = 1U;
    }
}

void vGraphRingClear(graph_ring_t *psR)
{
    if (!psR) {
        return;
    }
    psR->u32T1Head   = 0U;
    psR->u32T1Count  = 0U;
    psR->u32T2Head   = 0U;
    psR->u32T2Count  = 0U;
    psR->u32AccCount = 0U;
    memset(psR->ai32AccSum, 0, sizeof(psR->ai32AccSum));
    memset(psR->ai32AccMin, 0, sizeof(psR->ai32AccMin));
    memset(psR->ai32AccMax, 0, sizeof(psR->ai32AccMax));
}

void vGraphRingPush(graph_ring_t *psR, const int32_t *pi32Sample)
{
    if (!psR || !pi32Sample || !psR->sCfg.pi32T1Buf || psR->sCfg.u32T1Cap == 0U) {
        return;
    }
    uint8_t u8Ch = psR->sCfg.u8NumCh;
    int32_t *pi32Slot = &psR->sCfg.pi32T1Buf[psR->u32T1Head * (uint32_t)u8Ch];
    for (uint8_t c = 0U; c < u8Ch; c++) {
        pi32Slot[c] = pi32Sample[c];
    }
    psR->u32T1Head++;
    if (psR->u32T1Head >= psR->sCfg.u32T1Cap) {
        psR->u32T1Head = 0U;
    }
    if (psR->u32T1Count < psR->sCfg.u32T1Cap) {
        psR->u32T1Count++;
    }

    if (!bHasTier2(psR)) {
        return;
    }

    uint32_t u32Decim = (uint32_t)psR->sCfg.u16T2Decim;
    for (uint8_t c = 0U; c < u8Ch; c++) {
        int32_t v = pi32Sample[c];
        int32_t i32C = i32ClampForSum(v, u32Decim);
        if (psR->u32AccCount == 0U) {
            psR->ai32AccMin[c] = v;
            psR->ai32AccMax[c] = v;
            psR->ai32AccSum[c] = i32C;
        } else {
            if (v < psR->ai32AccMin[c]) psR->ai32AccMin[c] = v;
            if (v > psR->ai32AccMax[c]) psR->ai32AccMax[c] = v;
            psR->ai32AccSum[c] += i32C;
        }
    }
    psR->u32AccCount++;

    if (psR->u32AccCount >= u32Decim) {
        graph_env16_t *psBucket = &psR->sCfg.psT2Buf[psR->u32T2Head * (uint32_t)u8Ch];
        uint16_t u16Div = psR->sCfg.u16T2Div;
        for (uint8_t c = 0U; c < u8Ch; c++) {
            psBucket[c].u16Min = u16ScaleToU16(psR->ai32AccMin[c], u16Div);
            psBucket[c].u16Max = u16ScaleToU16(psR->ai32AccMax[c], u16Div);
            psBucket[c].u16Avg = u16ScaleToU16(psR->ai32AccSum[c] / (int32_t)u32Decim, u16Div);
        }
        psR->u32T2Head++;
        if (psR->u32T2Head >= psR->sCfg.u32T2Cap) {
            psR->u32T2Head = 0U;
        }
        if (psR->u32T2Count < psR->sCfg.u32T2Cap) {
            psR->u32T2Count++;
        }
        psR->u32AccCount = 0U;
    }
}

uint32_t u32GraphRingMaxAge_ms(const graph_ring_t *psR)
{
    if (!psR) {
        return 0U;
    }
    uint32_t u32T1Per_ms = (uint32_t)psR->sCfg.u16T1Period_ms;
    uint32_t u32T1_ms = (psR->u32T1Count > 0U) ? ((psR->u32T1Count - 1U) * u32T1Per_ms) : 0U;
    uint32_t u32T2_ms = 0U;
    if (bHasTier2(psR) && psR->u32T2Count > 0U) {
        uint32_t u32T2Per_ms = u32T1Per_ms * (uint32_t)psR->sCfg.u16T2Decim;
        u32T2_ms = psR->u32T2Count * u32T2Per_ms;
    }
    return (u32T2_ms > u32T1_ms) ? u32T2_ms : u32T1_ms;
}

void vGraphRingQuerySpanCol(const graph_ring_t *psR, uint32_t u32RightAge_ms,
                            uint32_t u32Win_ms, uint16_t u16Col, uint16_t u16Cols,
                            graph_col_t *psOut)
{
    if (!psOut) {
        return;
    }
    memset(psOut, 0, sizeof(*psOut));
    if (!psR || u16Cols == 0U || u16Col >= u16Cols || u32Win_ms == 0U ||
        !psR->sCfg.pi32T1Buf || psR->sCfg.u32T1Cap == 0U) {
        return;
    }

    uint8_t  u8Ch        = psR->sCfg.u8NumCh;
    uint32_t u32T1Per_ms = (uint32_t)psR->sCfg.u16T1Period_ms;
    uint32_t u32LeftAge_ms = u32RightAge_ms + u32Win_ms;
    bool bT2Avail = bHasTier2(psR) && (psR->u32T2Count > 0U);
    bool bUseT1   = !bT2Avail ||
                    ((u32LeftAge_ms <= (psR->sCfg.u32T1Cap * u32T1Per_ms)) &&
                     (psR->u32T1Count > 0U) &&
                     (u32RightAge_ms < (psR->u32T1Count * u32T1Per_ms)));

    uint32_t u32Per_ms = bUseT1 ? u32T1Per_ms : (u32T1Per_ms * (uint32_t)psR->sCfg.u16T2Decim);
    uint32_t u32Cnt    = bUseT1 ? psR->u32T1Count : psR->u32T2Count;
    if (u32Cnt == 0U) return;
    if (u32Per_ms == 0U) u32Per_ms = 1U;

    uint32_t u32Span = u32Win_ms / u32Per_ms;
    if (u32Span == 0U) u32Span = 1U;
    uint32_t u32BaseAge = u32RightAge_ms / u32Per_ms;
    uint32_t u32Start   = ((uint32_t)u16Col * u32Span) / (uint32_t)u16Cols;
    uint32_t u32End     = (((uint32_t)u16Col + 1U) * u32Span) / (uint32_t)u16Cols;
    if (u32End <= u32Start) u32End = u32Start + 1U;

    int32_t  ai32Min[graphMAX_CH];
    int32_t  ai32Max[graphMAX_CH];
    int32_t  ai32Sum[graphMAX_CH];
    uint32_t au32Sum[graphMAX_CH];
    for (uint8_t c = 0U; c < u8Ch; c++) {
        ai32Min[c] = INT32_MAX;
        ai32Max[c] = INT32_MIN;
        ai32Sum[c] = 0;
        au32Sum[c] = 0U;
    }

    uint32_t u32N         = 0U;
    uint32_t u32Cap       = bUseT1 ? psR->sCfg.u32T1Cap : psR->sCfg.u32T2Cap;
    uint32_t u32Head      = bUseT1 ? psR->u32T1Head     : psR->u32T2Head;
    uint32_t u32BucketMax = u32End - u32Start;
    uint32_t u32Mul       = (uint32_t)psR->sCfg.u16T2Div;

    for (uint32_t k = u32Start; k < u32End; k++) {
        uint32_t u32Age = u32BaseAge + (u32Span - 1U) - k;
        if (u32Age >= u32Cnt) continue;
        uint32_t u32Idx = (u32Head + u32Cap - 1U - u32Age) % u32Cap;
        if (bUseT1) {
            const int32_t *pi32S = &psR->sCfg.pi32T1Buf[u32Idx * (uint32_t)u8Ch];
            for (uint8_t c = 0U; c < u8Ch; c++) {
                int32_t v = pi32S[c];
                if (v < ai32Min[c]) ai32Min[c] = v;
                if (v > ai32Max[c]) ai32Max[c] = v;
                ai32Sum[c] += i32ClampForSum(v, u32BucketMax);
            }
        } else {
            const graph_env16_t *psB = &psR->sCfg.psT2Buf[u32Idx * (uint32_t)u8Ch];
            for (uint8_t c = 0U; c < u8Ch; c++) {
                int32_t i32BMin = (int32_t)((uint32_t)psB[c].u16Min * u32Mul);
                int32_t i32BMax = (int32_t)((uint32_t)psB[c].u16Max * u32Mul);
                if (i32BMin < ai32Min[c]) ai32Min[c] = i32BMin;
                if (i32BMax > ai32Max[c]) ai32Max[c] = i32BMax;
                au32Sum[c] += (uint32_t)psB[c].u16Avg;
            }
        }
        u32N++;
    }
    if (u32N > 0U) {
        for (uint8_t c = 0U; c < u8Ch; c++) {
            psOut->asCh[c].i32Min = ai32Min[c];
            psOut->asCh[c].i32Max = ai32Max[c];
            psOut->asCh[c].i32Avg = bUseT1
                ? (ai32Sum[c] / (int32_t)u32N)
                : (int32_t)((au32Sum[c] / u32N) * u32Mul + ((au32Sum[c] % u32N) * u32Mul) / u32N);
        }
        psOut->bValid   = true;
        psOut->bIsTier2 = !bUseT1;
    }
}

bool bGraphRingReadT1(const graph_ring_t *psR, uint32_t u32OldestIdx, int32_t *pi32Out)
{
    if (!psR || !pi32Out || !psR->sCfg.pi32T1Buf || u32OldestIdx >= psR->u32T1Count) {
        return false;
    }
    uint32_t u32Cap   = psR->sCfg.u32T1Cap;
    uint32_t u32Start = (psR->u32T1Count < u32Cap) ? 0U : psR->u32T1Head;
    uint32_t u32Idx   = (u32Start + u32OldestIdx) % u32Cap;
    uint8_t  u8Ch     = psR->sCfg.u8NumCh;
    memcpy(pi32Out, &psR->sCfg.pi32T1Buf[u32Idx * (uint32_t)u8Ch], (size_t)u8Ch * sizeof(int32_t));
    return true;
}

bool bGraphRingReadT2(const graph_ring_t *psR, uint32_t u32OldestIdx, graph_env16_t *psOut)
{
    if (!bHasTier2(psR) || !psOut || u32OldestIdx >= psR->u32T2Count) {
        return false;
    }
    uint32_t u32Cap   = psR->sCfg.u32T2Cap;
    uint32_t u32Start = (psR->u32T2Count < u32Cap) ? 0U : psR->u32T2Head;
    uint32_t u32Idx   = (u32Start + u32OldestIdx) % u32Cap;
    uint8_t  u8Ch     = psR->sCfg.u8NumCh;
    memcpy(psOut, &psR->sCfg.psT2Buf[u32Idx * (uint32_t)u8Ch], (size_t)u8Ch * sizeof(graph_env16_t));
    return true;
}

bool bGraphRingCopy(graph_ring_t *psDst, const graph_ring_t *psSrc)
{
    if (!psDst || !psSrc || !psDst->sCfg.pi32T1Buf || !psSrc->sCfg.pi32T1Buf) {
        return false;
    }
    if (psDst->sCfg.u8NumCh != psSrc->sCfg.u8NumCh ||
        psDst->sCfg.u32T1Cap != psSrc->sCfg.u32T1Cap ||
        psDst->sCfg.u32T2Cap != psSrc->sCfg.u32T2Cap) {
        return false;
    }
    if (psSrc->sCfg.u32T2Cap > 0U && (!psDst->sCfg.psT2Buf || !psSrc->sCfg.psT2Buf)) {
        return false;
    }

    int32_t       *pi32DstT1 = psDst->sCfg.pi32T1Buf;
    graph_env16_t *psDstT2   = psDst->sCfg.psT2Buf;

    *psDst = *psSrc;
    psDst->sCfg.pi32T1Buf = pi32DstT1;
    psDst->sCfg.psT2Buf   = psDstT2;

    size_t xT1Bytes = (size_t)psSrc->sCfg.u32T1Cap * (size_t)psSrc->sCfg.u8NumCh * sizeof(int32_t);
    memcpy(pi32DstT1, psSrc->sCfg.pi32T1Buf, xT1Bytes);
    if (psSrc->sCfg.u32T2Cap > 0U) {
        size_t xT2Bytes = (size_t)psSrc->sCfg.u32T2Cap * (size_t)psSrc->sCfg.u8NumCh * sizeof(graph_env16_t);
        memcpy(psDstT2, psSrc->sCfg.psT2Buf, xT2Bytes);
    }
    return true;
}
