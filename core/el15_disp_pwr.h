// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_disp_pwr.h — Display dimming, screen saver, and event auto-wakeup FSM
#ifndef EL15_DISP_PWR_H
#define EL15_DISP_PWR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    el15DISP_ACTIVE = 0,
    el15DISP_DIM    = 1,
    el15DISP_SLEEP  = 2,
} el15_disp_state_e;

typedef enum {
    el15WAKE_KEY       = 0, // Physical keypad press
    el15WAKE_ALARM     = 1, // Protection alarm / fault trip
    el15WAKE_ERROR     = 2, // System / ADC / comm error
    el15WAKE_CYCLE_END = 3, // Timed test / battery cutoff / LIST end
} el15_wake_src_e;

typedef struct {
    uint8_t           u8ActiveLvl;      // 1..10 (verified TMR3_CH4 formula: lvl*9+10)
    uint8_t           u8DimLvl;         // 0..10 (0 = backlight off in saver)
    uint32_t          u32DimDelay_ms;   // 0 = disabled
    uint32_t          u32SleepDelay_ms; // 0 = never sleep (screen saver disabled)
    uint32_t          u32LastAct_ms;
    el15_disp_state_e eState;
    el15_wake_src_e   eLastWake;
} el15_disp_pwr_t;

void    vEl15DispPwrInit(el15_disp_pwr_t *psD, uint32_t u32Now_ms);
void    vEl15DispPwrTick(el15_disp_pwr_t *psD, uint32_t u32Now_ms);
// Immediately enters display sleep (backlight 0%) until woken by event
void    vEl15DispPwrSleepNow(el15_disp_pwr_t *psD);
// Returns true if event woke a dimmed/sleeping screen (caller absorbs key press for P1 safety)
bool    bEl15DispPwrWake(el15_disp_pwr_t *psD, el15_wake_src_e eSrc, uint32_t u32Now_ms);
// Returns TMR3_CH4 PWM duty (0..100%) verified against v2_seg1:0x080093E4
uint8_t u8El15DispPwrDuty_pct(const el15_disp_pwr_t *psD);

#ifdef __cplusplus
}
#endif

#endif // EL15_DISP_PWR_H
