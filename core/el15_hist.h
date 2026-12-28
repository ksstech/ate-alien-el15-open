// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_hist.h — 2-tier non-clearing 5/15/30/60/300 s history ring (60 KiB static .bss)
#ifndef EL15_HIST_H
#define EL15_HIST_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15HIST_T1_HZ      200U
#define el15HIST_T1_CAP     3000U // 15 s @ 200 Hz (24,000 B)
#define el15HIST_T2_DECIM   20U   // 20 T1 samples -> 1 T2 bucket (10 Hz)
#define el15HIST_T2_CAP     3000U // 300 s @ 10 Hz (36,000 B)

typedef enum {
    el15WIN_5S   = 5,
    el15WIN_15S  = 15,
    el15WIN_30S  = 30,
    el15WIN_60S  = 60,
    el15WIN_300S = 300,
} el15_hist_win_e;

typedef struct {
    int32_t i32Volt_100uV; // 0.1 mV LSB (e.g. 120000 = 12.0000 V)
    int32_t i32Curr_100uA; // 0.1 mA LSB (e.g. 20000  = 2.0000 A)
} el15_hist_t1_t;

typedef struct {
    uint16_t u16VMin_mV;
    uint16_t u16VMax_mV;
    uint16_t u16VAvg_mV;
    uint16_t u16IMin_mA;
    uint16_t u16IMax_mA;
    uint16_t u16IAvg_mA;
} el15_hist_t2_t;

typedef struct {
    int32_t i32VMin_100uV;
    int32_t i32VMax_100uV;
    int32_t i32VAvg_100uV;
    int32_t i32IMin_100uA;
    int32_t i32IMax_100uA;
    int32_t i32IAvg_100uA;
    bool    bValid;
    bool    bIsTier2; // true when sourced from Tier 2 (10 Hz min/max/avg envelope)
} el15_hist_col_t;

typedef struct {
    el15_hist_t1_t  asT1[el15HIST_T1_CAP];
    el15_hist_t2_t  asT2[el15HIST_T2_CAP];
    uint32_t        u32T1Head;
    uint32_t        u32T1Count;
    uint32_t        u32T2Head;
    uint32_t        u32T2Count;
    // Active decimation accumulator (20 T1 samples -> 1 T2 bucket)
    uint32_t        u32AccCount;
    int32_t         i32AccVSum;
    int32_t         i32AccISum;
    int32_t         i32AccVMin;
    int32_t         i32AccVMax;
    int32_t         i32AccIMin;
    int32_t         i32AccIMax;
    el15_hist_win_e eWindow_s;
} el15_hist_t;

void            vEl15HistInit(el15_hist_t *psH);
void            vEl15HistPush(el15_hist_t *psH, int32_t i32Volt_100uV, int32_t i32Curr_100uA);
// Changes active display window without clearing Tier 1 or Tier 2 buffers
int             xEl15HistSetWindow(el15_hist_t *psH, uint32_t u32Win_s);
el15_hist_win_e eEl15HistGetWindow(const el15_hist_t *psH);
// Query min/max/avg envelope for display column u16Col in [0, u16Cols) (0 = oldest, u16Cols-1 = newest)
void            vEl15HistQueryCol(const el15_hist_t *psH, uint16_t u16Col, uint16_t u16Cols, el15_hist_col_t *psOut);
// Returns oldest recorded sample age in ms across Tier 1 & Tier 2 (max 300,000 ms).
uint32_t        u32El15HistMaxAge_ms(const el15_hist_t *psH);
// Query column within arbitrary panned viewport [u32RightAge_ms .. u32RightAge_ms + u32Win_ms].
// Uses Tier 1 (200 Hz) if entire viewport fits inside Tier 1, else Tier 2 (10 Hz min/max/avg).
void            vEl15HistQuerySpanCol(const el15_hist_t *psH, uint32_t u32RightAge_ms,
                                      uint32_t u32Win_ms, uint16_t u16Col, uint16_t u16Cols,
                                      el15_hist_col_t *psOut);
// Oldest-first indexed sample readouts (u32OldestIdx == 0 is oldest recorded sample).
bool            bEl15HistReadT1(const el15_hist_t *psH, uint32_t u32OldestIdx, el15_hist_t1_t *psOut);
bool            bEl15HistReadT2(const el15_hist_t *psH, uint32_t u32OldestIdx, el15_hist_t2_t *psOut);

#ifdef __cplusplus
}
#endif

#endif // EL15_HIST_H
