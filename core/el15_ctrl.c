// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ctrl.c — EL15 load control state machine
#include "el15_ctrl.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

uint32_t el15_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)p[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t slot_crc(const el15_state_slot_t *s)
{
    return el15_crc32(s, offsetof(el15_state_slot_t, crc32));
}

void el15_ctrl_reset(el15_ctrl_t *c)
{
    if (!c) {
        return;
    }
    c->load_on             = false;
    c->load_started_remote = false;
    c->batt_cutoff_event   = false;
    c->leak_ms             = 0U;
    c->func                = EL15_FUNC_CURR;
    c->opmode              = EL15_OPMODE_FIXED;
    c->curr_a              = 0.0;
    c->volt_v              = 60.0; // least-load end
    c->res_ohm             = 7500.0;
    c->pow_w               = 0.0;
    c->batt_a              = 1.0;
    c->batt_cutoff_v       = 3.0;
    c->dcr_i1_a            = 0.5;
    c->dcr_i2_a            = 2.0;
    c->buzzer_level        = 1U;
    c->boot_mode           = 0U;
    c->panel_locked        = false;
    c->remote_sense        = false;
    c->diag_unlocked       = false; // Always re-lock on *RST
    c->meas.ah             = 0.0;
    c->meas.wh             = 0.0;
    c->meas.elapsed_s      = 0.0;
    c->meas.dcr_ohm        = NAN;
    el15_safety_set_defaults(&c->safety.cfg);
    if (c->safety.gate_off_cb) {
        c->safety.gate_off_cb();
    }
}

void el15_ctrl_init(el15_ctrl_t *c, void (*gate_off_cb)(void))
{
    if (!c) {
        return;
    }
    memset(c, 0, sizeof(*c));
    el15_safety_init(&c->safety, gate_off_cb);
    c->bt_enabled      = true;
    c->bt_failsafe_off = true; // P1 default: force Load OFF on remote link drop
    strncpy(c->ble_name, "EL15", sizeof(c->ble_name) - 1);
    c->hw_rev10 = 20U;
    strncpy(c->serial, "SN000000", sizeof(c->serial) - 1);
    c->meas.temp_c = 25.0;
    el15_ctrl_reset(c);
}

bool bEl15CtrlHasLimitConflict(const el15_ctrl_t *c, const char **ppcMsg)
{
    if (!c) {
        return false;
    }
    if (c->opmode == EL15_OPMODE_FIXED) {
        if (c->func == EL15_FUNC_VOLT && c->volt_v > c->safety.cfg.ovp_v + 1e-6) {
            if (ppcMsg) *ppcMsg = "SET > OVP!";
            return true;
        }
        if (c->func == EL15_FUNC_CURR && c->curr_a > c->safety.cfg.ocp_a + 1e-6) {
            if (ppcMsg) *ppcMsg = "SET > OCP!";
            return true;
        }
        if (c->func == EL15_FUNC_POW && c->pow_w > c->safety.cfg.opp_w + 1e-6) {
            if (ppcMsg) *ppcMsg = "SET > OPP!";
            return true;
        }
    } else if (c->opmode == EL15_OPMODE_BATT) {
        if (c->batt_a > c->safety.cfg.ocp_a + 1e-6) {
            if (ppcMsg) *ppcMsg = "DISCH > OCP!";
            return true;
        }
        if (c->batt_cutoff_v > c->safety.cfg.ovp_v + 1e-6) {
            if (ppcMsg) *ppcMsg = "CUT > OVP!";
            return true;
        }
    } else if (c->opmode == EL15_OPMODE_DCR) {
        if (c->dcr_i1_a > c->safety.cfg.ocp_a + 1e-6 || c->dcr_i2_a > c->safety.cfg.ocp_a + 1e-6) {
            if (ppcMsg) *ppcMsg = "PULSE > OCP!";
            return true;
        }
    }
    return false;
}

int el15_ctrl_set_load(el15_ctrl_t *c, bool on)
{
    if (!c) {
        return -1;
    }
    if (on && (el15_safety_is_tripped(&c->safety) || bEl15CtrlHasLimitConflict(c, NULL))) {
        // P1: Refuse to turn load ON while any fault is latched or setpoint exceeds OxP limit
        c->load_on             = false;
        c->load_started_remote = false;
        if (c->safety.gate_off_cb) {
            c->safety.gate_off_cb();
        }
        return -1;
    }
    c->load_on = on;
    if (!on) {
        c->load_started_remote = false;
        if (c->safety.gate_off_cb) {
            c->safety.gate_off_cb();
        }
    }
    return 0;
}

void el15_ctrl_set_func(el15_ctrl_t *c, el15_func_e func)
{
    if (!c) {
        return;
    }
    // P1 (A-05): Always force load OFF before changing regulation mode
    (void)el15_ctrl_set_load(c, false);
    c->func   = func;
    c->opmode = EL15_OPMODE_FIXED;
}

void el15_ctrl_set_opmode(el15_ctrl_t *c, el15_opmode_e mode)
{
    if (!c) {
        return;
    }
    // P1 (A-05): Always force load OFF before changing operating mode
    (void)el15_ctrl_set_load(c, false);
    c->opmode = mode;
}

int el15_ctrl_save(el15_ctrl_t *c, uint8_t slot)
{
    if (!c || slot >= EL15_SAV_SLOTS) {
        return -1;
    }
    el15_state_slot_t *s = &c->sav[slot];
    // A-23: Zero explicit and implicit struct padding before CRC32
    memset(s, 0, sizeof(*s));
    s->valid         = true;
    s->func          = c->func;
    s->opmode        = c->opmode;
    s->curr_a        = c->curr_a;
    s->volt_v        = c->volt_v;
    s->res_ohm       = c->res_ohm;
    s->pow_w         = c->pow_w;
    s->batt_a        = c->batt_a;
    s->batt_cutoff_v = c->batt_cutoff_v;
    s->crc32         = slot_crc(s);
    return 0;
}

static bool bInRngF(double v, float lo, float hi)
{
    if (!isfinite(v)) return false;
    float fv = (float)v;
    return fv >= lo && fv <= hi;
}

int el15_ctrl_recall(el15_ctrl_t *c, uint8_t slot)
{
    if (!c || slot >= EL15_SAV_SLOTS) {
        return -1;
    }
    const el15_state_slot_t *s = &c->sav[slot];
    if (!s->valid || s->crc32 != slot_crc(s)) {
        return -1;
    }
    // A-05: Validate recalled enums and numeric bounds before applying
    if (s->func > EL15_FUNC_POW || s->opmode > EL15_OPMODE_DCR ||
        !bInRngF(s->curr_a, (float)EL15_CURR_MIN, (float)EL15_CURR_MAX) ||
        !bInRngF(s->volt_v, (float)EL15_VOLT_MIN, (float)EL15_VOLT_MAX) ||
        !bInRngF(s->res_ohm, (float)EL15_RES_MIN, (float)EL15_RES_MAX) ||
        !bInRngF(s->pow_w, (float)EL15_POW_MIN, (float)EL15_POW_MAX) ||
        !bInRngF(s->batt_a, (float)EL15_CURR_MIN, (float)EL15_CURR_MAX) ||
        !bInRngF(s->batt_cutoff_v, (float)EL15_VOLT_MIN, (float)EL15_VOLT_MAX)) {
        return -1;
    }
    // P1 (A-05): Force load OFF before recalling stored mode/setpoints
    (void)el15_ctrl_set_load(c, false);
    c->func          = s->func;
    c->opmode        = s->opmode;
    c->curr_a        = s->curr_a;
    c->volt_v        = s->volt_v;
    c->res_ohm       = s->res_ohm;
    c->pow_w         = s->pow_w;
    c->batt_a        = s->batt_a;
    c->batt_cutoff_v = s->batt_cutoff_v;
    return 0;
}

uint16_t el15_ctrl_update_meas(el15_ctrl_t *c, double v, double i,
                               double temp_c, double dt_s,
                               uint16_t hw_fault_flags)
{
    if (!c) {
        return 0;
    }
    float fv = (float)v;
    float fi = (float)i;
    float ft = (float)temp_c;

    // C-03: Off-state leakage fault (> 50 mA sustained >= 100 ms while load is OFF)
    uint16_t eff_hw_flt = hw_fault_flags;
    if (!c->load_on && isfinite(i) && fabsf(fi) > 0.05f) {
        uint32_t dt_ms = (dt_s > 0.0) ? (uint32_t)(dt_s * 1000.0 + 0.5) : 5U;
        if (dt_ms == 0U) dt_ms = 1U;
        if ((uint32_t)c->leak_ms + dt_ms >= 100U) {
            c->leak_ms = 100U;
            eff_hw_flt |= EL15_FLT_LEAK;
        } else {
            c->leak_ms = (uint16_t)(c->leak_ms + dt_ms);
        }
    } else {
        c->leak_ms = 0U;
    }

    uint16_t flt = el15_safety_check(&c->safety, v, i, temp_c, c->load_on, eff_hw_flt);
    if (flt != EL15_FLT_NONE || el15_safety_is_tripped(&c->safety)) {
        c->load_on             = false;
        c->load_started_remote = false;
    }

    c->meas.meas_v = v;
    c->meas.meas_i = i;
    c->meas.meas_p = (double)(fv * fi);
    c->meas.meas_r = (fabsf(fi) >= 1e-4f) ? (double)(fv / fi) : NAN;
    c->meas.temp_c = temp_c;

    // A-02 + A-23: Force 100% fan on NTC/OTP fault; otherwise 2.0 C hysteresis steps (0..5)
    if ((c->safety.active_faults & (EL15_FLT_NTC | EL15_FLT_OTP)) != 0U ||
        !isfinite(temp_c) || ft >= (float)(c->safety.cfg.otp_c - 10.0)) {
        c->meas.fan_speed = 5U;
    } else {
        static const float k_afUp[5]   = { 35.0f, 45.0f, 55.0f, 65.0f, 75.0f };
        static const float k_afDown[5] = { 33.0f, 43.0f, 53.0f, 63.0f, 73.0f };
        uint8_t sp = c->meas.fan_speed;
        if (sp > 5U) sp = 5U;
        while (sp < 5U && ft >= k_afUp[sp]) sp++;
        while (sp > 0U && ft < k_afDown[sp - 1U]) sp--;
        c->meas.fan_speed = sp;
    }

    if (c->load_on && dt_s > 0.0 && isfinite(v) && isfinite(i)) {
        double p = fabs(v * i);
        c->meas.elapsed_s += dt_s;
        c->meas.ah += fabs(i) * (dt_s / 3600.0);
        c->meas.wh += p * (dt_s / 3600.0);
        if (c->opmode == EL15_OPMODE_BATT && v <= c->batt_cutoff_v) {
            c->load_on             = false;
            c->load_started_remote = false;
            c->batt_cutoff_event   = true; // A-23: Notify UI/display wake + beep
            if (c->safety.gate_off_cb) {
                c->safety.gate_off_cb();
            }
        }
    }
    return flt;
}

uint32_t el15_ctrl_oper_cond(const el15_ctrl_t *c)
{
    if (!c) {
        return 0;
    }
    uint32_t r = 0;
    if (c->load_on)                   r |= (1U << 12); // Output/load active
    if (c->opmode == EL15_OPMODE_BATT) r |= (1U << 14); // Battery test mode
    return r;
}

uint32_t el15_ctrl_ques_cond(const el15_ctrl_t *c)
{
    if (!c) {
        return 0;
    }
    return (uint32_t)el15_safety_faults(&c->safety);
}
