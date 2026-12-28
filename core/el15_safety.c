// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_safety.c — P1 hard-limit safety supervisor
#include "el15_safety.h"

#include <math.h>
#include <string.h>

void el15_safety_set_defaults(el15_safety_cfg_t *cfg)
{
    if (!cfg) {
        return;
    }
    cfg->ovp_v       = 62.0;
    cfg->ocp_a       = 12.5;
    cfg->opp_w       = 153.0;
    cfg->otp_c       = 85.0;
    cfg->uvp_v       = 0.0;
    cfg->uvp_enabled = false;
}

void el15_safety_init(el15_safety_t *s, void (*gate_off_cb)(void))
{
    if (!s) {
        return;
    }
    memset(s, 0, sizeof(*s));
    el15_safety_set_defaults(&s->cfg);
    s->hb_timeout_ms = 250U;
    s->gate_off_cb   = gate_off_cb;
    // P1: Force power stage OFF immediately on init
    if (s->gate_off_cb) {
        s->gate_off_cb();
    }
}

uint16_t el15_safety_check(el15_safety_t *s,
                           double v, double i, double temp_c,
                           bool load_on, uint16_t hw_fault_flags)
{
    if (!s) {
        return 0;
    }
    uint16_t flt = hw_fault_flags;

    if (!isfinite(v) || !isfinite(i) || !isfinite(temp_c)) {
        flt |= EL15_FLT_EXT_IC;
    } else {
        float fv = (float)v;
        float fi = (float)i;
        float ft = (float)temp_c;
        float fp = fabsf(fv * fi);
        if (fv < -0.2f) {
            flt |= EL15_FLT_REV;
        }
        if (fv > (float)s->cfg.ovp_v) {
            flt |= EL15_FLT_OVP;
        }
        if (fi > (float)s->cfg.ocp_a) {
            flt |= EL15_FLT_OCP;
        }
        if (fp > (float)s->cfg.opp_w) {
            flt |= EL15_FLT_OPP;
        }
        // A-02: Check out-of-range NTC fault BEFORE/INDEPENDENTLY of OTP threshold
        if (ft < -30.0f || ft > 150.0f) {
            flt |= EL15_FLT_NTC;
        } else if (ft > (float)s->cfg.otp_c) {
            flt |= EL15_FLT_OTP;
        }
        if (load_on && s->cfg.uvp_enabled && fv < (float)s->cfg.uvp_v) {
            flt |= EL15_FLT_UVP;
        }
    }

    s->active_faults = (uint16_t)(flt | s->injected_faults);
    if (s->active_faults != EL15_FLT_NONE) {
        s->latched_faults |= s->active_faults;
        if (s->gate_off_cb) {
            s->gate_off_cb();
        }
    }
    return flt;
}

bool el15_safety_is_tripped(const el15_safety_t *s)
{
    return s ? (s->latched_faults != EL15_FLT_NONE) : true;
}

uint16_t el15_safety_faults(const el15_safety_t *s)
{
    return s ? s->latched_faults : 0xFFFFU;
}

void el15_safety_clear(el15_safety_t *s)
{
    if (!s) {
        return;
    }
    // Only clear faults that are no longer actively asserted
    s->latched_faults = s->active_faults;
}

void el15_safety_inject(el15_safety_t *s, uint16_t fault_mask)
{
    if (!s) {
        return;
    }
    s->injected_faults |= fault_mask;
    s->active_faults   |= fault_mask;
    s->latched_faults  |= fault_mask;
    if (fault_mask != EL15_FLT_NONE && s->gate_off_cb) {
        s->gate_off_cb();
    }
}

void el15_safety_clear_injected(el15_safety_t *s)
{
    if (!s) {
        return;
    }
    uint16_t inj = s->injected_faults;
    s->injected_faults = EL15_FLT_NONE;
    s->active_faults  &= (uint16_t)(~inj);
    el15_safety_clear(s);
}

void el15_safety_hb_ctrl(el15_safety_t *s, uint32_t now_ms)
{
    if (s) {
        s->last_ctrl_hb_ms = now_ms;
    }
}

void el15_safety_hb_samp(el15_safety_t *s, uint32_t now_ms)
{
    if (s) {
        s->last_samp_hb_ms = now_ms;
    }
}

bool el15_safety_can_kick_wdt(const el15_safety_t *s, uint32_t now_ms)
{
    if (!s) {
        return false;
    }
    uint32_t dt_ctrl = now_ms - s->last_ctrl_hb_ms;
    uint32_t dt_samp = now_ms - s->last_samp_hb_ms;
    return (dt_ctrl <= s->hb_timeout_ms) && (dt_samp <= s->hb_timeout_ms);
}
