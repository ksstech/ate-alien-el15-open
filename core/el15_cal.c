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
    // Nominal HW 2.0 LTD2220 fallback curves (overridden by unit's own sector 501 at boot)
    vSetPoints(&psCal->sV2Wire, 323300.0f, 925200.0f, 6460000.0f, 0.100f, 5.000f, 50.000f);
    vSetPoints(&psCal->sV4Wire, 323700.0f, 931400.0f, 6521500.0f, 0.100f, 5.000f, 50.000f);
    vSetPoints(&psCal->sIBank1, 487500.0f, 1074000.0f, 7072800.0f, 0.129f, 0.586f, 5.257f);
    vSetPoints(&psCal->sIBank2, 487800.0f, 1074400.0f, 7073200.0f, 0.129f, 0.586f, 5.257f);
    psCal->bLoadedFromOem = false;
}

static bool bReadOemKey24(const uint8_t *pu8Sec, size_t xLen, uint8_t u8Key, el15_cal_curve_t *psOut)
{
    if (!pu8Sec || xLen < 64U || pu8Sec[0] != 0xAAU || pu8Sec[1] != 0xAAU) {
        return false;
    }
    // Exact Artery NV format verified in v2_seg1:0x08006B0E..0x08006B5C:
    // Byte pairs [key, val] starting at offset 2; contiguous run of u8Key bytes = 24 B (6 floats)
    uint8_t au8Raw[24];
    size_t  xGot = 0U;
    size_t  xOff = 2U;
    while (xOff + 1U < xLen) {
        uint8_t k = pu8Sec[xOff];
        uint8_t v = pu8Sec[xOff + 1U];
        if (k == 0xFFU && v == 0xFFU) break;
        if (k == u8Key) {
            if (xGot < sizeof(au8Raw)) {
                au8Raw[xGot++] = v;
            }
        } else if (xGot > 0U) {
            break;
        }
        xOff += 2U;
    }
    if (xGot != 24U) return false;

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
    vEl15CalInitDefaults(psCal);
    bool b1 = bReadOemKey24(pu8Sec501, xLen, 1U, &psCal->sV2Wire);
    bool b3 = bReadOemKey24(pu8Sec501, xLen, 3U, &psCal->sV4Wire);
    bool b5 = bReadOemKey24(pu8Sec501, xLen, 5U, &psCal->sIBank1);
    bool b6 = bReadOemKey24(pu8Sec501, xLen, 6U, &psCal->sIBank2);
    psCal->bLoadedFromOem = (b1 && b3 && b5 && b6);
    return psCal->bLoadedFromOem;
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
