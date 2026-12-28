// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_perf.h — Compile-gated Cortex-M4 DWT->CYCCNT bucket profiler (EL15_PERF=1)
// Compiles to 0 B Flash and 0 B SRAM when EL15_ENABLE_PERF == 0.
#ifndef EL15_PERF_H
#define EL15_PERF_H

#include <stdint.h>

#ifndef EL15_ENABLE_PERF
#define EL15_ENABLE_PERF 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    el15PERF_CTRL_200HZ = 0, // el15_ctrl_update_meas + vActiveLoadRegulateTick + vEl15HistPush
    el15PERF_SESS_TICK  = 1, // vEl15SessLogTick
    el15PERF_UI_FRAME   = 2, // vEl15UiRenderFrame (including XMC blit)
    el15PERF_UI_TOPBAR  = 3, // vEl15UiRenderTopBarOnly
    el15PERF_SCPI_EXEC  = 4, // vScpiExec dispatch + formatting
    el15PERF_LOOP_ITER  = 5, // main-loop period / jitter
    el15PERF_COUNT      = 6
} el15_perf_id_e;

typedef struct {
    uint32_t u32Count;
    uint32_t u32MinCyc;
    uint32_t u32MaxCyc;
    uint32_t u32SumLo; // 64-bit cycle total (pure 32-bit carry add; zero libgcc 64-bit div)
    uint32_t u32SumHi;
} el15_perf_bucket_t;

#if EL15_ENABLE_PERF
void                      vEl15PerfReset(void);
void                      vEl15PerfRecordSpan(el15_perf_id_e eId, uint32_t u32StartCyc, uint32_t u32EndCyc);
const el15_perf_bucket_t *psEl15PerfGet(el15_perf_id_e eId);
const char               *pcEl15PerfName(el15_perf_id_e eId);

#ifdef DWT_CYCCNT
#define el15PERF_START(var)         uint32_t var = DWT_CYCCNT
#define el15PERF_END(id, var)       vEl15PerfRecordSpan((id), (var), DWT_CYCCNT)
#endif
#else
#define vEl15PerfReset()            ((void)0)
#define el15PERF_START(var)         ((void)0)
#define el15PERF_END(id, var)       ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif // EL15_PERF_H
