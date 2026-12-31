// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.
// graph_ring.h — Layer 1: zero-heap caller-backed 1-tier / 2-tier multi-channel history ring
#ifndef GRAPH_RING_H
#define GRAPH_RING_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef graphMAX_CH
#define graphMAX_CH 4U
#endif

typedef struct {
    int32_t i32Min;
    int32_t i32Max;
    int32_t i32Avg;
} graph_env32_t;

// Compact 16-bit unsigned Tier-2 envelope bucket (6 B/channel; 12 B for 2 channels).
// Values <= 0 clamp to 0; values > 65535 clamp to 65535 after optional u16T2Div scaling.
typedef struct {
    uint16_t u16Min;
    uint16_t u16Max;
    uint16_t u16Avg;
} graph_env16_t;

typedef struct {
    uint8_t        u8NumCh;        // 1..graphMAX_CH
    uint16_t       u16T1Period_ms; // Tier-1 sample period in ms (e.g. 5 ms = 200 Hz, 100 ms = 10 Hz)
    uint32_t       u32T1Cap;       // Caller-allocated Tier-1 sample capacity (e.g. 160 or 3000)
    int32_t       *pi32T1Buf;      // [u32T1Cap * u8NumCh] interleaved raw Tier-1 samples
    // Optional Tier 2 (set u32T2Cap = 0 or psT2Buf = NULL for 1-tier low-RAM targets)
    uint16_t       u16T2Decim;     // Tier-1 samples per Tier-2 bucket (e.g. 20 -> 10 Hz)
    uint32_t       u32T2Cap;       // Caller-allocated Tier-2 bucket capacity (0 = disabled)
    uint16_t       u16T2Div;       // Fixed-point divisor T1 -> u16 T2 (0 or 1 = unscaled; e.g. 10 = 0.1mV -> 1mV)
    graph_env16_t *psT2Buf;        // [u32T2Cap * u8NumCh] interleaved min/max/avg buckets
} graph_ring_cfg_t;

typedef struct {
    graph_ring_cfg_t sCfg;
    uint32_t         u32T1Head;
    uint32_t         u32T1Count;
    uint32_t         u32T2Head;
    uint32_t         u32T2Count;
    uint32_t         u32AccCount;
    int32_t          ai32AccSum[graphMAX_CH];
    int32_t          ai32AccMin[graphMAX_CH];
    int32_t          ai32AccMax[graphMAX_CH];
} graph_ring_t;

typedef struct {
    graph_env32_t asCh[graphMAX_CH];
    bool          bValid;
    bool          bIsTier2;
} graph_col_t;

void     vGraphRingInit(graph_ring_t *psR, const graph_ring_cfg_t *psCfg);
void     vGraphRingClear(graph_ring_t *psR);
void     vGraphRingPush(graph_ring_t *psR, const int32_t *pi32Sample);
uint32_t u32GraphRingMaxAge_ms(const graph_ring_t *psR);
void     vGraphRingQuerySpanCol(const graph_ring_t *psR, uint32_t u32RightAge_ms,
                                uint32_t u32Win_ms, uint16_t u16Col, uint16_t u16Cols,
                                graph_col_t *psOut);
bool     bGraphRingReadT1(const graph_ring_t *psR, uint32_t u32OldestIdx, int32_t *pi32Out);
bool     bGraphRingReadT2(const graph_ring_t *psR, uint32_t u32OldestIdx, graph_env16_t *psOut);
// Deep-copies ring state and caller buffers from psSrc into pre-initialized psDst (preserves psDst pointers).
bool     bGraphRingCopy(graph_ring_t *psDst, const graph_ring_t *psSrc);

#ifdef __cplusplus
}
#endif

#endif // GRAPH_RING_H
