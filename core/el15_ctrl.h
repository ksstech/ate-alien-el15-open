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
#define EL15_CURR_MIN  0.0
#define EL15_CURR_MAX  12.0
#define EL15_VOLT_MIN  0.1
#define EL15_VOLT_MAX  60.0
#define EL15_RES_MIN   0.1
#define EL15_RES_MAX   7500.0
#define EL15_POW_MIN   0.0
#define EL15_POW_MAX   150.0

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
} el15_opmode_e;

typedef struct {
    bool          valid;
    el15_func_e   func;
    el15_opmode_e opmode;
    double        curr_a;
    double        volt_v;
    double        res_ohm;
    double        pow_w;
    double        batt_a;
    double        batt_cutoff_v;
    uint32_t      crc32;
} el15_state_slot_t;

typedef struct {
    double   meas_v;
    double   meas_i;
    double   meas_p;
    double   meas_r;
    double   temp_c;
    double   ah;
    double   wh;
    double   elapsed_s;
    double   dcr_ohm;
    uint8_t  fan_speed; // 0..5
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
    uint16_t          leak_ms;         // C-03: Consecutive ms of off-state leakage > 50 mA
    char              ble_name[12];
    double            curr_a;
    double            volt_v;
    double            res_ohm;
    double            pow_w;
    double            batt_a;
    double            batt_cutoff_v;
    double            dcr_i1_a;
    double            dcr_i2_a;
    uint8_t           buzzer_level; // 0..4
    uint8_t           boot_mode;    // 0=MAIN, 1=CC, 2=CV, 3=CR, 4=CP, 5=BATT, 6=DCR
    uint8_t           hw_rev10;     // Hardware revision x10 (20 = HW 2.0, 10 = HW 1.0)
    char              serial[16];   // Unit factory serial number from OEM sector 511
    el15_meas_t       meas;
    el15_state_slot_t sav[EL15_SAV_SLOTS];
} el15_ctrl_t;

void     el15_ctrl_init(el15_ctrl_t *c, void (*gate_off_cb)(void));
void     el15_ctrl_reset(el15_ctrl_t *c);
// Returns true if active operating setpoint exceeds its OVP/OCP/OPP guardrail (P1 safety)
bool     bEl15CtrlHasLimitConflict(const el15_ctrl_t *c, const char **ppcMsg);
int      el15_ctrl_set_load(el15_ctrl_t *c, bool on);
void     el15_ctrl_set_func(el15_ctrl_t *c, el15_func_e func);
void     el15_ctrl_set_opmode(el15_ctrl_t *c, el15_opmode_e mode);

// *SAV / *RCL (CRC32-protected)
int      el15_ctrl_save(el15_ctrl_t *c, uint8_t slot);
int      el15_ctrl_recall(el15_ctrl_t *c, uint8_t slot);
uint32_t el15_crc32(const void *data, size_t len);

// Update measurements + run safety check + integrate Ah/Wh
uint16_t el15_ctrl_update_meas(el15_ctrl_t *c, double v, double i,
                               double temp_c, double dt_s,
                               uint16_t hw_fault_flags);

// IEEE 488.2 / SCPI-99 status helpers
uint32_t el15_ctrl_oper_cond(const el15_ctrl_t *c);
uint32_t el15_ctrl_ques_cond(const el15_ctrl_t *c);

#ifdef __cplusplus
}
#endif

#endif // EL15_CTRL_H
