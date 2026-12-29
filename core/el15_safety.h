// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_safety.h — P1 hard-limit safety supervisor (platform-independent, zero-heap)
#ifndef EL15_SAFETY_H
#define EL15_SAFETY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Fault bitmask (aligned with SCPI STAT:QUES:COND? where applicable)
enum {
    EL15_FLT_NONE    = 0x0000U,
    EL15_FLT_OVP     = (1U << 0),   // Over-voltage (QUES bit 0)
    EL15_FLT_OCP     = (1U << 1),   // Over-current (QUES bit 1)
    EL15_FLT_OPP     = (1U << 3),   // Over-power   (QUES bit 3)
    EL15_FLT_OTP     = (1U << 4),   // Over-temp    (QUES bit 4)
    EL15_FLT_UVP     = (1U << 9),   // Under-voltage(QUES bit 9)
    EL15_FLT_REV     = (1U << 10),  // Reverse pol. (QUES bit 10)
    EL15_FLT_LEAK    = (1U << 11),  // Leakage      (QUES bit 11)
    EL15_FLT_SUP_UV  = (1U << 12),  // USB 5V supply insufficient
    EL15_FLT_NTC     = (1U << 13),  // NTC open/short
    EL15_FLT_EXT_IC  = (1U << 14),  // LTD2220 / SC1641 / ADC fault
};

// Hardware-rated absolute ceilings (User Manual V1.3)
#define EL15_HW_VOLT_MIN    0.1f
#define EL15_HW_VOLT_MAX    62.0f
#define EL15_HW_CURR_MIN    0.0f
#define EL15_HW_CURR_MAX    12.5f
#define EL15_HW_POW_MAX     153.0f
#define EL15_HW_TEMP_MIN    50.0f
#define EL15_HW_TEMP_MAX    90.0f

typedef struct {
    float fOvp_V;       // 0.5 .. 62.0 V
    float fOcp_A;       // 0.1 .. 12.5 A
    float fOpp_W;       // 0.5 .. 153.0 W
    float fOtp_degC;    // 50.0 .. 90.0 degC
    float fUvp_V;       // 0.0 .. 60.0 V (0 = disabled while load on)
    bool  bUvpEnabled;
} el15_safety_cfg_t;

typedef struct {
    el15_safety_cfg_t sCfg;
    volatile uint16_t u16LatchedFaults;
    volatile uint16_t u16ActiveFaults;
    volatile uint16_t u16InjectedFaults; // D-08: Tracks DIAG:FAUL simulated bits separately
    uint32_t          u32LastCtrlHb_ms;
    uint32_t          u32LastSampHb_ms;
    uint32_t          u32HbTimeout_ms;
    void (*pfGateOff)(void); // Immediate hardware cutoff (ISR-safe)
} el15_safety_t;

void     vEl15SafetyInit(el15_safety_t *psSafety, void (*pfGateOff)(void));
void     vEl15SafetySetDefaults(el15_safety_cfg_t *psCfg);
uint16_t u16El15SafetyCheck(el15_safety_t *psSafety,
                            float fVolt_V, float fCurr_A, float fTemp_degC,
                            bool bLoadOn, uint16_t u16HwFaultFlags);
bool     bEl15SafetyIsTripped(const el15_safety_t *psSafety);
uint16_t u16El15SafetyFaults(const el15_safety_t *psSafety);
void     vEl15SafetyClear(el15_safety_t *psSafety);
void     vEl15SafetyInject(el15_safety_t *psSafety, uint16_t u16FaultMask);
void     vEl15SafetyClearInjected(el15_safety_t *psSafety);

// Health-gated hardware watchdog helpers
void     vEl15SafetyHbCtrl(el15_safety_t *psSafety, uint32_t u32Now_ms);
void     vEl15SafetyHbSamp(el15_safety_t *psSafety, uint32_t u32Now_ms);
bool     bEl15SafetyCanKickWdt(const el15_safety_t *psSafety, uint32_t u32Now_ms);

#ifdef __cplusplus
}
#endif

#endif // EL15_SAFETY_H
