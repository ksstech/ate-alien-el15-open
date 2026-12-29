// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_tran.h — Transient / dynamic load pulse engine (platform-independent, zero-heap)
#ifndef EL15_TRAN_H
#define EL15_TRAN_H

#include "el15_cal.h"
#include "el15_ctrl.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Fixed TMR5 tick rate: 60 MHz APB1 timer / (599 + 1) = 100 kHz (10 us resolution)
#define el15TRAN_TMR_HZ       100000UL
#define el15TRAN_TMR_DIV      599U
#define el15TRAN_CHUNK_MAX    60000UL // <= 65535 (16-bit TMR5_PR max)

typedef struct {
    bool             bArmed;
    bool             bBank2;        // Locked once on arming; ISR never toggles PA1
    el15_tran_mode_e eMode;
    uint32_t         u32DacA;       // Precomputed dual-DAC code for Level A
    uint32_t         u32DacB;       // Precomputed dual-DAC code for Level B
    uint32_t         u32TicksA;     // CONT Level A duration in 10 us ticks
    uint32_t         u32TicksB;     // CONT Level B duration in 10 us ticks
    uint32_t         u32PulseTicks; // PULS Level B duration in 10 us ticks
    uint32_t         u32RemTicks;   // Remaining 10 us ticks in current phase
    el15_tran_cfg_t  sArmedCfg;     // Snapshot for live edit re-arm detection
    uint8_t          u8CurLvl;      // el15_tran_lvl_e (OFF / A / B)
} el15_tran_rt_t;

// Immediately disarms runtime state and marks active transient level OFF.
void vEl15TranDisarm(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl);

// Returns true if live transient parameters changed since arming.
bool bEl15TranConfigChanged(const el15_tran_rt_t *psRt, const el15_ctrl_t *psCtrl);

// Precomputes Bank-1 or Bank-2 dual-DAC codes for both A & B and arms transient mode.
// Returns true on success; outputs initial DAC code and first TMR5_PR (0 = timer stopped).
bool bEl15TranArm(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl, const el15_cal_t *psCal,
                  uint32_t *pu32InitDac, uint16_t *pu16FirstPr);

// Handles *TRG / TRIGger[:IMMediate] or front-panel trigger in PULS / TOGG modes.
// Returns true if accepted; sets *pu32OutDac and *pu16Pr (0 = timer stopped, >0 = start/reload).
bool bEl15TranTrigger(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl,
                      uint32_t *pu32OutDac, uint16_t *pu16Pr);

// Pure-C TMR5 ISR step. Checks P1 safety/load_on first; if tripped/OFF, outputs HARD-OFF & stops timer.
// Returns true if timer should continue running with *pu16NextPr, false to stop timer.
bool bEl15TranIsrTick(el15_tran_rt_t *psRt, el15_ctrl_t *psCtrl,
                      uint32_t *pu32OutDac, uint16_t *pu16NextPr, bool *pbWriteDac);

#ifdef __cplusplus
}
#endif

#endif // EL15_TRAN_H
