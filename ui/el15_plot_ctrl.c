// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_plot_ctrl.c — Interactive GRAPHS (PLOT) mode controller (Live / Hold / Zoom / Pan / Cursor)
#include "el15_plot_ctrl.h"

#include <string.h>

static const uint32_t s_au32Win_ms[5] = { 5000U, 15000U, 30000U, 60000U, 300000U };

static int iWinIndex(uint32_t u32Win_ms)
{
    for (int i = 0; i < 5; i++) {
        if (s_au32Win_ms[i] == u32Win_ms) return i;
    }
    return 3; // 60 s default
}

static void vUpdateCursorCol(el15_plot_ctrl_t *psPlot)
{
    uint32_t u32MaxCol = (psPlot->u16PlotCols > 1U) ? (uint32_t)(psPlot->u16PlotCols - 1U) : 1U;
    uint32_t u32RelFromRight = (psPlot->u32CursorAge_ms >= psPlot->u32ViewRightAge_ms)
                                   ? (psPlot->u32CursorAge_ms - psPlot->u32ViewRightAge_ms)
                                   : 0U;
    if (u32RelFromRight > psPlot->u32Win_ms) {
        u32RelFromRight = psPlot->u32Win_ms;
    }
    uint32_t u32ColFromRight = (uint32_t)(((uint64_t)u32RelFromRight * u32MaxCol + (psPlot->u32Win_ms / 2U)) / psPlot->u32Win_ms);
    if (u32ColFromRight > u32MaxCol) u32ColFromRight = u32MaxCol;
    psPlot->u16CursorCol = (uint16_t)(u32MaxCol - u32ColFromRight);
}

static void vClampViewportAroundCursor(el15_plot_ctrl_t *psPlot, uint32_t u32MaxAge_ms)
{
    if (psPlot->u32CursorAge_ms > u32MaxAge_ms) {
        psPlot->u32CursorAge_ms = u32MaxAge_ms;
    }
    uint32_t u32Half = psPlot->u32Win_ms / 2U;
    uint32_t u32Right = (psPlot->u32CursorAge_ms > u32Half) ? (psPlot->u32CursorAge_ms - u32Half) : 0U;

    // Clamp viewport right edge so window never pans past recorded oldest age
    uint32_t u32MaxRight = (u32MaxAge_ms > psPlot->u32Win_ms) ? (u32MaxAge_ms - psPlot->u32Win_ms) : 0U;
    if (u32Right > u32MaxRight) {
        u32Right = u32MaxRight;
    }
    psPlot->u32ViewRightAge_ms = u32Right;
    psPlot->bAtStartLimit      = (psPlot->u32CursorAge_ms >= u32MaxAge_ms);
    psPlot->bAtEndLimit        = (psPlot->u32CursorAge_ms == 0U);
    vUpdateCursorCol(psPlot);
}

static void vEnterPause(el15_plot_ctrl_t *psPlot, const el15_hist_t *psLiveHist)
{
    if (psPlot->psFreeze && psLiveHist) {
        *psPlot->psFreeze = *psLiveHist;
        psPlot->u32Win_ms = (uint32_t)eEl15HistGetWindow(psLiveHist) * 1000U;
    }
    psPlot->bPaused            = true;
    psPlot->u32ViewRightAge_ms = 0U;
    psPlot->u32CursorAge_ms    = 0U;
    psPlot->u16CursorCol       = (psPlot->u16PlotCols > 0U) ? (uint16_t)(psPlot->u16PlotCols - 1U) : 0U;
    psPlot->bAtEndLimit        = true;
    psPlot->bAtStartLimit      = (psPlot->psFreeze && u32El15HistMaxAge_ms(psPlot->psFreeze) == 0U);
}

void vEl15PlotInit(el15_plot_ctrl_t *psPlot, el15_hist_t *psFreezeBuf, uint16_t u16PlotCols)
{
    if (!psPlot) return;
    memset(psPlot, 0, sizeof(*psPlot));
    psPlot->psFreeze    = psFreezeBuf;
    psPlot->u16PlotCols = (u16PlotCols == 0U) ? el15PLOT_DEFAULT_COLS : u16PlotCols;
    psPlot->u32Win_ms   = 60000U;
}

el15_plot_act_e eEl15PlotHandleKey(el15_plot_ctrl_t *psPlot, el15_hist_t *psLiveHist,
                                   el15_plot_key_e eKey, uint8_t u8StepCols)
{
    if (!psPlot || !psLiveHist) return el15PLOT_ACT_NONE;
    if (u8StepCols == 0U) u8StepCols = 1U;

    if (!psPlot->bPaused) {
        // Keep window synced with SCPI DISP:PLOT:WIND in live mode
        psPlot->u32Win_ms = (uint32_t)eEl15HistGetWindow(psLiveHist) * 1000U;
    }

    switch (eKey) {
    case el15PKEY_UP:
    case el15PKEY_DOWN: {
        int iIdx = iWinIndex(psPlot->u32Win_ms);
        if (eKey == el15PKEY_UP && iIdx < 4) iIdx++;
        if (eKey == el15PKEY_DOWN && iIdx > 0) iIdx--;
        psPlot->u32Win_ms = s_au32Win_ms[iIdx];
        (void)xEl15HistSetWindow(psLiveHist, psPlot->u32Win_ms / 1000U);
        if (psPlot->bPaused && psPlot->psFreeze) {
            (void)xEl15HistSetWindow(psPlot->psFreeze, psPlot->u32Win_ms / 1000U);
            vClampViewportAroundCursor(psPlot, u32El15HistMaxAge_ms(psPlot->psFreeze));
        }
        return el15PLOT_ACT_NONE;
    }
    case el15PKEY_OK:
        if (!psPlot->bPaused) {
            vEnterPause(psPlot, psLiveHist);
        } else {
            psPlot->bPaused            = false;
            psPlot->u32ViewRightAge_ms = 0U;
            psPlot->bAtStartLimit      = false;
            psPlot->bAtEndLimit        = false;
        }
        return el15PLOT_ACT_NONE;

    case el15PKEY_BACK:
        if (psPlot->bPaused) {
            psPlot->bPaused            = false;
            psPlot->u32ViewRightAge_ms = 0U;
            psPlot->bAtStartLimit      = false;
            psPlot->bAtEndLimit        = false;
            return el15PLOT_ACT_NONE;
        }
        return el15PLOT_ACT_EXIT_SCREEN;

    case el15PKEY_LEFT: {
        if (!psPlot->bPaused) {
            vEnterPause(psPlot, psLiveHist);
        }
        const el15_hist_t *psSrc = psEl15PlotSource(psPlot, psLiveHist);
        uint32_t u32MaxAge_ms = u32El15HistMaxAge_ms(psSrc);
        uint32_t u32Step_ms   = (uint32_t)(((uint64_t)psPlot->u32Win_ms * u8StepCols) / psPlot->u16PlotCols);
        if (u32Step_ms < 5U) u32Step_ms = 5U;

        if (psPlot->u32CursorAge_ms + u32Step_ms >= u32MaxAge_ms) {
            psPlot->u32CursorAge_ms = u32MaxAge_ms;
            psPlot->bAtStartLimit   = true;
        } else {
            psPlot->u32CursorAge_ms += u32Step_ms;
            psPlot->bAtStartLimit    = false;
        }
        psPlot->bAtEndLimit = (psPlot->u32CursorAge_ms == 0U);

        // If cursor reaches/passes left edge of viewport, pan viewport left cleanly
        uint32_t u32LeftAge_ms = psPlot->u32ViewRightAge_ms + psPlot->u32Win_ms;
        if (psPlot->u32CursorAge_ms > u32LeftAge_ms) {
            psPlot->u32ViewRightAge_ms = psPlot->u32CursorAge_ms - psPlot->u32Win_ms;
        }
        vUpdateCursorCol(psPlot);
        return el15PLOT_ACT_NONE;
    }
    case el15PKEY_RIGHT: {
        if (!psPlot->bPaused) {
            return el15PLOT_ACT_NONE;
        }
        uint32_t u32Step_ms = (uint32_t)(((uint64_t)psPlot->u32Win_ms * u8StepCols) / psPlot->u16PlotCols);
        if (u32Step_ms < 5U) u32Step_ms = 5U;

        if (psPlot->u32CursorAge_ms <= u32Step_ms) {
            psPlot->u32CursorAge_ms = 0U;
            psPlot->bAtEndLimit     = true;
        } else {
            psPlot->u32CursorAge_ms -= u32Step_ms;
            psPlot->bAtEndLimit      = false;
        }
        psPlot->bAtStartLimit = false;

        // If cursor reaches/passes right edge of panned viewport, pan right back toward 0.0 s
        if (psPlot->u32CursorAge_ms < psPlot->u32ViewRightAge_ms) {
            psPlot->u32ViewRightAge_ms = psPlot->u32CursorAge_ms;
        }
        vUpdateCursorCol(psPlot);
        return el15PLOT_ACT_NONE;
    }
    }
    return el15PLOT_ACT_NONE;
}

const el15_hist_t *psEl15PlotSource(const el15_plot_ctrl_t *psPlot, const el15_hist_t *psLiveHist)
{
    if (psPlot && psPlot->bPaused && psPlot->psFreeze) {
        return psPlot->psFreeze;
    }
    return psLiveHist;
}

void vEl15PlotQueryCursor(const el15_plot_ctrl_t *psPlot, const el15_hist_t *psLiveHist,
                          el15_hist_col_t *psOut)
{
    if (!psOut) return;
    memset(psOut, 0, sizeof(*psOut));
    if (!psPlot || !psPlot->bPaused) return;
    const el15_hist_t *psSrc = psEl15PlotSource(psPlot, psLiveHist);
    vEl15HistQuerySpanCol(psSrc, psPlot->u32ViewRightAge_ms, psPlot->u32Win_ms,
                          psPlot->u16CursorCol, psPlot->u16PlotCols, psOut);
}
