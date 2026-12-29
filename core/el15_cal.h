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
#define el15CAL_OEM_SEC502_ADDR 0x080FB000UL
#define el15CAL_OEM_SEC502_LEN  2048UL
#define el15CAL_OEM_SEC511_ADDR 0x080FF800UL
#define el15CAL_OEM_SEC511_LEN  2048UL

// Verified OEM unit identity record (Sector 511 0x080FF800, Key 0xF0 / 0x00, 21 B)
typedef struct {
    uint8_t u8HwRev10;     // Hardware revision x10 (0x14=20 -> HW 2.0, 0x0A=10 -> HW 1.0)
    char    acSerial[16];  // 12-char factory ASCII serial number
    bool    bValid;
} el15_unit_id_t;

// Verified P1 HARD-OFF dual-DAC code (v2_seg1:0x080098C8): DAC1=0, DAC2=4095 (inverting vernier)
#define el15DAC_HARD_OFF        0x0FFF0000UL
#define el15DAC_BANK2_THRESH_A  1.2f

typedef struct {
    float fX[3]; // Raw 24-bit ADC counts at 3 factory calibration points
    float fY[3]; // Engineering units (V or A) at 3 factory calibration points
    float fB0;   // Segment 0 intercept (x < x1)
    float fM0;   // Segment 0 slope
    float fB1;   // Segment 1 intercept (x >= x1)
    float fM1;   // Segment 1 slope
    bool  bValid;
} el15_cal_curve_t;

// Verified 13-float OEM DAC calibration record (Sector 502 0x080FB000, Key 9, 52 B)
typedef struct {
    float fFineGain;   // [0]  DAC2 inverting vernier gain (~-18.9 counts per DAC1 count)
    float fCc1Low_A;   // [1]  Single-bank CC low cal point (@ DAC1=330)
    float fCc1High_A;  // [2]  Single-bank CC high cal point (@ DAC1=3360)
    float fCc1Slope;   // [3]  Single-bank CC slope (counts/A)
    float fCc2Low_A;   // [4]  Dual-bank CC low cal point (@ DAC1=330)
    float fCc2High_A;  // [5]  Dual-bank CC high cal point (@ DAC1=3360)
    float fCc2Slope;   // [6]  Dual-bank CC slope (counts/A)
    float fCv2wLow_V;  // [7]  2-Wire CV low cal point (@ DAC1=330)
    float fCv2wHigh_V; // [8]  2-Wire CV high cal point (@ DAC1=3360)
    float fCv2wSlope;  // [9]  2-Wire CV slope (counts/V)
    float fCv4wLow_V;  // [10] 4-Wire CV low cal point (@ DAC1=330)
    float fCv4wHigh_V; // [11] 4-Wire CV high cal point (@ DAC1=3360)
    float fCv4wSlope;  // [12] 4-Wire CV slope (counts/V)
    bool  bValid;
} el15_dac_cal_t;

typedef struct {
    el15_cal_curve_t sV2Wire; // Key 1: AIN1 local 2-wire voltage (V)
    el15_cal_curve_t sV4Wire; // Key 3: AIN1 remote 4-wire voltage (V)
    el15_cal_curve_t sIBank1; // Key 5: AIN2 MOSFET bank 1 current (A)
    el15_cal_curve_t sIBank2; // Key 6: AIN3 MOSFET bank 2 current (A)
    el15_dac_cal_t   sDac;    // Sector 502 Key 9: composite coarse/vernier DAC curves
    bool             bLoadedFromOem;
    bool             bDacLoadedFromOem;
} el15_cal_t;

// Loads nominal fallback curves (safe if OEM sector 501/502 is blank or on host).
void     vEl15CalInitDefaults(el15_cal_t *psCal);

// Parses read-only 2 KiB OEM NV sector 501 buffer (0x080FA800) into psCal.
bool     bEl15CalLoadOemSector(el15_cal_t *psCal, const uint8_t *pu8Sec501, size_t xLen);

// Parses read-only 2 KiB OEM NV sector 502 buffer (0x080FB000, Key 9, 52 B) into psCal->sDac.
bool     bEl15CalLoadOemDacSector(el15_cal_t *psCal, const uint8_t *pu8Sec502, size_t xLen);

// Parses read-only 2 KiB OEM NV sector 511 buffer (0x080FF800) for HW revision & serial number.
bool     bEl15CalLoadOemUnitId(el15_unit_id_t *psId, const uint8_t *pu8Sec511, size_t xLen);

// Evaluates 2-segment piecewise-linear ADC curve (matches v2_seg1:0x08002CDC).
float    fEl15CalEval(const el15_cal_curve_t *psCurve, float fRaw);

// Computes packed dual-DAC code (DAC1 | DAC2<<16) for CC or CV (v2_seg1:0x08003754..0x0800392A).
uint32_t u32El15CalCcDacForBank(const el15_cal_t *psCal, float fCurr_A, bool bBank2);
uint32_t u32El15CalCcDac(const el15_cal_t *psCal, float fCurr_A, bool *pbBank2);
uint32_t u32El15CalCvDac(const el15_cal_t *psCal, float fVolt_V, bool bSense4W);

// Applies closed-loop fine vernier DAC2 trim (v2_seg1:0x080098F4, 0x0800998C).
// Returns true if *pu16NextFine stays within [300..3900], false if both DACs must be re-centered.
bool     bEl15CalTrimFine(uint16_t u16CurFine, float fErr, float fSlope, float fFineGain,
                          uint16_t *pu16NextFine);

// Re-centers DAC1 & DAC2 around DAC2=2000 while preserving accumulated closed-loop trim.
uint32_t u32El15CalRecenterDac(uint32_t u32CurDual, float fErr, float fSlope, float fFineGain);

#ifdef __cplusplus
}
#endif

#endif // EL15_CAL_H
