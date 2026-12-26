// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_cal.h — Read-only factory calibration loader & piecewise-linear evaluator
// Verified against v2_seg1.bin (0x08002B38, 0x08002CDC, 0x080036C8, 0x08006B0E)
// and live Stage 0 backup sector 501 (0x080FA800). Strictly READ-ONLY on OEM NV.
#ifndef EL15_CAL_H
#define EL15_CAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15CAL_OEM_SEC501_ADDR 0x080FA800UL
#define el15CAL_OEM_SEC501_LEN  2048UL

typedef struct {
    float fX[3]; // Raw 24-bit ADC counts at 3 factory calibration points
    float fY[3]; // Engineering units (V or A) at 3 factory calibration points
    float fB0;   // Segment 0 intercept (x < x1)
    float fM0;   // Segment 0 slope
    float fB1;   // Segment 1 intercept (x >= x1)
    float fM1;   // Segment 1 slope
    bool  bValid;
} el15_cal_curve_t;

typedef struct {
    el15_cal_curve_t sV2Wire; // Key 1: AIN1 local 2-wire voltage (V)
    el15_cal_curve_t sV4Wire; // Key 3: AIN1 remote 4-wire voltage (V)
    el15_cal_curve_t sIBank1; // Key 5: AIN2 MOSFET bank 1 current (A)
    el15_cal_curve_t sIBank2; // Key 6: AIN3 MOSFET bank 2 current (A)
    bool             bLoadedFromOem;
} el15_cal_t;

// Loads nominal fallback curves (safe if OEM sector 501 is blank or on host).
void  vEl15CalInitDefaults(el15_cal_t *psCal);

// Parses read-only 2 KiB OEM NV sector 501 buffer (0x080FA800) into psCal.
// Returns true if all 4 factory calibration curves (keys 1, 3, 5, 6) are valid.
bool  bEl15CalLoadOemSector(el15_cal_t *psCal, const uint8_t *pu8Sec501, size_t xLen);

// Evaluates 2-segment piecewise-linear curve (matches v2_seg1:0x08002CDC).
float fEl15CalEval(const el15_cal_curve_t *psCurve, float fRaw);

#ifdef __cplusplus
}
#endif

#endif // EL15_CAL_H
