// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_cal.c — Read-only factory calibration loader & piecewise-linear evaluator
#include "el15_cal.h"

#include <math.h>
#include <string.h>

static bool bCurvePrecompute(el15_cal_curve_t *psC)
{
    if (!psC) return false;
    for (int i = 0; i < 3; i++) {
        if (!isfinite(psC->fX[i]) || !isfinite(psC->fY[i])) return false;
    }
    float fDx0 = psC->fX[1] - psC->fX[0];
    float fDx1 = psC->fX[2] - psC->fX[1];
    if ((fDx0 > -1.0f && fDx0 < 1.0f) || (fDx1 > -1.0f && fDx1 < 1.0f)) {
        psC->bValid = false;
        return false;
    }
    // Exact piecewise-linear coefficients matching v2_seg1:0x080036C8
    psC->fM0    = (psC->fY[1] - psC->fY[0]) / fDx0;
    psC->fB0    = psC->fY[0] - psC->fM0 * psC->fX[0];
    psC->fM1    = (psC->fY[2] - psC->fY[1]) / fDx1;
    psC->fB1    = psC->fY[1] - psC->fM1 * psC->fX[1];
    psC->bValid = true;
    return true;
}

static void vSetPoints(el15_cal_curve_t *psC,
                       float x0, float x1, float x2,
                       float y0, float y1, float y2)
{
    psC->fX[0] = x0; psC->fX[1] = x1; psC->fX[2] = x2;
    psC->fY[0] = y0; psC->fY[1] = y1; psC->fY[2] = y2;
    (void)bCurvePrecompute(psC);
}

void vEl15CalInitDefaults(el15_cal_t *psCal)
{
    if (!psCal) return;
    memset(psCal, 0, sizeof(*psCal));
    // Nominal HW 2.0 LTD2220 fallback curves (overridden by unit's own sector 501/502 at boot)
    vSetPoints(&psCal->sV2Wire, 323300.0f, 925200.0f, 6460000.0f, 0.100f, 5.000f, 50.000f);
    vSetPoints(&psCal->sV4Wire, 323700.0f, 931400.0f, 6521500.0f, 0.100f, 5.000f, 50.000f);
    vSetPoints(&psCal->sIBank1, 487500.0f, 1074000.0f, 7072800.0f, 0.129f, 0.586f, 5.257f);
    vSetPoints(&psCal->sIBank2, 487800.0f, 1074400.0f, 7073200.0f, 0.129f, 0.586f, 5.257f);
    psCal->sDac.fFineGain   = -18.9f;
    psCal->sDac.fCc1Low_A   = 0.129f;
    psCal->sDac.fCc1High_A  = 5.257f;
    psCal->sDac.fCc1Slope   = 590.9f;
    psCal->sDac.fCc2Low_A   = 0.258f;
    psCal->sDac.fCc2High_A  = 10.515f;
    psCal->sDac.fCc2Slope   = 295.4f;
    psCal->sDac.fCv2wLow_V  = 1.439f;
    psCal->sDac.fCv2wHigh_V = 54.988f;
    psCal->sDac.fCv2wSlope  = 56.58f;
    psCal->sDac.fCv4wLow_V  = 1.423f;
    psCal->sDac.fCv4wHigh_V = 54.443f;
    psCal->sDac.fCv4wSlope  = 57.15f;
    psCal->sDac.bValid      = true;
    psCal->bLoadedFromOem    = false;
    psCal->bDacLoadedFromOem = false;
}

static bool bReadOemKeyBytes(const uint8_t *pu8Sec, size_t xLen, uint8_t u8Key,
                             uint8_t *pu8Out, size_t xWant)
{
    uint8_t au8Tmp[64];
    if (!pu8Sec || !pu8Out || xWant == 0U || xWant > sizeof(au8Tmp) ||
        xLen < 4U + xWant * 2U || pu8Sec[0] != 0xAAU || pu8Sec[1] != 0xAAU) {
        return false;
    }
    bool bFound = false;
    size_t xGot = 0U;
    size_t xOff = 2U;
    // Scan full TLV stream to 0xFFFF and keep the LAST complete record for u8Key
    while (xOff + 1U < xLen) {
        uint8_t k = pu8Sec[xOff];
        uint8_t v = pu8Sec[xOff + 1U];
        if (k == 0xFFU && v == 0xFFU) break;
        if (k == u8Key) {
            au8Tmp[xGot++] = v;
            if (xGot == xWant) {
                memcpy(pu8Out, au8Tmp, xWant);
                bFound = true;
                xGot = 0U;
            }
        } else {
            xGot = 0U;
        }
        xOff += 2U;
    }
    return bFound;
}

static bool bReadOemKey24(const uint8_t *pu8Sec, size_t xLen, uint8_t u8Key, el15_cal_curve_t *psOut)
{
    uint8_t au8Raw[24];
    if (!bReadOemKeyBytes(pu8Sec, xLen, u8Key, au8Raw, sizeof(au8Raw))) {
        return false;
    }
    el15_cal_curve_t sTmp;
    memset(&sTmp, 0, sizeof(sTmp));
    memcpy(sTmp.fX, au8Raw + 0U,  12U);
    memcpy(sTmp.fY, au8Raw + 12U, 12U);
    if (!bCurvePrecompute(&sTmp)) return false;
    *psOut = sTmp;
    return true;
}

bool bEl15CalLoadOemSector(el15_cal_t *psCal, const uint8_t *pu8Sec501, size_t xLen)
{
    if (!psCal) return false;
    bool bKeepDac = psCal->bDacLoadedFromOem;
    el15_dac_cal_t sSavedDac = psCal->sDac;
    vEl15CalInitDefaults(psCal);
    if (bKeepDac) {
        psCal->sDac = sSavedDac;
        psCal->bDacLoadedFromOem = true;
    }
    bool b1 = bReadOemKey24(pu8Sec501, xLen, 1U, &psCal->sV2Wire);
    bool b3 = bReadOemKey24(pu8Sec501, xLen, 3U, &psCal->sV4Wire);
    bool b5 = bReadOemKey24(pu8Sec501, xLen, 5U, &psCal->sIBank1);
    bool b6 = bReadOemKey24(pu8Sec501, xLen, 6U, &psCal->sIBank2);
    psCal->bLoadedFromOem = (b1 && b3 && b5 && b6);
    return psCal->bLoadedFromOem;
}

bool bEl15CalLoadOemDacSector(el15_cal_t *psCal, const uint8_t *pu8Sec502, size_t xLen)
{
    if (!psCal) return false;
    uint8_t au8Raw[52];
    if (!bReadOemKeyBytes(pu8Sec502, xLen, 9U, au8Raw, sizeof(au8Raw))) {
        psCal->bDacLoadedFromOem = false;
        return false;
    }
    float af[13];
    memcpy(af, au8Raw, sizeof(af));
    for (int i = 0; i < 13; i++) {
        if (!isfinite(af[i])) {
            psCal->bDacLoadedFromOem = false;
            return false;
        }
    }
    // Sanity bounds: inverting vernier gain negative, slopes positive
    if (af[0] > -1.0f || af[0] < -200.0f ||
        af[3] < 10.0f || af[6] < 10.0f || af[9] < 5.0f || af[12] < 5.0f) {
        psCal->bDacLoadedFromOem = false;
        return false;
    }
    psCal->sDac.fFineGain   = af[0];
    psCal->sDac.fCc1Low_A   = af[1];
    psCal->sDac.fCc1High_A  = af[2];
    psCal->sDac.fCc1Slope   = af[3];
    psCal->sDac.fCc2Low_A   = af[4];
    psCal->sDac.fCc2High_A  = af[5];
    psCal->sDac.fCc2Slope   = af[6];
    psCal->sDac.fCv2wLow_V  = af[7];
    psCal->sDac.fCv2wHigh_V = af[8];
    psCal->sDac.fCv2wSlope  = af[9];
    psCal->sDac.fCv4wLow_V  = af[10];
    psCal->sDac.fCv4wHigh_V = af[11];
    psCal->sDac.fCv4wSlope  = af[12];
    psCal->sDac.bValid      = true;
    psCal->bDacLoadedFromOem = true;
    return true;
}

bool bEl15CalLoadOemUnitId(el15_unit_id_t *psId, const uint8_t *pu8Sec511, size_t xLen)
{
    if (!psId) return false;
    memset(psId, 0, sizeof(*psId));
    uint8_t au8Raw[21];
    // Factory identity is stored under key 0xF0 (21 B) and/or key 0x00 (>= 21 B) in sector 511
    bool bGot = bReadOemKeyBytes(pu8Sec511, xLen, 0xF0U, au8Raw, sizeof(au8Raw));
    if (!bGot) {
        bGot = bReadOemKeyBytes(pu8Sec511, xLen, 0x00U, au8Raw, sizeof(au8Raw));
    }
    if (!bGot || au8Raw[0] != 0x07U || au8Raw[1] != 0x03U) {
        return false;
    }
    psId->u8HwRev10 = au8Raw[2];
    size_t xSerLen = 0U;
    for (size_t i = 0U; i < 12U; i++) {
        uint8_t ch = au8Raw[6U + i];
        if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
            psId->acSerial[xSerLen++] = (char)ch;
        } else {
            break;
        }
    }
    psId->acSerial[xSerLen] = '\0';
    if (xSerLen < 6U || psId->u8HwRev10 < 10U || psId->u8HwRev10 > 99U) {
        return false;
    }
    psId->bValid = true;
    return true;
}

float fEl15CalEval(const el15_cal_curve_t *psCurve, float fRaw)
{
    if (!psCurve || !psCurve->bValid) return 0.0f;
    // Matches v2_seg1:0x08002CDC: x < x1 -> segment 0, x >= x1 -> segment 1
    if (fRaw < psCurve->fX[1]) {
        return psCurve->fB0 + psCurve->fM0 * fRaw;
    }
    return psCurve->fB1 + psCurve->fM1 * fRaw;
}

static uint32_t u32PackCompositeDac(float fTarget, float fLow, float fSlope, float fFineGain)
{
    // Exact composite coarse+fine formula verified in v2_seg1:0x08003754..0x0800392A
    float fCoarse = 330.0f + (fTarget - fLow) * fSlope;
    int32_t i32C  = (fCoarse < 0.0f) ? 0 : (int32_t)fCoarse;
    if (i32C > 4000) i32C = 4000;
    else if (i32C < 200) i32C = 200;

    float fFine   = 2000.0f + (fCoarse - (float)i32C) * fFineGain;
    int32_t i32F  = (fFine < 0.0f) ? 0 : (int32_t)fFine;
    if (i32F > 4000) i32F = 4000;
    else if (i32F < 200) i32F = 200;

    return ((uint32_t)i32C & 0x0FFFUL) | (((uint32_t)i32F & 0x0FFFUL) << 16);
}

uint32_t u32El15CalCcDacForBank(const el15_cal_t *psCal, float fCurr_A, bool bBank2)
{
    if (!psCal || !psCal->sDac.bValid || !isfinite(fCurr_A) || fCurr_A <= 0.0f) {
        return el15DAC_HARD_OFF;
    }
    if (fCurr_A > 12.0f) fCurr_A = 12.0f;
    if (bBank2) {
        return u32PackCompositeDac(fCurr_A, psCal->sDac.fCc2Low_A, psCal->sDac.fCc2Slope, psCal->sDac.fFineGain);
    }
    return u32PackCompositeDac(fCurr_A, psCal->sDac.fCc1Low_A, psCal->sDac.fCc1Slope, psCal->sDac.fFineGain);
}

uint32_t u32El15CalCcDac(const el15_cal_t *psCal, float fCurr_A, bool *pbBank2)
{
    bool bBank2 = (isfinite(fCurr_A) && fCurr_A > el15DAC_BANK2_THRESH_A);
    if (pbBank2) *pbBank2 = bBank2;
    return u32El15CalCcDacForBank(psCal, fCurr_A, bBank2);
}

uint32_t u32El15CalCvDac(const el15_cal_t *psCal, float fVolt_V, bool bSense4W)
{
    if (!psCal || !psCal->sDac.bValid || !isfinite(fVolt_V)) {
        return el15DAC_HARD_OFF;
    }
    if (fVolt_V < 0.1f)  fVolt_V = 0.1f;
    if (fVolt_V > 60.0f) fVolt_V = 60.0f;
    if (bSense4W) {
        return u32PackCompositeDac(fVolt_V, psCal->sDac.fCv4wLow_V, psCal->sDac.fCv4wSlope, psCal->sDac.fFineGain);
    }
    return u32PackCompositeDac(fVolt_V, psCal->sDac.fCv2wLow_V, psCal->sDac.fCv2wSlope, psCal->sDac.fFineGain);
}

bool bEl15CalTrimFine(uint16_t u16CurFine, float fErr, float fSlope, float fFineGain,
                      uint16_t *pu16NextFine)
{
    if (!pu16NextFine || !isfinite(fErr)) return false;
    // Exact vernier delta logic verified in v2_seg1:0x080098F4..0x08009A06
    float fDelta = fErr * fSlope * fFineGain;
    int32_t i32Step;
    if (fDelta > 0.0f && fDelta < 1.0f)       i32Step = 1;
    else if (fDelta < 0.0f && fDelta > -1.0f) i32Step = -1;
    else                                      i32Step = (int32_t)fDelta;

    int32_t i32Next = (int32_t)u16CurFine + i32Step;
    if (i32Next < 300 || i32Next > 3900) {
        return false; // Near vernier rail: caller must re-center both DAC1 & DAC2
    }
    *pu16NextFine = (uint16_t)i32Next;
    return true;
}

uint32_t u32El15CalRecenterDac(uint32_t u32CurDual, float fErr, float fSlope, float fFineGain)
{
    if (!isfinite(fErr) || !isfinite(fSlope) || !isfinite(fFineGain) ||
        (fFineGain > -1.0f && fFineGain < 1.0f)) {
        return u32CurDual;
    }
    int32_t i32C = (int32_t)(u32CurDual & 0x0FFFUL);
    int32_t i32F = (int32_t)((u32CurDual >> 16) & 0x0FFFUL);
    float fDelta = fErr * fSlope * fFineGain;
    float fTargetF = (float)i32F + fDelta;

    // Preserve equivalent coarse+fine drive while pulling DAC2 back to 2000
    float fEffCoarse = (float)i32C + (fTargetF - 2000.0f) / fFineGain;
    int32_t i32NewC = (fEffCoarse >= 0.0f) ? (int32_t)(fEffCoarse + 0.5f) : (int32_t)(fEffCoarse - 0.5f);
    if (i32NewC > 4000) i32NewC = 4000;
    else if (i32NewC < 200) i32NewC = 200;

    float fNewF = 2000.0f + (fEffCoarse - (float)i32NewC) * fFineGain;
    int32_t i32NewF = (fNewF >= 0.0f) ? (int32_t)(fNewF + 0.5f) : (int32_t)(fNewF - 0.5f);
    if (i32NewF > 4000) i32NewF = 4000;
    else if (i32NewF < 200) i32NewF = 200;

    return ((uint32_t)i32NewC & 0x0FFFUL) | (((uint32_t)i32NewF & 0x0FFFUL) << 16);
}
