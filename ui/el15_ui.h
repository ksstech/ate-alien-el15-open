// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.h — Option A zero-heap 11-screen strip UI renderer (320x170 RGB565)
// Matches approved full-color mockups in docs/ui/*.svg (tools/gen_ui_mockups.py).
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
    el15SCR_MAIN  = 0,  // Boot standby / passive DUT voltmeter + OxP summary
    el15SCR_MODE  = 1,  // MODE selector + persisted NVS profile banner (mode_select.svg)
    el15SCR_LOAD  = 2,  // Live CC/CV/CR/CP load screen (home_cc.svg)
    el15SCR_PLOT  = 3,  // Non-clearing 5/15/30/60/300 s V/I/P plot (graphs_vip.svg)
    el15SCR_BATT  = 4,  // Battery discharge test screen (home_batt.svg)
    el15SCR_FAULT = 5,  // P1 latched protection fault overlay (fault_ovp.svg)
    el15SCR_MENU  = 6,  // 2x4 icon tile menu grid (menu_grid.svg)
    el15SCR_DCR   = 7,  // DC internal resistance pulse screen (home_dcr.svg)
    el15SCR_PROT  = 8,  // Protection thresholds editor (protect_cfg.svg)
    el15SCR_COMM  = 9,  // USB/BLE/SPP/4W comm settings (comm_cfg.svg)
    el15SCR_DIAG  = 10, // Diagnostics, self-test, SYST:DIAG & DFU/OTA (diag_info.svg)
} el15_screen_e;

typedef void (*el15_strip_flush_fn)(int16_t i16Y, int16_t i16H, const uint16_t *pu16Px, void *pvUd);

typedef struct {
    bool        bActive;
    const char *pcTitle;
    const char *pcUnit;
    int32_t     i32Val;      // Scaled integer value (value * 10^u8FracDigs)
    int32_t     i32Min;
    int32_t     i32Max;
    uint8_t     u8TotalDigs; // Total digits displayed (e.g. 4 for "62.00")
    uint8_t     u8FracDigs;  // Digits right of decimal point (0..3)
    uint8_t     u8CursorPos; // 0 = least-significant digit, u8TotalDigs-1 = most-significant
    uint8_t     u8TargetId;  // Caller parameter identifier
} el15_num_edit_t;

typedef struct {
    el15_screen_e     eScreen;
    uint8_t           u8ModeCursor;   // Highlighted row/tile index on MODE/MENU/PROT/COMM/DIAG
    el15_plot_ctrl_t *psPlot;         // Optional GRAPHS pause/cursor/pan controller
    uint8_t           u8LastKeyPlus1; // 0=none, 1..9 => physical key index 0..8
    el15_num_edit_t   sEdit;          // Optional active digit-by-digit numeric edit popover
    const char       *pcToast;        // Optional short feedback toast in footer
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
