// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_sess_log.h — P1-safe RAM-buffered adaptive session log producer (G-07 / P3-1)
// ZERO Flash writes while load_on == true; flushes batch to LittleFS only when load_on == false.
#ifndef EL15_SESS_LOG_H
#define EL15_SESS_LOG_H

#include "el15_ctrl.h"
#include "el15_storage.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15SESS_BUF_CAP         256U  // 256 * 24 B = 6,144 B static SRAM (0 B heap)
#define el15SESS_BASE_PERIOD_MS  1000U // Initial sample cadence (1 s; doubles on 2:1 fold)

// u8Flags bit definitions in el15_sess_rec_t
#define el15SESS_FLG_LOAD_ON     (1U << 0)
#define el15SESS_FLG_SENSE_4W    (1U << 1)
#define el15SESS_FLG_FAULT       (1U << 2)
#define el15SESS_FLG_SUMMARY     (1U << 3)

typedef struct {
    el15_sess_rec_t asBuf[el15SESS_BUF_CAP];
    uint16_t        u16Count;
    uint32_t        u32Period_ms;
    uint32_t        u32LastSample_ms;
    uint32_t        u32LastAh_uAh; // Preserves pre-*RST saturated Ah/Wh if *RST ends a run
    uint32_t        u32LastWh_uWh;
    bool            bRunActive;
    bool            bFlushPending;
} el15_sess_log_t;

void vEl15SessLogInit(el15_sess_log_t *psLog);

// Pure RAM capture & run-end summary enqueue — NEVER accesses Flash.
// Call outside the 200 Hz ISR / hot control step.
void vEl15SessLogTick(el15_sess_log_t *psLog, const el15_ctrl_t *psCtrl, uint32_t u32Now_ms);

// P1-gated batch flush to LittleFS (/log/session.bin).
// Refuses all Flash I/O while psCtrl->load_on == true (returns 0 without touching Flash).
// Returns number of records flushed (>= 0) or negative storage error code.
int  xEl15SessLogFlush(el15_sess_log_t *psLog, const el15_ctrl_t *psCtrl, el15_storage_t *psSt);

#ifdef __cplusplus
}
#endif

#endif // EL15_SESS_LOG_H
