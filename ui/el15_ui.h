// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ui.h — Zero-heap 18-screen Focus Ring strip UI renderer (320x170 RGB565)
// Matches ISO 9241-110 / bench-instrument 3-state model (Default / Focused / Editing).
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
    el15SCR_MAIN     = 0,  // Boot standby / passive DUT voltmeter + Profile & OxP cards
    el15SCR_MODE     = 1,  // MODE selector + persisted NVS profile banner
    el15SCR_LOAD     = 2,  // Live CC/CV/CR/CP load screen (3 focusable right cards)
    el15SCR_PLOT     = 3,  // Non-clearing 5/15/30/60/300 s V/I/P plot
    el15SCR_BATT     = 4,  // Battery discharge test screen (4 focusable bottom cards)
    el15SCR_FAULT    = 5,  // P1 latched protection fault modal overlay
    el15SCR_MENU     = 6,  // 2x4 icon tile menu grid (zero duplication)
    el15SCR_DCR      = 7,  // DC internal resistance screen (3 focusable bottom cards)
    el15SCR_PROT     = 8,  // Protection thresholds editor
    el15SCR_COMM     = 9,  // USB/BLE/SPP/4W comm settings
    el15SCR_DIAG     = 10, // Diagnostics, self-test, SYST:DIAG & DFU/OTA
    el15SCR_PROFILES   = 11, // NVS test profiles P0..P7 (Load / Edit)
    el15SCR_SYSTEM     = 12, // Display brightness, dim, saver, buzzer, boot mode, *RST
    el15SCR_PROF_EDIT  = 13, // Direct profile editor (Name, Mode, Setpoint, Cutoff, OxP, Sense)
    el15SCR_SCPI_HELP  = 14, // 3x3 categorized SCPI Help matrix (matches ate-atorch-t3-open)
    el15SCR_SCPI_TOPIC = 15, // Scrollable color-styled SCPI topic viewer
    el15SCR_TRAN       = 16, // Dynamic / transient pulse mode (CONT / PULS / TOGG)
    el15SCR_LIST       = 17, // Programmable sequence LIST & timed auto-stop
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

#define el15TEXT_EDIT_MAX 14U

typedef struct {
    bool        bActive;
    const char *pcTitle;
    char        acText[el15TEXT_EDIT_MAX + 1U];
    uint8_t     u8Len;       // Editable character slots (<= el15TEXT_EDIT_MAX)
    uint8_t     u8CursorPos; // 0..u8Len-1 (left to right)
    uint8_t     u8SlotIdx;   // Target profile slot (0..7)
} el15_text_edit_t;

typedef struct {
    bool    bActive;
    uint8_t u8Row;
    int32_t i32Draft;
} el15_inline_edit_t;

typedef struct {
    el15_screen_e      eScreen;
    uint8_t            u8Focus;        // Highlighted card/row/tile index on current screen
    el15_plot_ctrl_t  *psPlot;         // Optional GRAPHS pause/cursor/pan controller
    uint8_t            u8SubAction;    // PROFILES: 0=LOAD,1=EDIT; MAIN: valid prof idx; PROF_EDIT: slot 0..7
    el15_num_edit_t    sEdit;          // Optional active digit-by-digit numeric edit popover
    el15_text_edit_t   sTextEdit;      // Optional active profile name text-edit popover
    el15_inline_edit_t sInline;        // Optional staged inline stepper draft (SYSTEM/COMM/PROF_EDIT)
    uint8_t            u8HelpPage;     // 0=off, 1=context screen help, 2=global keys & SCPI help
    const char        *pcToast;        // Optional short feedback toast in footer
    bool               bToastGood;     // true=green confirmation toast, false=amber notice toast
} el15_ui_state_t;

// Updates live hardware self-test health displayed on DIAG screen.
void vEl15UiSetHwHealth(uint8_t u8AdcType, bool bStorageMounted);

// Non-blocking strip-sliced frame iterator state (P4-RT-01: 1 strip per main() iteration)
typedef struct {
    el15_screen_e eScr;
    uint16_t      u16Bg;
    uint16_t      u16Fg;
    const char   *pcTag;
    int16_t       i16Y;
    int16_t       i16YEnd;
    bool          bTopBarOnly;
    bool          bActive;
} el15_ui_frame_ctx_t;

// Locks frame metadata (and PLOT column cache once) and resets strip cursor to y = 0.
void vEl15UiFrameBegin(el15_ui_frame_ctx_t *psCtx,
                       const el15_ui_state_t *psUi,
                       const el15_ctrl_t *psCtrl,
                       const el15_hist_t *psHist,
                       bool bTopBarOnly);

// Renders and flushes exactly ONE horizontal strip (<= el15STRIP_H rows).
// Returns true while more strips remain, false once the frame completes (psCtx->bActive = false).
bool bEl15UiFrameStep(el15_ui_frame_ctx_t *psCtx,
                      const el15_ui_state_t *psUi,
                      const el15_ctrl_t *psCtrl,
                      const el15_prof_store_t *psProf,
                      const el15_hist_t *psHist,
                      const el15_disp_pwr_t *psDisp,
                      uint16_t *pu16StripBuf,
                      el15_strip_flush_fn pfFlush,
                      void *pvUd);

// Renders only the top 22 px status bar (strips 0..1) for fast periodic refresh on static screens.
void vEl15UiRenderTopBarOnly(const el15_ui_state_t *psUi,
                             const el15_ctrl_t *psCtrl,
                             uint16_t *pu16StripBuf,
                             el15_strip_flush_fn pfFlush,
                             void *pvUd);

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
