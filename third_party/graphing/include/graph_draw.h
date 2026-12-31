// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.
// graph_draw.h — Layer 3: strip-clipped RGB565 renderer via coarse primitive callbacks
#ifndef GRAPH_DRAW_H
#define GRAPH_DRAW_H

#include "graph_view.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t  i32Val;     // Threshold in channel's native fixed-point units (e.g. OVP/OCP/cutoff)
    uint8_t  u8Ch;       // Channel index [0 .. u8NumCh - 1]
    uint16_t u16Col565;  // RGB565 line color
} graph_hline_t;

typedef struct {
    void (*pfRect)(void *pvCtx, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t u16Col);
    void (*pfVBar)(void *pvCtx, int16_t x, int16_t y0, int16_t y1, uint16_t u16Col);
    void (*pfDashH)(void *pvCtx, int16_t x, int16_t y, int16_t w, uint16_t u16Col);
    void (*pfDashV)(void *pvCtx, int16_t x, int16_t y, int16_t h, uint16_t u16Col);
    void (*pfLine)(void *pvCtx, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t u16Col);
} graph_draw_ops_t;

typedef struct {
    int16_t              i16X0_px;
    int16_t              i16Y0_px;
    int16_t              i16W_px;      // Plot width in px (matches cache u16Cols)
    int16_t              i16H_px;      // Plot height in px (<= 254 for uint8_t relative Y cache)
    uint16_t             u16BgCol;
    uint16_t             u16GridCol;
    uint16_t             u16BorderCol;
    uint16_t             u16CursorCol;
    uint8_t              u8GridH;      // Horizontal divisions (e.g. 5 -> 4 interior lines)
    uint8_t              u8GridV;      // Vertical divisions (e.g. 6 -> 5 interior lines)
    uint8_t              u8NumCh;      // 1..graphMAX_CH
    uint16_t             au16ChCol[graphMAX_CH];
    graph_scale_mode_e   aeScale[graphMAX_CH];
    int32_t              ai32MinSpan[graphMAX_CH];
    int32_t              ai32Step[graphMAX_CH]; // Optional ZERO_TOP quantization step (>0 enables hysteresis)
    const graph_hline_t *psHlines;     // Optional threshold lines
    uint8_t              u8HlineCount;
    bool                 bFullBorder;  // false = L-frame (left+bottom), true = 4-side box
    bool                 bConnectAdj;  // Connect adjacent columns vertically to eliminate gaps
} graph_style_t;

// Caller-allocated per-column cache prepared once per frame before the strip loop.
// pu8YMin / pu8YMax store plot-relative Y offsets [0 .. i16H_px - 1] (graphYCOL_INVALID = empty).
typedef struct {
    uint16_t    u16Cols;
    uint8_t     u8NumCh;
    int32_t     ai32Lo[graphMAX_CH];
    int32_t     ai32Hi[graphMAX_CH];
    uint8_t    *pu8YMin;    // [u16Cols * u8NumCh] top pixel offset (mapped i32Max)
    uint8_t    *pu8YMax;    // [u16Cols * u8NumCh] bottom pixel offset (mapped i32Min)
    uint8_t    *pu8Valid;   // [u16Cols] 0 or 1
    bool        bHasSrc;
    bool        bAnyTier2;
    graph_col_t sCursor;    // Cached cursor column when psV->bPaused == true
} graph_frame_cache_t;

void vGraphPrepareFrame(const graph_view_t *psV, const graph_ring_t *psLive,
                        const graph_style_t *psStyle, graph_frame_cache_t *psCache);

void vGraphRenderStrip(const graph_draw_ops_t *psOps, void *pvCtx,
                       int16_t i16StripY, int16_t i16StripH,
                       const graph_view_t *psV, const graph_style_t *psStyle,
                       const graph_frame_cache_t *psCache);

#ifdef __cplusplus
}
#endif

#endif // GRAPH_DRAW_H
