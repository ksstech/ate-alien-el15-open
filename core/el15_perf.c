// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_perf.c — Zero-heap 6-bucket DWT cycle recorder (EL15_ENABLE_PERF=1 only)
#include "el15_perf.h"

#if EL15_ENABLE_PERF

#include <string.h>

static el15_perf_bucket_t s_asBuckets[el15PERF_COUNT];

static const char *const k_apcNames[el15PERF_COUNT] = {
    "ctrl_200hz",
    "sess_tick",
    "ui_frame",
    "ui_topbar",
    "scpi_exec",
    "loop_iter"
};

void vEl15PerfReset(void)
{
    memset(s_asBuckets, 0, sizeof(s_asBuckets));
}

void vEl15PerfRecordSpan(el15_perf_id_e eId, uint32_t u32StartCyc, uint32_t u32EndCyc)
{
    if ((unsigned)eId >= (unsigned)el15PERF_COUNT) return;
    // Unsigned 32-bit wrap-safe subtraction (handles 17.895 s wrap at 240 MHz)
    uint32_t u32Delta = (uint32_t)(u32EndCyc - u32StartCyc);
    el15_perf_bucket_t *psB = &s_asBuckets[eId];
    if (psB->u32Count == 0U || u32Delta < psB->u32MinCyc) {
        psB->u32MinCyc = u32Delta;
    }
    if (u32Delta > psB->u32MaxCyc) {
        psB->u32MaxCyc = u32Delta;
    }
    uint32_t u32NewLo = psB->u32SumLo + u32Delta;
    if (u32NewLo < psB->u32SumLo) {
        psB->u32SumHi++;
    }
    psB->u32SumLo = u32NewLo;
    if (psB->u32Count != UINT32_MAX) {
        psB->u32Count++;
    }
}

const el15_perf_bucket_t *psEl15PerfGet(el15_perf_id_e eId)
{
    if ((unsigned)eId >= (unsigned)el15PERF_COUNT) return NULL;
    return &s_asBuckets[eId];
}

const char *pcEl15PerfName(el15_perf_id_e eId)
{
    if ((unsigned)eId >= (unsigned)el15PERF_COUNT) return "";
    return k_apcNames[eId];
}

#endif // EL15_ENABLE_PERF
