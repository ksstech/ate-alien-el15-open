// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.
// graph_draw.c — Layer 3: strip-clipped RGB565 renderer via coarse primitive callbacks
#include "graph_draw.h"

#include <limits.h>
#include <string.h>

static uint8_t u8RelY(int32_t i32Val, int32_t i32Lo, int32_t i32Hi, int16_t i16H_px)
{
    int16_t i16Y = i16GraphMapY(i32Val, i32Lo, i32Hi, 0, i16H_px);
    if (i16Y < 0) i16Y = 0;
    if (i16Y > 254) i16Y = 254;
    return (uint8_t)i16Y;
}

void vGraphPrepareFrame(const graph_view_t *psV, const graph_ring_t *psLive,
                        const graph_style_t *psStyle, graph_frame_cache_t *psCache)
{
    if (!psCache) return;
    psCache->bHasSrc        = false;
    psCache->bAnyTier2      = false;
    psCache->sCursor.bValid = false;

    if (!psV || !psStyle || !psCache->pu8YMin || !psCache->pu8YMax || !psCache->pu8Valid) {
        return;
    }
    const graph_ring_t *psSrc = psGraphViewSource(psV, psLive);
    if (!psSrc || psCache->u16Cols == 0U || psStyle->u8NumCh == 0U || psStyle->i16H_px <= 4) {
        return;
    }

    uint8_t u8Ch = psStyle->u8NumCh;
    if (u8Ch > psSrc->sCfg.u8NumCh) u8Ch = psSrc->sCfg.u8NumCh;
    if (u8Ch > graphMAX_CH) u8Ch = graphMAX_CH;
    psCache->u8NumCh = u8Ch;
    psCache->bHasSrc = true;

    uint16_t u16Cols     = psCache->u16Cols;
    uint32_t u32Right_ms = psV->bPaused ? psV->u32ViewRightAge_ms : 0U;
    uint32_t u32Win_ms   = u32GraphViewWin_ms(psV);

    int32_t ai32Min[graphMAX_CH];
    int32_t ai32Max[graphMAX_CH];
    bool    bAnyValid = false;
    for (uint8_t ch = 0U; ch < u8Ch; ch++) {
        ai32Min[ch] = INT32_MAX;
        ai32Max[ch] = INT32_MIN;
    }

    // Pass 1: coarse stride scan to determine per-channel Y-axis bounds (always includes rightmost col)
    uint16_t u16Stride = (u16Cols >= 64U) ? 4U : 1U;
    graph_col_t sCol;
    for (uint16_t c = 0U; c < u16Cols; ) {
        vGraphRingQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, u16Cols, &sCol);
        if (sCol.bValid) {
            bAnyValid = true;
            if (sCol.bIsTier2) psCache->bAnyTier2 = true;
            for (uint8_t ch = 0U; ch < u8Ch; ch++) {
                if (sCol.asCh[ch].i32Min < ai32Min[ch]) ai32Min[ch] = sCol.asCh[ch].i32Min;
                if (sCol.asCh[ch].i32Max > ai32Max[ch]) ai32Max[ch] = sCol.asCh[ch].i32Max;
            }
        }
        if (c == (uint16_t)(u16Cols - 1U)) break;
        uint16_t u16Next = (uint16_t)(c + u16Stride);
        c = (u16Next >= u16Cols) ? (uint16_t)(u16Cols - 1U) : u16Next;
    }

    for (uint8_t ch = 0U; ch < u8Ch; ch++) {
        if (!bAnyValid) {
            ai32Min[ch] = 0;
            ai32Max[ch] = 0;
        }
        if (psStyle->aeScale[ch] == graphSCALE_ZERO_TOP && psStyle->ai32Step[ch] > 0) {
            psCache->ai32Lo[ch] = 0;
            psCache->ai32Hi[ch] = i32GraphHystCeil(ai32Max[ch], psStyle->ai32MinSpan[ch],
                                                   psStyle->ai32Step[ch], psCache->ai32Hi[ch]);
        } else {
            vGraphComputeRange(psStyle->aeScale[ch], ai32Min[ch], ai32Max[ch],
                               psStyle->ai32MinSpan[ch], &psCache->ai32Lo[ch], &psCache->ai32Hi[ch]);
        }
    }

    // Pass 2: precompute plot-relative Y offsets for every display column
    for (uint16_t c = 0U; c < u16Cols; c++) {
        vGraphRingQuerySpanCol(psSrc, u32Right_ms, u32Win_ms, c, u16Cols, &sCol);
        psCache->pu8Valid[c] = sCol.bValid ? 1U : 0U;
        uint32_t u32Base = (uint32_t)c * (uint32_t)u8Ch;
        if (!sCol.bValid) {
            for (uint8_t ch = 0U; ch < u8Ch; ch++) {
                psCache->pu8YMin[u32Base + ch] = graphYCOL_INVALID;
                psCache->pu8YMax[u32Base + ch] = graphYCOL_INVALID;
            }
            continue;
        }
        if (sCol.bIsTier2) psCache->bAnyTier2 = true;
        for (uint8_t ch = 0U; ch < u8Ch; ch++) {
            uint8_t u8Top = u8RelY(sCol.asCh[ch].i32Max, psCache->ai32Lo[ch], psCache->ai32Hi[ch], psStyle->i16H_px);
            uint8_t u8Bot = u8RelY(sCol.asCh[ch].i32Min, psCache->ai32Lo[ch], psCache->ai32Hi[ch], psStyle->i16H_px);
            psCache->pu8YMin[u32Base + ch] = (u8Top <= u8Bot) ? u8Top : u8Bot;
            psCache->pu8YMax[u32Base + ch] = (u8Top <= u8Bot) ? u8Bot : u8Top;
        }
    }

    if (psV->bPaused) {
        vGraphViewQueryCursor(psV, psLive, &psCache->sCursor);
    }
}

void vGraphRenderStrip(const graph_draw_ops_t *psOps, void *pvCtx,
                       int16_t i16StripY, int16_t i16StripH,
                       const graph_view_t *psV, const graph_style_t *psStyle,
                       const graph_frame_cache_t *psCache)
{
    if (!psOps || !psStyle || !psCache) return;
    const int16_t x0 = psStyle->i16X0_px;
    const int16_t y0 = psStyle->i16Y0_px;
    const int16_t w  = psStyle->i16W_px;
    const int16_t h  = psStyle->i16H_px;
    if (w <= 2 || h <= 4) return;
    if (i16StripY >= y0 + h || (i16StripY + i16StripH) <= y0) return;

    // 1. Background
    if (psOps->pfRect) {
        psOps->pfRect(pvCtx, x0, y0, w, h, psStyle->u16BgCol);
    }

    // 2. Interior dashed grid
    if (psOps->pfDashH && psStyle->u8GridH > 1U) {
        for (uint8_t g = 1U; g < psStyle->u8GridH; g++) {
            int16_t gy = (int16_t)(y0 + (h * (int16_t)g) / (int16_t)psStyle->u8GridH);
            if (gy >= i16StripY && gy < i16StripY + i16StripH) {
                psOps->pfDashH(pvCtx, (int16_t)(x0 + 1), gy, (int16_t)(w - 2), psStyle->u16GridCol);
            }
        }
    }
    if (psOps->pfDashV && psStyle->u8GridV > 1U) {
        for (uint8_t g = 1U; g < psStyle->u8GridV; g++) {
            int16_t gx = (int16_t)(x0 + (w * (int16_t)g) / (int16_t)psStyle->u8GridV);
            psOps->pfDashV(pvCtx, gx, (int16_t)(y0 + 1), (int16_t)(h - 2), psStyle->u16GridCol);
        }
    }

    // 3. Border (L-frame or 4-side box)
    if (psOps->pfRect) {
        psOps->pfRect(pvCtx, x0, y0, 1, h, psStyle->u16BorderCol);
        psOps->pfRect(pvCtx, x0, (int16_t)(y0 + h - 1), w, 1, psStyle->u16BorderCol);
        if (psStyle->bFullBorder) {
            psOps->pfRect(pvCtx, x0, y0, w, 1, psStyle->u16BorderCol);
            psOps->pfRect(pvCtx, (int16_t)(x0 + w - 1), y0, 1, h, psStyle->u16BorderCol);
        }
    }

    if (!psCache->bHasSrc) return;

#ifndef graphNO_HLINES
    // 4. Optional dashed horizontal threshold lines (OVP/OCP/cutoff)
    if (psOps->pfDashH && psStyle->psHlines && psStyle->u8HlineCount > 0U) {
        for (uint8_t hi = 0U; hi < psStyle->u8HlineCount; hi++) {
            uint8_t ch = psStyle->psHlines[hi].u8Ch;
            if (ch >= psCache->u8NumCh) continue;
            int16_t hy = i16GraphMapY(psStyle->psHlines[hi].i32Val,
                                      psCache->ai32Lo[ch], psCache->ai32Hi[ch], y0, h);
            if (hy >= i16StripY && hy < i16StripY + i16StripH) {
                psOps->pfDashH(pvCtx, (int16_t)(x0 + 1), hy, (int16_t)(w - 2),
                               psStyle->psHlines[hi].u16Col565);
            }
        }
    }
#endif

    // 5. Multi-channel traces with coincident flat-trace alternating dash
    uint16_t u16Cols = (psCache->u16Cols < (uint16_t)w) ? psCache->u16Cols : (uint16_t)w;
    uint8_t  u8Ch    = psCache->u8NumCh;
    if (psOps->pfVBar) {
        for (uint8_t ch = 0U; ch < u8Ch; ch++) {
            int16_t i16PrevMid = -1;
            uint16_t u16Col565 = psStyle->au16ChCol[ch];
            for (uint16_t c = 0U; c < u16Cols; c++) {
                if (!psCache->pu8Valid[c]) {
                    i16PrevMid = -1;
                    continue;
                }
                uint32_t u32Base = (uint32_t)c * (uint32_t)u8Ch;
                uint8_t  u8Top   = psCache->pu8YMin[u32Base + ch];
                uint8_t  u8Bot   = psCache->pu8YMax[u32Base + ch];
                if (u8Top == graphYCOL_INVALID || u8Bot == graphYCOL_INVALID) {
                    i16PrevMid = -1;
                    continue;
                }
                int16_t i16Y0 = (int16_t)(y0 + (int16_t)u8Top);
                int16_t i16Y1 = (int16_t)(y0 + (int16_t)u8Bot);
                int16_t i16Mid = (int16_t)((i16Y0 + i16Y1) / 2);

                if (psStyle->bConnectAdj && i16PrevMid >= 0) {
                    if (i16PrevMid < i16Y0) i16Y0 = i16PrevMid;
                    if (i16PrevMid > i16Y1) i16Y1 = i16PrevMid;
                }
                i16PrevMid = i16Mid;

                int16_t i16X = (int16_t)(x0 + (int16_t)c);
#ifndef graphNO_DASH
                if (u8Ch >= 2U && i16Y0 == i16Y1) {
                    uint8_t au8Ys[graphMAX_CH];
                    for (uint8_t k = 0U; k < u8Ch; k++) {
                        au8Ys[k] = psCache->pu8YMin[u32Base + k];
                    }
                    if (!bGraphDashVisible(au8Ys, u8Ch, ch, i16X)) {
                        continue;
                    }
                }
#endif
                if (i16Y1 < i16StripY || i16Y0 >= i16StripY + i16StripH) {
                    continue;
                }
                psOps->pfVBar(pvCtx, i16X, i16Y0, i16Y1, u16Col565);
            }
        }
    }

    // 6. Paused cursor vertical line & per-channel average markers
    if (psV && psV->bPaused && psOps->pfRect && psV->u16PlotCols > 0U) {
        int16_t cx = (int16_t)(x0 + (int16_t)(((uint32_t)psV->u16CursorCol * (uint32_t)w) / (uint32_t)psV->u16PlotCols));
        psOps->pfRect(pvCtx, cx, y0, 2, (int16_t)(h - 1), psStyle->u16CursorCol);
        if (psCache->sCursor.bValid) {
            for (uint8_t ch = 0U; ch < u8Ch; ch++) {
                int16_t my = i16GraphMapY(psCache->sCursor.asCh[ch].i32Avg,
                                          psCache->ai32Lo[ch], psCache->ai32Hi[ch], y0, h);
                if ((my + 3) >= i16StripY && (my - 1) < (i16StripY + i16StripH)) {
                    psOps->pfRect(pvCtx, (int16_t)(cx - 1), (int16_t)(my - 1), 4, 4, psStyle->au16ChCol[ch]);
                }
            }
        }
    }
}
