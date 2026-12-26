// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_plot_ctrl.h — Interactive GRAPHS (PLOT) mode controller (Live / Hold / Zoom / Pan / Cursor)
#ifndef EL15_PLOT_CTRL_H
#define EL15_PLOT_CTRL_H

#include "el15_hist.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15PLOT_DEFAULT_COLS 300U

typedef enum {
    el15PKEY_UP    = 0, // Longer period (5 -> 300 s)
    el15PKEY_DOWN  = 1, // Shorter period (300 -> 5 s)
    el15PKEY_LEFT  = 2, // Cursor left / pan older (auto-pauses from LIVE)
    el15PKEY_RIGHT = 3, // Cursor right / pan newer
    el15PKEY_OK    = 4, // Toggle Pause (HOLD) <-> LIVE
    el15PKEY_BACK  = 5, // Exit Pause -> LIVE; if already LIVE -> exit GRAPHS
} el15_plot_key_e;

typedef enum {
    el15PLOT_ACT_NONE        = 0,
    el15PLOT_ACT_EXIT_SCREEN = 1,
} el15_plot_act_e;

typedef struct {
    el15_hist_t *psFreeze;          // Caller-owned static snapshot frozen on Pause (60 KiB)
    uint16_t     u16PlotCols;       // Horizontal trace width in pixels (default 300)
    bool         bPaused;           // false=LIVE, true=HOLD
    uint32_t     u32Win_ms;         // 5000 | 15000 | 30000 | 60000 | 300000
    uint32_t     u32ViewRightAge_ms;// Viewport right-edge age relative to freeze (0 = newest)
    uint32_t     u32CursorAge_ms;   // Cursor age relative to freeze (0 .. u32MaxAge_ms)
    uint16_t     u16CursorCol;      // Cursor X column in [0, u16PlotCols-1]
    bool         bAtStartLimit;     // Clamped at oldest recorded sample
    bool         bAtEndLimit;       // Clamped at freeze instant (0.0 s)
} el15_plot_ctrl_t;

void            vEl15PlotInit(el15_plot_ctrl_t *psPlot, el15_hist_t *psFreezeBuf, uint16_t u16PlotCols);
el15_plot_act_e eEl15PlotHandleKey(el15_plot_ctrl_t *psPlot, el15_hist_t *psLiveHist,
                                   el15_plot_key_e eKey, uint8_t u8StepCols);
// Returns active history source (psFreeze when paused, else psLiveHist) and viewport right age.
const el15_hist_t *psEl15PlotSource(const el15_plot_ctrl_t *psPlot, const el15_hist_t *psLiveHist);
// Queries exact telemetry envelope at the current cursor position (valid only when bPaused == true).
void            vEl15PlotQueryCursor(const el15_plot_ctrl_t *psPlot, const el15_hist_t *psLiveHist,
                                     el15_hist_col_t *psOut);

#ifdef __cplusplus
}
#endif

#endif // EL15_PLOT_CTRL_H
