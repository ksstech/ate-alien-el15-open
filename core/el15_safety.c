// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_safety.c — P1 hard-limit safety supervisor
#include "el15_safety.h"

#include <math.h>
#include <string.h>

void vEl15SafetySetDefaults(el15_safety_cfg_t *psCfg)
{
    if (!psCfg) {
        return;
    }
    psCfg->fOvp_V      = 62.0f;
    psCfg->fOcp_A      = 12.5f;
    psCfg->fOpp_W      = 153.0f;
    psCfg->fOtp_degC   = 85.0f;
    psCfg->fUvp_V      = 0.0f;
    psCfg->bUvpEnabled = false;
}

void vEl15SafetyInit(el15_safety_t *psSafety, void (*pfGateOff)(void))
{
    if (!psSafety) {
        return;
    }
    memset(psSafety, 0, sizeof(*psSafety));
    vEl15SafetySetDefaults(&psSafety->sCfg);
    psSafety->u32HbTimeout_ms = 250U;
    psSafety->pfGateOff       = pfGateOff;
    // P1: Force power stage OFF immediately on init
    if (psSafety->pfGateOff) {
        psSafety->pfGateOff();
    }
}

uint16_t u16El15SafetyCheck(el15_safety_t *psSafety,
                            float fVolt_V, float fCurr_A, float fTemp_degC,
                            bool bLoadOn, uint16_t u16HwFaultFlags)
{
    if (!psSafety) {
        return 0U;
    }
    uint16_t u16Flt = u16HwFaultFlags;

    if (!isfinite(fVolt_V) || !isfinite(fCurr_A) || !isfinite(fTemp_degC)) {
        u16Flt |= EL15_FLT_EXT_IC;
    } else {
        float fPow_W = fabsf(fVolt_V * fCurr_A);
        if (fVolt_V < -0.2f) {
            u16Flt |= EL15_FLT_REV;
        }
        if (fVolt_V > psSafety->sCfg.fOvp_V) {
            u16Flt |= EL15_FLT_OVP;
        }
        if (fCurr_A > psSafety->sCfg.fOcp_A) {
            u16Flt |= EL15_FLT_OCP;
        }
        if (fPow_W > psSafety->sCfg.fOpp_W) {
            u16Flt |= EL15_FLT_OPP;
        }
        // A-02: Check out-of-range NTC fault independently of OTP threshold
        if (fTemp_degC < -30.0f || fTemp_degC > 150.0f) {
            u16Flt |= EL15_FLT_NTC;
        } else if (fTemp_degC > psSafety->sCfg.fOtp_degC) {
            u16Flt |= EL15_FLT_OTP;
        }
        if (bLoadOn && psSafety->sCfg.bUvpEnabled && fVolt_V < psSafety->sCfg.fUvp_V) {
            u16Flt |= EL15_FLT_UVP;
        }
    }

    psSafety->u16ActiveFaults = (uint16_t)(u16Flt | psSafety->u16InjectedFaults);
    if (psSafety->u16ActiveFaults != EL15_FLT_NONE) {
        psSafety->u16LatchedFaults |= psSafety->u16ActiveFaults;
        if (psSafety->pfGateOff) {
            psSafety->pfGateOff();
        }
    }
    return u16Flt;
}

bool bEl15SafetyIsTripped(const el15_safety_t *psSafety)
{
    return psSafety ? (psSafety->u16LatchedFaults != EL15_FLT_NONE) : true;
}

uint16_t u16El15SafetyFaults(const el15_safety_t *psSafety)
{
    return psSafety ? psSafety->u16LatchedFaults : 0xFFFFU;
}

void vEl15SafetyClear(el15_safety_t *psSafety)
{
    if (!psSafety) {
        return;
    }
    // Only clear faults that are no longer actively asserted
    psSafety->u16LatchedFaults = psSafety->u16ActiveFaults;
}

void vEl15SafetyInject(el15_safety_t *psSafety, uint16_t u16FaultMask)
{
    if (!psSafety) {
        return;
    }
    psSafety->u16InjectedFaults |= u16FaultMask;
    psSafety->u16ActiveFaults   |= u16FaultMask;
    psSafety->u16LatchedFaults  |= u16FaultMask;
    if (u16FaultMask != EL15_FLT_NONE && psSafety->pfGateOff) {
        psSafety->pfGateOff();
    }
}

void vEl15SafetyClearInjected(el15_safety_t *psSafety)
{
    if (!psSafety) {
        return;
    }
    uint16_t u16Inj = psSafety->u16InjectedFaults;
    psSafety->u16InjectedFaults = EL15_FLT_NONE;
    psSafety->u16ActiveFaults  &= (uint16_t)(~u16Inj);
    vEl15SafetyClear(psSafety);
}

void vEl15SafetyHbCtrl(el15_safety_t *psSafety, uint32_t u32Now_ms)
{
    if (psSafety) {
        psSafety->u32LastCtrlHb_ms = u32Now_ms;
    }
}

void vEl15SafetyHbSamp(el15_safety_t *psSafety, uint32_t u32Now_ms)
{
    if (psSafety) {
        psSafety->u32LastSampHb_ms = u32Now_ms;
    }
}

bool bEl15SafetyCanKickWdt(const el15_safety_t *psSafety, uint32_t u32Now_ms)
{
    if (!psSafety) {
        return false;
    }
    uint32_t u32DtCtrl_ms = u32Now_ms - psSafety->u32LastCtrlHb_ms;
    uint32_t u32DtSamp_ms = u32Now_ms - psSafety->u32LastSampHb_ms;
    return (u32DtCtrl_ms <= psSafety->u32HbTimeout_ms) &&
           (u32DtSamp_ms <= psSafety->u32HbTimeout_ms);
}
