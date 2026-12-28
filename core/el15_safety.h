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
#define EL15_HW_VOLT_MIN    0.1
#define EL15_HW_VOLT_MAX    62.0
#define EL15_HW_CURR_MIN    0.0
#define EL15_HW_CURR_MAX    12.5
#define EL15_HW_POW_MAX     153.0
#define EL15_HW_TEMP_MIN    50.0
#define EL15_HW_TEMP_MAX    90.0

typedef struct {
    double ovp_v;       // 0.5 .. 62.0 V
    double ocp_a;       // 0.1 .. 12.5 A
    double opp_w;       // 0.5 .. 153.0 W
    double otp_c;       // 50.0 .. 90.0 C
    double uvp_v;       // 0.0 .. 60.0 V (0 = disabled while load on)
    bool   uvp_enabled;
} el15_safety_cfg_t;

typedef struct {
    el15_safety_cfg_t cfg;
    volatile uint16_t latched_faults;
    volatile uint16_t active_faults;
    volatile uint16_t injected_faults; // D-08: Tracks DIAG:FAUL simulated bits separately
    uint32_t          last_ctrl_hb_ms;
    uint32_t          last_samp_hb_ms;
    uint32_t          hb_timeout_ms;
    void (*gate_off_cb)(void); // Immediate hardware cutoff (ISR-safe)
} el15_safety_t;

void     el15_safety_init(el15_safety_t *s, void (*gate_off_cb)(void));
void     el15_safety_set_defaults(el15_safety_cfg_t *cfg);
uint16_t el15_safety_check(el15_safety_t *s,
                           double v, double i, double temp_c,
                           bool load_on, uint16_t hw_fault_flags);
bool     el15_safety_is_tripped(const el15_safety_t *s);
uint16_t el15_safety_faults(const el15_safety_t *s);
void     el15_safety_clear(el15_safety_t *s);
void     el15_safety_inject(el15_safety_t *s, uint16_t fault_mask);
void     el15_safety_clear_injected(el15_safety_t *s);

// Health-gated hardware watchdog helpers
void     el15_safety_hb_ctrl(el15_safety_t *s, uint32_t now_ms);
void     el15_safety_hb_samp(el15_safety_t *s, uint32_t now_ms);
bool     el15_safety_can_kick_wdt(const el15_safety_t *s, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif // EL15_SAFETY_H
