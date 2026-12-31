// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_plot_ctrl.c — Thin EL15 wrapper over z-comp/graphing Layer 2 (graph_view)
#include "el15_plot_ctrl.h"

#include <string.h>

static const uint32_t k_au32El15Wins_ms[5] = { 5000U, 15000U, 30000U, 60000U, 300000U };

static void vSyncMirrors(el15_plot_ctrl_t *psPlot)
{
    psPlot->u16PlotCols        = psPlot->sView.u16PlotCols;
    psPlot->bPaused            = psPlot->sView.bPaused;
    psPlot->u32Win_ms          = u32GraphViewWin_ms(&psPlot->sView);
    psPlot->u32ViewRightAge_ms = psPlot->sView.u32ViewRightAge_ms;
    psPlot->u32CursorAge_ms    = psPlot->sView.u32CursorAge_ms;
    psPlot->u16CursorCol       = psPlot->sView.u16CursorCol;
    psPlot->bAtStartLimit      = psPlot->sView.bAtStartLimit;
    psPlot->bAtEndLimit        = psPlot->sView.bAtEndLimit;
}

void vEl15PlotInit(el15_plot_ctrl_t *psPlot, el15_hist_t *psFreezeBuf, uint16_t u16PlotCols)
{
    if (!psPlot) {
        return;
    }
    memset(psPlot, 0, sizeof(*psPlot));
    psPlot->psFreeze = psFreezeBuf;
    if (psFreezeBuf) {
        vEl15HistInit(psFreezeBuf);
    }
    uint16_t u16Cols = (u16PlotCols == 0U) ? el15PLOT_DEFAULT_COLS : u16PlotCols;
    vGraphViewInit(&psPlot->sView, psFreezeBuf ? &psFreezeBuf->sRing : NULL,
                   k_au32El15Wins_ms, 5U, 3U, u16Cols);
    vSyncMirrors(psPlot);
}

el15_plot_act_e eEl15PlotHandleKey(el15_plot_ctrl_t *psPlot, el15_hist_t *psLiveHist,
                                   el15_plot_key_e eKey, uint8_t u8StepCols)
{
    if (!psPlot || !psLiveHist) {
        return el15PLOT_ACT_NONE;
    }
    // Keep live window synced if changed externally (e.g. SCPI DISP:PLOT:WIND)
    if (!psPlot->sView.bPaused) {
        (void)bGraphViewSetWindow_ms(&psPlot->sView, (uint32_t)eEl15HistGetWindow(psLiveHist) * 1000U);
    }
    bool bExit = bGraphViewHandleKey(&psPlot->sView, &psLiveHist->sRing, (graph_key_e)eKey, u8StepCols);
    uint32_t u32Win_s = u32GraphViewWin_ms(&psPlot->sView) / 1000U;
    (void)xEl15HistSetWindow(psLiveHist, u32Win_s);
    if (psPlot->psFreeze) {
        (void)xEl15HistSetWindow(psPlot->psFreeze, u32Win_s);
    }
    vSyncMirrors(psPlot);
    return bExit ? el15PLOT_ACT_EXIT_SCREEN : el15PLOT_ACT_NONE;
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
    if (!psOut) {
        return;
    }
    memset(psOut, 0, sizeof(*psOut));
    if (!psPlot || !psPlot->bPaused || !psLiveHist) {
        return;
    }
    graph_col_t sCol;
    vGraphViewQueryCursor(&psPlot->sView, &psLiveHist->sRing, &sCol);
    psOut->bValid        = sCol.bValid;
    psOut->bIsTier2      = sCol.bIsTier2;
    psOut->i32VMin_100uV = sCol.asCh[0].i32Min;
    psOut->i32VMax_100uV = sCol.asCh[0].i32Max;
    psOut->i32VAvg_100uV = sCol.asCh[0].i32Avg;
    psOut->i32IMin_100uA = sCol.asCh[1].i32Min;
    psOut->i32IMax_100uA = sCol.asCh[1].i32Max;
    psOut->i32IAvg_100uA = sCol.asCh[1].i32Avg;
}
