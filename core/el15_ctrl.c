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
    c->load_on       = false;
    c->func          = EL15_FUNC_CURR;
    c->opmode        = EL15_OPMODE_FIXED;
    c->curr_a        = 0.0;
    c->volt_v        = 60.0; // least-load end
    c->res_ohm       = 7500.0;
    c->pow_w         = 0.0;
    c->batt_a        = 1.0;
    c->batt_cutoff_v = 3.0;
    c->dcr_i1_a      = 0.5;
    c->dcr_i2_a      = 2.0;
    c->buzzer_level  = 1U;
    c->boot_mode     = 0U;
    c->panel_locked  = false;
    c->remote_sense  = false;
    c->diag_unlocked = false; // Always re-lock on *RST
    c->meas.ah       = 0.0;
    c->meas.wh       = 0.0;
    c->meas.elapsed_s = 0.0;
    c->meas.dcr_ohm  = NAN;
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
    c->bt_enabled = true;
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
        c->load_on = false;
        if (c->safety.gate_off_cb) {
            c->safety.gate_off_cb();
        }
        return -1;
    }
    c->load_on = on;
    if (!on && c->safety.gate_off_cb) {
        c->safety.gate_off_cb();
    }
    return 0;
}

void el15_ctrl_set_func(el15_ctrl_t *c, el15_func_e func)
{
    if (!c) {
        return;
    }
    c->func   = func;
    c->opmode = EL15_OPMODE_FIXED;
}

void el15_ctrl_set_opmode(el15_ctrl_t *c, el15_opmode_e mode)
{
    if (!c) {
        return;
    }
    c->opmode = mode;
}

int el15_ctrl_save(el15_ctrl_t *c, uint8_t slot)
{
    if (!c || slot >= EL15_SAV_SLOTS) {
        return -1;
    }
    el15_state_slot_t *s = &c->sav[slot];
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

int el15_ctrl_recall(el15_ctrl_t *c, uint8_t slot)
{
    if (!c || slot >= EL15_SAV_SLOTS) {
        return -1;
    }
    const el15_state_slot_t *s = &c->sav[slot];
    if (!s->valid || s->crc32 != slot_crc(s)) {
        return -1;
    }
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
    uint16_t flt = el15_safety_check(&c->safety, v, i, temp_c, c->load_on, hw_fault_flags);
    if (flt != EL15_FLT_NONE) {
        c->load_on = false;
    }

    c->meas.meas_v = v;
    c->meas.meas_i = i;
    c->meas.meas_p = v * i;
    c->meas.meas_r = (fabs(i) >= 1e-4) ? (v / i) : NAN;
    c->meas.temp_c = temp_c;

    // Simple fan speed curve (0..5)
    if (temp_c < 35.0)      c->meas.fan_speed = 0;
    else if (temp_c < 45.0) c->meas.fan_speed = 1;
    else if (temp_c < 55.0) c->meas.fan_speed = 2;
    else if (temp_c < 65.0) c->meas.fan_speed = 3;
    else if (temp_c < 75.0) c->meas.fan_speed = 4;
    else                    c->meas.fan_speed = 5;

    if (c->load_on && dt_s > 0.0 && isfinite(v) && isfinite(i)) {
        double p = fabs(v * i);
        c->meas.elapsed_s += dt_s;
        c->meas.ah += fabs(i) * (dt_s / 3600.0);
        c->meas.wh += p * (dt_s / 3600.0);
        if (c->opmode == EL15_OPMODE_BATT && v <= c->batt_cutoff_v) {
            c->load_on = false;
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
