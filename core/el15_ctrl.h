// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ctrl.h — EL15 load control state machine (platform-independent, zero-heap)
#ifndef EL15_CTRL_H
#define EL15_CTRL_H

#include "el15_safety.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EL15_SAV_SLOTS 10U

// Operating ranges (User Manual V1.3)
#define EL15_CURR_MIN  0.0f
#define EL15_CURR_MAX  12.0f
#define EL15_VOLT_MIN  0.1f
#define EL15_VOLT_MAX  60.0f
#define EL15_RES_MIN   0.1f
#define EL15_RES_MAX   7500.0f
#define EL15_POW_MIN       0.0f
#define EL15_POW_MAX       150.0f
#define EL15_TRAN_FREQ_MIN 0.1f
#define EL15_TRAN_FREQ_MAX 500.0f
#define EL15_TRAN_DUTY_MIN 1.0f
#define EL15_TRAN_DUTY_MAX 99.0f
#define EL15_TRAN_PW_MIN   0.001f
#define EL15_TRAN_PW_MAX   10.0f
#define EL15_LIST_MAX_STEPS    16U
#define EL15_LIST_DWELL_MIN_MS 50UL
#define EL15_LIST_DWELL_MAX_MS 86400000UL
#define EL15_LIST_REP_MAX      9999U
#define EL15_TIMER_MAX_S       86400UL

typedef enum {
    EL15_FUNC_CURR = 0, // CC
    EL15_FUNC_VOLT = 1, // CV
    EL15_FUNC_RES  = 2, // CR
    EL15_FUNC_POW  = 3, // CP
} el15_func_e;

typedef enum {
    EL15_OPMODE_FIXED = 0,
    EL15_OPMODE_BATT  = 1,
    EL15_OPMODE_DCR   = 2,
    EL15_OPMODE_TRAN  = 3,
    EL15_OPMODE_LIST  = 4,
} el15_opmode_e;

typedef enum {
    EL15_TRAN_CONT = 0,
    EL15_TRAN_PULS = 1,
    EL15_TRAN_TOGG = 2,
} el15_tran_mode_e;

typedef enum {
    EL15_TRAN_LVL_OFF = 0,
    EL15_TRAN_LVL_A   = 1,
    EL15_TRAN_LVL_B   = 2,
} el15_tran_lvl_e;

typedef struct {
    el15_tran_mode_e mode;
    float            level_a_a;
    float            level_b_a;
    float            freq_hz;
    float            duty_pct;
    float            pwidth_s;
    volatile uint8_t active_lvl; // el15_tran_lvl_e
} el15_tran_cfg_t;

typedef struct {
    el15_func_e func;
    float       level;
    uint32_t    dwell_ms;
} el15_list_step_t;

typedef struct {
    el15_list_step_t steps[EL15_LIST_MAX_STEPS];
    uint8_t          count;
    uint16_t         repeat;      // 0 = infinite, 1..9999 = finite cycles
    uint8_t          active_step; // 0-based active step
    uint16_t         active_cyc;  // 1-based active cycle
    uint32_t         step_rem_ms;
    bool             running;
} el15_list_t;

typedef struct {
    bool          valid;
    el15_func_e   func;
    el15_opmode_e opmode;
    float         curr_a;
    float         volt_v;
    float         res_ohm;
    float         pow_w;
    float         batt_a;
    float         batt_cutoff_v;
    uint32_t      crc32;
} el15_state_slot_t;

typedef struct {
    float    meas_v;
    float    meas_i;
    float    meas_p;
    float    meas_r;
    float    temp_c;
    float    ah;
    float    wh;
    float    elapsed_s;
    float    dcr_ohm;
    uint32_t u32Charge_Ah;        // G-03: Exact integer whole Ah
    uint32_t u32Charge_uAh;       // G-03: Exact integer fractional uAh (0..999,999)
    uint64_t u64ChargeRem_pAs;    // A2/G-02: Sub-uAh remainder (< 3,600,000,000 pAs)
    uint32_t u32Energy_Wh;        // G-03: Exact integer whole Wh
    uint32_t u32Energy_uWh;       // G-03: Exact integer fractional uWh (0..999,999)
    uint64_t u64EnergyRem_100pWs; // A2/G-02: Sub-uWh remainder (< 36,000,000 x 100 pWs)
    uint32_t u32Elapsed_s;        // G-03: Exact integer elapsed seconds
    uint32_t u32Elapsed_us;       // G-03: Exact integer elapsed microseconds (0..999,999)
    float    fIResid_uA;          // G-02: Error-feedback carry (zero quantization bias)
    float    fPResid_100uW;       // G-02: Error-feedback carry (zero quantization bias)
    uint8_t  fan_speed;           // 0..5
} el15_meas_t;

typedef struct {
    el15_safety_t     safety;
    el15_func_e       func;
    el15_opmode_e     opmode;
    bool              load_on;
    bool              load_started_remote; // A-14: Distinguish remote vs local front-panel run
    bool              panel_locked;
    bool              remote_sense; // XT30 4-wire Kelvin
    bool              diag_unlocked; // Volatile SYST:DIAG gate (boot locked!)
    bool              dfu_requested;
    bool              bt_enabled;
    bool              bt_failsafe_off; // A-14: Force Load OFF on remote link drop (P1 default ON)
    bool              ble_name_dirty;  // C-01: Program AT+SBN/AT+SSN and persist
    bool              batt_cutoff_event; // A-23: Set when BATT auto-stops at cutoff V
    bool              timer_done_event;  // C-08: Set when SOURce:TIMer auto-stops
    bool              list_done_event;   // C-08: Set when LIST finite sequence ends
    uint16_t          leak_ms;         // C-03: Consecutive ms of off-state leakage > 50 mA
    char              ble_name[12];
    float             curr_a;
    float             volt_v;
    float             res_ohm;
    float             pow_w;
    float             batt_a;
    float             batt_cutoff_v;
    float             dcr_i1_a;
    float             dcr_i2_a;
    el15_tran_cfg_t   tran;
    uint32_t          timer_dur_ms;    // C-08: 0 = disabled, 1000..86400000 ms
    uint32_t          timer_rem_ms;
    el15_list_t       list;
    uint8_t           buzzer_level; // 0..4
    uint8_t           boot_mode;    // 0=MAIN, 1=CC, 2=CV, 3=CR, 4=CP, 5=BATT, 6=DCR, 7=TRAN, 8=LIST
    uint8_t           hw_rev10;     // Hardware revision x10 (20 = HW 2.0, 10 = HW 1.0)
    char              serial[16];   // Unit factory serial number from OEM sector 511
    el15_meas_t       meas;
    el15_state_slot_t sav[EL15_SAV_SLOTS];
} el15_ctrl_t;

void     el15_ctrl_init(el15_ctrl_t *c, void (*gate_off_cb)(void));
void     el15_ctrl_reset(el15_ctrl_t *c);
void     vEl15CtrlResetCounters(el15_ctrl_t *c);
// Zero-double hardware-FP32 fixed-point formatter (avoids C11 varargs float->double promotion)
size_t   xEl15FmtF(char *pcBuf, size_t xCap, float fVal, uint8_t u8Dec, const char *pcSuffix);
// Returns true if active operating setpoint exceeds its OVP/OCP/OPP guardrail (P1 safety)
bool     bEl15CtrlHasLimitConflict(const el15_ctrl_t *c, const char **ppcMsg);
// Validates a single LIST step against hardware limits (C-08)
bool     bEl15ListStepValidHw(el15_func_e func, float level, uint32_t dwell_ms);
// Returns 0=OK, 1=exceeds OxP, 2=hardware-invalid for LIST step u8Idx (E6)
uint8_t  u8El15ListStepConflict(const el15_ctrl_t *c, uint8_t u8Idx);
int      el15_ctrl_set_load(el15_ctrl_t *c, bool on);
void     el15_ctrl_set_func(el15_ctrl_t *c, el15_func_e func);
void     el15_ctrl_set_opmode(el15_ctrl_t *c, el15_opmode_e mode);

// *SAV / *RCL (CRC32-protected)
int      el15_ctrl_save(el15_ctrl_t *c, uint8_t slot);
int      el15_ctrl_recall(el15_ctrl_t *c, uint8_t slot);
uint32_t el15_crc32_step(uint32_t crc, const void *data, size_t len);
uint32_t el15_crc32(const void *data, size_t len);
int      el15_hex_nib(char c);
int      el15_hex_decode(const char *pcHex, uint8_t *pu8Out, uint32_t u32Cap);

// Update measurements + run safety check + integrate Ah/Wh in 64-bit integer fixed-point
uint16_t el15_ctrl_update_meas(el15_ctrl_t *c, float v, float i,
                               float temp_c, float dt_s,
                               uint16_t hw_fault_flags);

// IEEE 488.2 / SCPI-99 status helpers
uint32_t el15_ctrl_oper_cond(const el15_ctrl_t *c);
uint32_t el15_ctrl_ques_cond(const el15_ctrl_t *c);

#ifdef __cplusplus
}
#endif

#endif // EL15_CTRL_H
