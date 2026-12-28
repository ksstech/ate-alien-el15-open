// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_disp_pwr.c — Display dimming, screen saver, and auto-wakeup state machine
#include "el15_disp_pwr.h"

#include <string.h>

static uint8_t u8LvlToDuty_pct(uint8_t u8Lvl)
{
    if (u8Lvl == 0U) {
        return 0U;
    }
    if (u8Lvl > 10U) {
        u8Lvl = 10U;
    }
    // Verified stock TMR3_CH4 formula (v2_seg1 @ 0x080093E4): duty = lvl * 9 + 10
    return (uint8_t)(u8Lvl * 9U + 10U);
}

void vEl15DispPwrInit(el15_disp_pwr_t *psD, uint32_t u32Now_ms)
{
    if (!psD) {
        return;
    }
    memset(psD, 0, sizeof(*psD));
    psD->u8ActiveLvl      = 7U;            // Stock default (73% duty)
    psD->u8DimLvl         = 1U;            // 19% dim level
    psD->u32DimDelay_ms   = 300000U;       // 5 min dim
    psD->u32SleepDelay_ms = 1800000U;      // 30 min sleep (stock default)
    psD->u32LastAct_ms    = u32Now_ms;
    psD->eState           = el15DISP_ACTIVE;
}

void vEl15DispPwrTick(el15_disp_pwr_t *psD, uint32_t u32Now_ms)
{
    if (!psD || psD->eState == el15DISP_SLEEP) {
        return;
    }
    if ((int32_t)(u32Now_ms - psD->u32LastAct_ms) < 0) {
        return;
    }
    uint32_t u32Idle_ms = u32Now_ms - psD->u32LastAct_ms;
    if (psD->u32SleepDelay_ms > 0U && u32Idle_ms >= psD->u32SleepDelay_ms) {
        psD->eState = el15DISP_SLEEP;
    } else if (psD->u32DimDelay_ms > 0U && u32Idle_ms >= psD->u32DimDelay_ms) {
        psD->eState = el15DISP_DIM;
    } else {
        psD->eState = el15DISP_ACTIVE;
    }
}

void vEl15DispPwrSleepNow(el15_disp_pwr_t *psD)
{
    if (psD) {
        psD->eState = el15DISP_SLEEP;
    }
}

bool bEl15DispPwrWake(el15_disp_pwr_t *psD, el15_wake_src_e eSrc, uint32_t u32Now_ms)
{
    if (!psD) {
        return false;
    }
    bool bWasAsleep   = (psD->eState != el15DISP_ACTIVE);
    psD->u32LastAct_ms = u32Now_ms;
    psD->eState        = el15DISP_ACTIVE;
    psD->eLastWake     = eSrc;
    return bWasAsleep;
}

uint8_t u8El15DispPwrDuty_pct(const el15_disp_pwr_t *psD)
{
    if (!psD) {
        return 0U;
    }
    switch (psD->eState) {
    case el15DISP_ACTIVE: return u8LvlToDuty_pct(psD->u8ActiveLvl);
    case el15DISP_DIM:    return u8LvlToDuty_pct(psD->u8DimLvl);
    case el15DISP_SLEEP:  return 0U;
    }
    return 0U;
}
