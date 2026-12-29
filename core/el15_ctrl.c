// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ctrl.c — EL15 load control state machine
#include "el15_ctrl.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

uint32_t el15_crc32_step(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)p[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return crc;
}

uint32_t el15_crc32(const void *data, size_t len)
{
    return ~el15_crc32_step(0xFFFFFFFFU, data, len);
}

int el15_hex_nib(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int el15_hex_decode(const char *pcHex, uint8_t *pu8Out, uint32_t u32Cap)
{
    if (!pcHex || !pu8Out) return -1;
    uint32_t u32N = 0U;
    while (*pcHex) {
        int hi = el15_hex_nib(pcHex[0]);
        int lo = (pcHex[1] != '\0') ? el15_hex_nib(pcHex[1]) : -1;
        if (hi < 0 || lo < 0 || u32N >= u32Cap) return -1;
        pu8Out[u32N++] = (uint8_t)((hi << 4) | lo);
        pcHex += 2;
    }
    return (int)u32N;
}

static uint32_t slot_crc(const el15_state_slot_t *s)
{
    return el15_crc32(s, offsetof(el15_state_slot_t, crc32));
}

// Exact binary shift-subtract drain: splits 64-bit sub-unit remainder into (whole, micro)
// without pulling libgcc __udivmoddi4 / __aeabi_uldivmod (G-02, G-03).
static void vAccumMicro(uint32_t *pu32Whole, uint32_t *pu32Micro,
                        uint64_t *pu64Rem, uint64_t u64Add, uint32_t u32Unit)
{
    uint64_t u64R = *pu64Rem + u64Add;
    uint32_t u32Inc = 0U;
    if (u64R >= (uint64_t)u32Unit) {
        uint64_t u64Step = (uint64_t)u32Unit;
        uint32_t u32Bit  = 1U;
        while (u32Bit < 0x40000000U && (u64Step << 1) <= u64R) {
            u64Step <<= 1;
            u32Bit  <<= 1;
        }
        while (u32Bit > 0U) {
            if (u64R >= u64Step) {
                u64R   -= u64Step;
                u32Inc += u32Bit;
            }
            u64Step >>= 1;
            u32Bit  >>= 1;
        }
    }
    *pu64Rem = u64R;
    uint32_t u32M = *pu32Micro + u32Inc;
    while (u32M >= 1000000UL) {
        u32M -= 1000000UL;
        (*pu32Whole)++;
    }
    *pu32Micro = u32M;
}

size_t xEl15FmtF(char *pcBuf, size_t xCap, float fVal, uint8_t u8Dec, const char *pcSuffix)
{
    if (!pcBuf || xCap == 0U) return 0U;
    size_t xPos = 0U;
    if (!isfinite(fVal)) {
        const char *pcTag = isnan(fVal) ? "nan" : "inf";
        while (*pcTag && xPos + 1U < xCap) pcBuf[xPos++] = *pcTag++;
        pcBuf[xPos] = '\0';
        return xPos;
    }
    if (u8Dec > 6U) u8Dec = 6U;
    if (fVal < 0.0f) {
        if (xPos + 1U < xCap) pcBuf[xPos++] = '-';
        fVal = -fVal;
    }
    if (fVal >= 4294967294.0f) {
        const char *pcMax = "9.91E+37";
        while (*pcMax && xPos + 1U < xCap) pcBuf[xPos++] = *pcMax++;
        pcBuf[xPos] = '\0';
        return xPos;
    }
    static const uint32_t k_au32Pow10[7] = { 1U, 10U, 100U, 1000U, 10000U, 100000U, 1000000U };
    uint32_t u32Scale = k_au32Pow10[u8Dec];
    uint32_t u32Int   = (uint32_t)fVal;
    uint32_t u32Frac  = (uint32_t)((fVal - (float)u32Int) * (float)u32Scale + 0.5f);
    if (u32Frac >= u32Scale) {
        u32Int++;
        u32Frac -= u32Scale;
    }
    char acDig[12];
    int iN = 0;
    do { acDig[iN++] = (char)('0' + (u32Int % 10U)); u32Int /= 10U; } while (u32Int && iN < 12);
    while (iN-- > 0 && xPos + 1U < xCap) pcBuf[xPos++] = acDig[iN];
    if (u8Dec > 0U && xPos + 1U < xCap) {
        pcBuf[xPos++] = '.';
        for (uint32_t u32D = u32Scale / 10U; u32D > 0U && xPos + 1U < xCap; u32D /= 10U) {
            pcBuf[xPos++] = (char)('0' + (u32Frac / u32D) % 10U);
        }
    }
    if (pcSuffix) {
        while (*pcSuffix && xPos + 1U < xCap) pcBuf[xPos++] = *pcSuffix++;
    }
    pcBuf[xPos] = '\0';
    return xPos;
}

void __attribute__((noinline)) vEl15CtrlResetCounters(el15_ctrl_t *c)
{
    if (!c) return;
    c->meas.u32Charge_Ah        = 0U;
    c->meas.u32Charge_uAh       = 0U;
    c->meas.u64ChargeRem_pAs    = 0ULL;
    c->meas.u32Energy_Wh        = 0U;
    c->meas.u32Energy_uWh       = 0U;
    c->meas.u64EnergyRem_100pWs = 0ULL;
    c->meas.u32Elapsed_s        = 0U;
    c->meas.u32Elapsed_us       = 0U;
    c->meas.fIResid_uA          = 0.0f;
    c->meas.fPResid_100uW       = 0.0f;
    c->meas.ah                  = 0.0f;
    c->meas.wh                  = 0.0f;
    c->meas.elapsed_s           = 0.0f;
}

void el15_ctrl_reset(el15_ctrl_t *c)
{
    if (!c) {
        return;
    }
    c->load_on             = false;
    c->load_started_remote = false;
    c->batt_cutoff_event   = false;
    c->timer_done_event    = false;
    c->list_done_event     = false;
    c->leak_ms             = 0U;
    c->func                = EL15_FUNC_CURR;
    c->opmode              = EL15_OPMODE_FIXED;
    c->curr_a              = 0.0f;
    c->volt_v              = 60.0f; // least-load end
    c->res_ohm             = 7500.0f;
    c->pow_w               = 0.0f;
    c->batt_a              = 1.0f;
    c->batt_cutoff_v       = 3.0f;
    c->dcr_i1_a            = 0.5f;
    c->dcr_i2_a            = 2.0f;
    c->tran.mode           = EL15_TRAN_CONT;
    c->tran.level_a_a      = 0.1f;
    c->tran.level_b_a      = 1.0f;
    c->tran.freq_hz        = 10.0f;
    c->tran.duty_pct       = 50.0f;
    c->tran.pwidth_s       = 0.05f;
    c->tran.active_lvl     = (uint8_t)EL15_TRAN_LVL_OFF;
    c->timer_dur_ms        = 0U;
    c->timer_rem_ms        = 0U;
    c->list.count          = 2U;
    c->list.repeat         = 1U;
    c->list.active_step    = 0U;
    c->list.active_cyc     = 0U;
    c->list.step_rem_ms    = 0U;
    c->list.running        = false;
    for (uint8_t i = 0U; i < EL15_LIST_MAX_STEPS; i++) {
        c->list.steps[i].func     = EL15_FUNC_CURR;
        c->list.steps[i].level    = (i == 1U) ? 1.5f : 0.5f;
        c->list.steps[i].dwell_ms = 2000UL;
    }
    c->buzzer_level        = 1U;
    c->boot_mode           = 0U;
    c->panel_locked        = false;
    c->remote_sense        = false;
    c->diag_unlocked       = false; // Always re-lock on *RST
    vEl15CtrlResetCounters(c);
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
    c->meas.temp_c = 25.0f;
    el15_ctrl_reset(c);
}

bool bEl15ListStepValidHw(el15_func_e func, float level, uint32_t dwell_ms)
{
    static const float kMin[4] = { EL15_CURR_MIN, EL15_VOLT_MIN, EL15_RES_MIN, EL15_POW_MIN };
    static const float kMax[4] = { EL15_CURR_MAX, EL15_VOLT_MAX, EL15_RES_MAX, EL15_POW_MAX };
    uint8_t u8F = (uint8_t)func;
    if (u8F >= 4U || !isfinite(level) || dwell_ms < EL15_LIST_DWELL_MIN_MS || dwell_ms > EL15_LIST_DWELL_MAX_MS) {
        return false;
    }
    return (level >= kMin[u8F] && level <= kMax[u8F]);
}

uint8_t __attribute__((noinline)) u8El15ListStepConflict(const el15_ctrl_t *c, uint8_t u8Idx)
{
    if (!c || u8Idx >= EL15_LIST_MAX_STEPS) return 2U;
    const el15_list_step_t *s = &c->list.steps[u8Idx];
    if (!bEl15ListStepValidHw(s->func, s->level, s->dwell_ms)) return 2U;
    float fLim = (s->func == EL15_FUNC_CURR) ? c->safety.cfg.ocp_a :
                 (s->func == EL15_FUNC_VOLT) ? c->safety.cfg.ovp_v :
                 (s->func == EL15_FUNC_POW)  ? c->safety.cfg.opp_w : 1e9f;
    return (s->level > fLim + 1e-5f) ? 1U : 0U;
}

bool bEl15CtrlHasLimitConflict(const el15_ctrl_t *c, const char **ppcMsg)
{
    if (!c) return false;
    const char *pcErr = NULL;
    float fOcp = c->safety.cfg.ocp_a + 1e-5f;
    float fOvp = c->safety.cfg.ovp_v + 1e-5f;
    float fOpp = c->safety.cfg.opp_w + 1e-5f;

    if (c->opmode == EL15_OPMODE_FIXED) {
        if (c->func == EL15_FUNC_VOLT && c->volt_v > fOvp)      pcErr = "SET > OVP!";
        else if (c->func == EL15_FUNC_CURR && c->curr_a > fOcp) pcErr = "SET > OCP!";
        else if (c->func == EL15_FUNC_POW  && c->pow_w  > fOpp) pcErr = "SET > OPP!";
    } else if (c->opmode == EL15_OPMODE_BATT) {
        if (c->batt_a > fOcp)             pcErr = "DISCH > OCP!";
        else if (c->batt_cutoff_v > fOvp) pcErr = "CUT > OVP!";
    } else if (c->opmode == EL15_OPMODE_DCR) {
        if (c->dcr_i1_a > fOcp || c->dcr_i2_a > fOcp) pcErr = "PULSE > OCP!";
    } else if (c->opmode == EL15_OPMODE_TRAN) {
        if (c->tran.level_a_a > fOcp || c->tran.level_b_a > fOcp) {
            pcErr = "TRAN > OCP!";
        } else if (c->tran.level_a_a > EL15_CURR_MAX + 1e-5f || c->tran.level_b_a > EL15_CURR_MAX + 1e-5f) {
            pcErr = "TRAN > MAX!";
        } else if (c->tran.level_a_a <= 0.0f && c->tran.level_b_a <= 0.0f) {
            pcErr = "TRAN I=0!";
        }
    } else if (c->opmode == EL15_OPMODE_LIST) {
        if (c->list.count < 1U || c->list.count > EL15_LIST_MAX_STEPS) {
            pcErr = "LIST ERR!";
        } else {
            for (uint8_t i = 0U; i < c->list.count && !pcErr; i++) {
                uint8_t u8Cf = u8El15ListStepConflict(c, i);
                if (u8Cf == 2U)      pcErr = "LIST ERR!";
                else if (u8Cf == 1U) pcErr = "LIST > OxP!";
            }
        }
    }
    if (pcErr) {
        if (ppcMsg) *ppcMsg = pcErr;
        return true;
    }
    return false;
}

static void __attribute__((noinline)) vCtrlStopLoad(el15_ctrl_t *c, bool bCallGate)
{
    c->load_on             = false;
    c->load_started_remote = false;
    c->list.running        = false;
    c->list.step_rem_ms    = 0U;
    c->timer_rem_ms        = 0U;
    if (bCallGate && c->safety.gate_off_cb) {
        c->safety.gate_off_cb();
    }
}

int __attribute__((noinline)) el15_ctrl_set_load(el15_ctrl_t *c, bool on)
{
    if (!c) {
        return -1;
    }
    if (on && (el15_safety_is_tripped(&c->safety) || bEl15CtrlHasLimitConflict(c, NULL))) {
        // P1: Refuse to turn load ON while any fault is latched or setpoint exceeds OxP limit
        vCtrlStopLoad(c, true);
        return -1;
    }
    bool bWasOn = c->load_on;
    c->load_on = on;
    if (on) {
        if (!bWasOn) {
            c->timer_done_event = false;
            c->list_done_event  = false;
            c->timer_rem_ms     = (c->opmode != EL15_OPMODE_DCR) ? c->timer_dur_ms : 0U;
            if (c->opmode == EL15_OPMODE_LIST) {
                c->list.running     = true;
                c->list.active_step = 0U;
                c->list.active_cyc  = 1U;
                c->list.step_rem_ms = c->list.steps[0].dwell_ms;
            } else {
                c->list.running     = false;
                c->list.step_rem_ms = 0U;
            }
        }
    } else {
        vCtrlStopLoad(c, true);
    }
    return 0;
}

void __attribute__((noinline)) el15_ctrl_set_func(el15_ctrl_t *c, el15_func_e func)
{
    if (!c) {
        return;
    }
    // P1 (A-05): Always force load OFF before changing regulation mode
    (void)el15_ctrl_set_load(c, false);
    c->func   = func;
    c->opmode = EL15_OPMODE_FIXED;
}

void __attribute__((noinline)) el15_ctrl_set_opmode(el15_ctrl_t *c, el15_opmode_e mode)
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

static bool bInRngF(float v, float lo, float hi)
{
    return isfinite(v) && v >= lo && v <= hi;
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
    if (s->func > EL15_FUNC_POW || s->opmode > EL15_OPMODE_LIST ||
        !bInRngF(s->curr_a, EL15_CURR_MIN, EL15_CURR_MAX) ||
        !bInRngF(s->volt_v, EL15_VOLT_MIN, EL15_VOLT_MAX) ||
        !bInRngF(s->res_ohm, EL15_RES_MIN, EL15_RES_MAX) ||
        !bInRngF(s->pow_w, EL15_POW_MIN, EL15_POW_MAX) ||
        !bInRngF(s->batt_a, EL15_CURR_MIN, EL15_CURR_MAX) ||
        !bInRngF(s->batt_cutoff_v, EL15_VOLT_MIN, EL15_VOLT_MAX)) {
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

uint16_t el15_ctrl_update_meas(el15_ctrl_t *c, float v, float i,
                               float temp_c, float dt_s,
                               uint16_t hw_fault_flags)
{
    if (!c) {
        return 0;
    }

    // C-03: Off-state leakage fault (> 50 mA sustained >= 100 ms while load is OFF)
    uint16_t eff_hw_flt = hw_fault_flags;
    if (!c->load_on && isfinite(i) && fabsf(i) > 0.05f) {
        uint32_t dt_ms = (dt_s > 0.0f) ? (uint32_t)(dt_s * 1000.0f + 0.5f) : 5U;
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
        vCtrlStopLoad(c, false);
    }

    c->meas.meas_v = v;
    c->meas.meas_i = i;
    c->meas.meas_p = v * i;
    c->meas.meas_r = (fabsf(i) >= 1e-4f) ? (v / i) : NAN;
    c->meas.temp_c = temp_c;

    // A-02 + A-23: Force 100% fan on NTC/OTP fault; otherwise 2.0 C hysteresis steps (0..5)
    if ((c->safety.active_faults & (EL15_FLT_NTC | EL15_FLT_OTP)) != 0U ||
        !isfinite(temp_c) || temp_c >= (c->safety.cfg.otp_c - 10.0f)) {
        c->meas.fan_speed = 5U;
    } else {
        static const float k_afUp[5]   = { 35.0f, 45.0f, 55.0f, 65.0f, 75.0f };
        static const float k_afDown[5] = { 33.0f, 43.0f, 53.0f, 63.0f, 73.0f };
        uint8_t sp = c->meas.fan_speed;
        if (sp > 5U) sp = 5U;
        while (sp < 5U && temp_c >= k_afUp[sp]) sp++;
        while (sp > 0U && temp_c < k_afDown[sp - 1U]) sp--;
        c->meas.fan_speed = sp;
    }

    if (c->load_on && dt_s > 0.0f && isfinite(dt_s) && isfinite(v) && isfinite(i)) {
        // A2/G-02/G-03/G-05: Clamped, error-feedback 64-bit integer Ah/Wh/time integrators
        float fDt = (dt_s > 1.0f) ? 1.0f : dt_s;
        float fI  = (i > 0.0f) ? i : 0.0f;
        if (fI > EL15_HW_CURR_MAX) fI = EL15_HW_CURR_MAX;
        float fP  = fabsf(v) * fI;
        if (fP > (EL15_HW_VOLT_MAX * EL15_HW_CURR_MAX)) {
            fP = EL15_HW_VOLT_MAX * EL15_HW_CURR_MAX;
        }
        uint32_t u32Dt_us = (uint32_t)(fDt * 1000000.0f + 0.5f);
        float fQ = fI * 1000000.0f + c->meas.fIResid_uA;
        if (fQ < 0.0f) fQ = 0.0f;
        uint32_t u32I_uA = (uint32_t)fQ;
        c->meas.fIResid_uA = fQ - (float)u32I_uA;
        float fE = fP * 10000.0f + c->meas.fPResid_100uW;
        if (fE < 0.0f) fE = 0.0f;
        uint32_t u32P_100uW = (uint32_t)fE;
        c->meas.fPResid_100uW = fE - (float)u32P_100uW;

        c->meas.u32Elapsed_us += u32Dt_us;
        while (c->meas.u32Elapsed_us >= 1000000UL) {
            c->meas.u32Elapsed_us -= 1000000UL;
            c->meas.u32Elapsed_s++;
        }
        vAccumMicro(&c->meas.u32Charge_Ah, &c->meas.u32Charge_uAh, &c->meas.u64ChargeRem_pAs,
                    (uint64_t)u32I_uA * (uint64_t)u32Dt_us, 3600000000UL);
        vAccumMicro(&c->meas.u32Energy_Wh, &c->meas.u32Energy_uWh, &c->meas.u64EnergyRem_100pWs,
                    (uint64_t)u32P_100uW * (uint64_t)u32Dt_us, 36000000UL);

        c->meas.elapsed_s = (float)c->meas.u32Elapsed_s + (float)c->meas.u32Elapsed_us * 1e-6f;
        c->meas.ah = (float)c->meas.u32Charge_Ah +
                     ((float)c->meas.u32Charge_uAh + (float)(uint32_t)c->meas.u64ChargeRem_pAs * (1.0f / 3.6e9f)) * 1e-6f;
        c->meas.wh = (float)c->meas.u32Energy_Wh +
                     ((float)c->meas.u32Energy_uWh + (float)(uint32_t)c->meas.u64EnergyRem_100pWs * (1.0f / 3.6e7f)) * 1e-6f;
        if (c->opmode == EL15_OPMODE_BATT && v <= c->batt_cutoff_v) {
            c->batt_cutoff_event = true; // A-23: Notify UI/display wake + beep
            vCtrlStopLoad(c, true);
        } else {
            uint32_t u32Dt_ms = (u32Dt_us + 500UL) / 1000UL;
            if (u32Dt_ms == 0U) u32Dt_ms = 1U;
            // C-08: Timed auto-stop countdown (integer ms, zero float drift)
            if (c->timer_dur_ms > 0U && c->opmode != EL15_OPMODE_DCR) {
                if (u32Dt_ms >= c->timer_rem_ms) {
                    c->timer_done_event = true;
                    vCtrlStopLoad(c, true);
                } else {
                    c->timer_rem_ms -= u32Dt_ms;
                }
            }
            // C-08: Programmable sequence LIST step/cycle advancement
            if (c->load_on && c->opmode == EL15_OPMODE_LIST && c->list.running) {
                if (u32Dt_ms >= c->list.step_rem_ms) {
                    uint8_t u8Next = (uint8_t)(c->list.active_step + 1U);
                    if (u8Next >= c->list.count) {
                        if (c->list.repeat > 0U && c->list.active_cyc >= c->list.repeat) {
                            c->list_done_event = true;
                            vCtrlStopLoad(c, true);
                        } else {
                            c->list.active_step = 0U;
                            c->list.active_cyc  = (c->list.active_cyc < 65535U) ? (uint16_t)(c->list.active_cyc + 1U) : 1U;
                            c->list.step_rem_ms = c->list.steps[0].dwell_ms;
                        }
                    } else {
                        c->list.active_step = u8Next;
                        c->list.step_rem_ms = c->list.steps[u8Next].dwell_ms;
                    }
                } else {
                    c->list.step_rem_ms -= u32Dt_ms;
                }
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
