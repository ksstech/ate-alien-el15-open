// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.h — Option A zero-heap multi-screen strip UI renderer (320x170 RGB565)
#ifndef EL15_UI_H
#define EL15_UI_H

#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_gfx_strip.h"
#include "el15_hist.h"
#include "el15_plot_ctrl.h"
#include "el15_profile.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    el15SCR_MAIN  = 0, // Boot standby / passive DUT voltmeter
    el15SCR_MODE  = 1, // Mode selector + persisted NVS profile banner
    el15SCR_LOAD  = 2, // Live CC/CV/CR/CP load screen
    el15SCR_PLOT  = 3, // Non-clearing 5/15/30/60/300 s transient & envelope plot
    el15SCR_BATT  = 4, // Battery discharge test screen
    el15SCR_FAULT = 5, // P1 latched protection fault banner
} el15_screen_e;

typedef void (*el15_strip_flush_fn)(int16_t i16Y, int16_t i16H, const uint16_t *pu16Px, void *pvUd);

typedef struct {
    el15_screen_e     eScreen;
    uint8_t           u8ModeCursor;  // Highlighted tile 0..5 on MODE screen
    el15_plot_ctrl_t *psPlot;        // Optional GRAPHS pause/cursor/pan controller
    uint8_t           u8LastKeyPlus1;// 0=none, 1..9 => physical key index 0..8
} el15_ui_state_t;

// Renders one full 320x170 frame strip-by-strip into pu16StripBuf (320 * el15STRIP_H pixels).
// Zero heap allocation; calls pfFlush for each horizontal strip.
void vEl15UiRenderFrame(const el15_ui_state_t *psUi,
                        const el15_ctrl_t *psCtrl,
                        const el15_prof_store_t *psProf,
                        const el15_hist_t *psHist,
                        const el15_disp_pwr_t *psDisp,
                        uint16_t *pu16StripBuf,
                        el15_strip_flush_fn pfFlush,
                        void *pvUd);

#ifdef __cplusplus
}
#endif

#endif // EL15_UI_H
