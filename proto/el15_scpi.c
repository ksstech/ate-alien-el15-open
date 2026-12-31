// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_scpi.c — Keysight EL30000 / SCPI-99 command table built on z-comp/scpi
#include "el15_scpi.h"
#include "el15_config.h"
#include "el15_help.h"
#include "el15_perf.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static el15_ctrl_t *s_psCtrl = NULL;
static el15_scpi_env_t s_sEnv = { .u16AdcRate_sps = 1200U, .i8FanPwmOverride = -1 };
static int8_t   s_i8LockOwner    = -1; // -1=NONE, 0=USB, 1=BT
static bool     s_bDiagActivity  = false;
static bool     s_bDiagPrev      = false;
static uint32_t s_u32DiagLast_ms = 0U;

#define el15DIAG_TIMEOUT_MS 300000UL // 5-minute idle auto-relock for SYST:DIAG
static uint32_t s_u32ScpiNow_ms = 0U;

static bool __attribute__((noinline)) bChanIsUsb(const scpi_t *psC)
{
    return (psC != NULL && psC->Chan == 0U);
}

bool bEl15ScpiLockAllowsChan(uint8_t u8Chan)
{
    return (s_i8LockOwner < 0) || (s_i8LockOwner == (int8_t)u8Chan);
}

static bool __attribute__((noinline)) bUsbDiagMutateOk(const scpi_t *psC)
{
    return bChanIsUsb(psC) && s_psCtrl != NULL && s_psCtrl->bDiagUnlocked;
}

static int xCmdInpSet(scpi_t *c, const scpi_val_t *v, int n);

// R2-03: Central SCPI control-lease gate enforcing SYST:LOCK on *RST, *CLS, and all mutating commands
// while permitting read-only queries and P1 emergency INP/OUTP OFF from any channel.
static bool bScpiGate(const scpi_cmd_t *psCmd, bool bQuery)
{
    if (bQuery || bEl15ScpiLockAllowsChan((uint8_t)xScpiActiveChan())) {
        return true;
    }
    // P1 Safety: let INPut/OUTPut handler allow OFF while blocking ON
    if (psCmd && psCmd->pfSet == xCmdInpSet) {
        return true;
    }
    return false;
}

static void vPersistSettingsCb(void)
{
    if (s_sEnv.pfPersist) {
        (void)s_sEnv.pfPersist(s_sEnv.pvPersistUd);
    }
}

static __attribute__((noinline)) void vPersistSeq(void)
{
    if (s_psCtrl && !s_psCtrl->bLoadOn && s_sEnv.psStorage && s_sEnv.psStorage->bMounted) {
        (void)xEl15StorageSaveSeqCtrl(s_sEnv.psStorage, s_psCtrl);
    }
}

static bool bValidBleName(const char *pcName)
{
    if (!pcName) return false;
    size_t xLen = strlen(pcName);
    if (xLen == 0U || xLen > 9U) return false;
    for (size_t i = 0U; i < xLen; i++) {
        char ch = pcName[i];
        bool bOk = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                   (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!bOk) return false;
    }
    return true;
}

static bool bValidProfName(const char *pcName)
{
    if (!pcName || pcName[0] == '\0') return false;
    for (const char *p = pcName; *p; p++) {
        unsigned char uc = (unsigned char)*p;
        if (uc < 0x20U || uc >= 0x7FU || uc == (unsigned char)'"') return false;
    }
    return true;
}

void vEl15ScpiBindEnv(el15_prof_store_t *psProf, el15_disp_pwr_t *psDisp, el15_hist_t *psHist)
{
    s_sEnv.psProf = psProf;
    s_sEnv.psDisp = psDisp;
    s_sEnv.psHist = psHist;
}

void vEl15ScpiBindTraceFreeze(el15_hist_t *psHistFreeze, const bool *pbPlotPaused)
{
    s_sEnv.psHistFreeze = psHistFreeze;
    s_sEnv.pbPlotPaused = pbPlotPaused;
    s_sEnv.bTraceFrozen = false;
}

void vEl15ScpiBindStorage(el15_storage_t *psStorage, el15_ota_t *psOta)
{
    s_sEnv.psStorage     = psStorage;
    s_sEnv.psOta         = psOta;
    s_sEnv.bOtaCommitReq = false;
}

void vEl15ScpiBindDiag(const el15_hw_diag_t *psDiag)
{
    s_sEnv.psDiag = psDiag;
}

void vEl15ScpiBindKeyCb(el15_diag_key_fn pfCb, void *pvUd)
{
    s_sEnv.pfDiagKey   = pfCb;
    s_sEnv.pvDiagKeyUd = pvUd;
}

void vEl15ScpiBindScrCb(el15_diag_scr_fn pfCb, void *pvUd)
{
    s_sEnv.pfDiagScr   = pfCb;
    s_sEnv.pvDiagScrUd = pvUd;
}

void vEl15ScpiBindPersistCb(el15_persist_fn pfCb, void *pvUd)
{
    s_sEnv.pfPersist   = pfCb;
    s_sEnv.pvPersistUd = pvUd;
}

void vEl15ScpiBindTranTrigCb(el15_tran_trig_fn pfCb, void *pvUd)
{
    s_sEnv.pfTranTrig   = pfCb;
    s_sEnv.pvTranTrigUd = pvUd;
}

void vEl15ScpiClearOtaCommitReq(void)
{
    s_sEnv.bOtaCommitReq = false;
}

static __attribute__((noinline)) void vDiagLockCleanup(void)
{
    s_bDiagPrev             = false;
    s_bDiagActivity         = false;
    s_sEnv.i8FanPwmOverride = -1;
    vEl15StorageWebAbort(s_sEnv.psStorage);
}

void vEl15ScpiTick(uint32_t u32Now_ms)
{
    s_u32ScpiNow_ms = u32Now_ms;
    if (!s_psCtrl || !s_psCtrl->bDiagUnlocked) {
        if (s_bDiagPrev) vDiagLockCleanup();
        return;
    }
    if (!s_bDiagPrev || s_bDiagActivity) {
        s_bDiagPrev      = true;
        s_bDiagActivity  = false;
        s_u32DiagLast_ms = u32Now_ms;
    } else if ((uint32_t)(u32Now_ms - s_u32DiagLast_ms) >= el15DIAG_TIMEOUT_MS) {
        s_psCtrl->bDiagUnlocked = false;
        vDiagLockCleanup();
    }
}

void vEl15ScpiReleaseLockForChan(uint8_t u8Chan)
{
    if (s_i8LockOwner == (int8_t)u8Chan) {
        s_i8LockOwner = -1;
    }
}

const el15_scpi_env_t *psEl15ScpiEnv(void)
{
    return &s_sEnv;
}

// ###################################### hooks ##################################################

static void vCbRst(void)
{
    if (s_psCtrl) {
        vEl15CtrlReset(s_psCtrl);
    }
    vDiagLockCleanup();
    s_i8LockOwner        = -1;
    s_sEnv.bOtaCommitReq = false;
    s_sEnv.bTraceFrozen  = false;
}

static void vCbCls(void)
{
    if (s_psCtrl) {
        vEl15SafetyClear(&s_psCtrl->sSafety);
    }
}

static int xCbTst(void)
{
    if (!s_psCtrl) {
        return 1;
    }
    return bEl15SafetyIsTripped(&s_psCtrl->sSafety) ? 1 : 0;
}

static uint32_t u32CbOper(void)
{
    return s_psCtrl ? u32El15CtrlOperCond(s_psCtrl) : 0U;
}

static uint32_t u32CbQues(void)
{
    return s_psCtrl ? u32El15CtrlQuesCond(s_psCtrl) : 0U;
}

// ###################################### keywords ###############################################

static const char *const k_apcKwFunc[]   = { "CURRent", "VOLTage", "RESistance", "POWer", NULL };
static const char *const k_apcKwFuncShort[] = { "CURR", "VOLT", "RES", "POW" };
static const char *const k_apcKwMode[]    = { "FIXed", "BATTery", "DCR", "TRANsient", "LIST", NULL };
static const char *const k_apcKwModeShort[]  = { "FIX", "BATT", "DCR", "TRAN", "LIST" };
static const char *const k_apcKwTMode[]   = { "CONTinuous", "PULSe", "TOGGle", NULL };
static const char *const k_apcKwTModeShort[] = { "CONT", "PULS", "TOGG" };
static const char *const k_apcKwSense[]   = { "INTernal", "EXTernal", NULL };
static const char *const k_apcKwBoot[]   = { "MAIN", "CC", "CV", "CR", "CP", "BATTery", "DCR", "TRANsient", "LIST", NULL };
static const char *const k_apcKwBootShort[] = { "MAIN", "CC", "CV", "CR", "CP", "BATT", "DCR", "TRAN", "LIST" };

// ###################################### parameters #############################################

static const scpi_par_t k_asParBool[]    = { { "state", scpiT_BOOL, 0, NULL, 0, 1, 0, NULL } };
static const scpi_par_t k_asParFunc[]    = { { "func", scpiT_KW, 0, NULL, 0, 0, 0, k_apcKwFunc } };
static const scpi_par_t k_asParMode[]    = { { "mode", scpiT_KW, 0, NULL, 0, 0, 0, k_apcKwMode } };
static const scpi_par_t k_asParSense[]   = { { "src", scpiT_KW, 0, NULL, 0, 0, 0, k_apcKwSense } };
static const scpi_par_t k_asParBoot[]    = { { "screen", scpiT_KW, 0, NULL, 0, 0, 0, k_apcKwBoot } };
static const scpi_par_t k_asParBrig[]    = { { "level", scpiT_INT, 0, NULL, 1, 10, 7, NULL } };
static const scpi_par_t k_asParDispText[] = {
    { "text",    scpiT_STR, 0,          NULL, 0, 0, 0, NULL },
    { "seconds", scpiT_INT, scpiPF_OPT, NULL, 0, (float)el15POPUP_MAX_SEC, 0, NULL },
    { "beep_ms", scpiT_INT, scpiPF_OPT, NULL, 0, (float)el15POPUP_MAX_BEEP_MS, 0, NULL },
};
static const scpi_par_t k_asParDimLvl[]  = { { "level", scpiT_INT, 0, NULL, 0, 10, 1, NULL } };
static const scpi_par_t k_asParTimS[]   = { { "sec", scpiT_INT, 0, "S", 0, 7200, 0, NULL } };
static const scpi_par_t k_asParWinS[]   = { { "sec", scpiT_INT, 0, "S", 5, 300, 60, NULL } };
static const scpi_par_t k_asParRate[]    = { { "sps", scpiT_INT, 0, "HZ", 40, 2000, 1200, NULL } };
static const scpi_par_t k_asParCurr[]    = { { "amps", scpiT_REAL, scpiPF_MMD, "A", EL15_CURR_MIN, EL15_CURR_MAX, 0.0f, NULL } };
static const scpi_par_t k_asParVolt[]    = { { "volts", scpiT_REAL, scpiPF_MMD, "V", EL15_VOLT_MIN, EL15_VOLT_MAX, 60.0f, NULL } };
static const scpi_par_t k_asParRes[]     = { { "ohms", scpiT_REAL, scpiPF_MMD, "OHM", EL15_RES_MIN, EL15_RES_MAX, 7500.0f, NULL } };
static const scpi_par_t k_asParPow[]     = { { "watts", scpiT_REAL, scpiPF_MMD, "W", EL15_POW_MIN, EL15_POW_MAX, 0.0f, NULL } };
static const scpi_par_t k_asParOvp[]     = { { "volts", scpiT_REAL, scpiPF_MMD, "V", 0.5f, 62.0f, 62.0f, NULL } };
static const scpi_par_t k_asParOcp[]     = { { "amps", scpiT_REAL, scpiPF_MMD, "A", 0.1f, 12.5f, 12.5f, NULL } };
static const scpi_par_t k_asParOpp[]     = { { "watts", scpiT_REAL, scpiPF_MMD, "W", 0.5f, 153.0f, 153.0f, NULL } };
static const scpi_par_t k_asParOtp[]     = { { "degC", scpiT_REAL, scpiPF_MMD, "C", 50.0f, 90.0f, 85.0f, NULL } };
static const scpi_par_t k_asParUvp[]     = { { "volts", scpiT_REAL, scpiPF_MMD, "V", 0.0f, 60.0f, 0.0f, NULL } };
static const scpi_par_t k_asParBCut[]    = { { "volts", scpiT_REAL, scpiPF_MMD, "V", 0.1f, 60.0f, 3.0f, NULL } };
static const scpi_par_t k_asParSlot[]    = { { "slot", scpiT_INT, 0, NULL, 0, 9, 0, NULL } };
static const scpi_par_t k_asParPSlot[]   = { { "slot", scpiT_INT, 0, NULL, 0, (float)(el15PROF_MAX - 1U), 0, NULL } };
static const scpi_par_t k_asParPDel[]    = { { "slot", scpiT_INT, 0, NULL, 1, (float)(el15PROF_MAX - 1U), 1, NULL } };
static const scpi_par_t k_asParPSav[]    = {
    { "slot", scpiT_INT, 0,          NULL, 0, (float)(el15PROF_MAX - 1U), 0, NULL },
    { "name", scpiT_STR, scpiPF_OPT, NULL, 0, 0, 0, NULL },
};
static const scpi_par_t k_asParOptStr[]  = { { "filter", scpiT_STR, scpiPF_OPT, NULL, 0, 0, 0, NULL } };
static const scpi_par_t k_asParHelpQ[]   = {
    { "topic",      scpiT_STR, scpiPF_OPT, NULL, 0, 0, 0, NULL },
    { "start_line", scpiT_INT, scpiPF_OPT, NULL, -1000, 1000, 0, NULL },
};
static const scpi_par_t k_asParBleName[] = { { "name", scpiT_STR, 0, NULL, 0, 0, 0, NULL } };
static const scpi_par_t k_asParStageBeg[] = {
    { "size",  scpiT_INT, 0, NULL, 0, (int32_t)el15OTA_MAX_BYTES, 0, NULL },
    { "crc32", scpiT_STR, 0, NULL, 0, 0, 0, NULL },
};
static const scpi_par_t k_asParWebRd[] = {
    { "off", scpiT_INT, 0, NULL, 0, (int32_t)(el15WEB_MAX_BYTES - 1U), 0, NULL },
    { "len", scpiT_INT, 0, NULL, 1, (int32_t)el15WEB_READ_MAX, 256, NULL },
};
static const scpi_par_t k_asParHexStr[]  = { { "hex", scpiT_STR, 0, NULL, 0, 0, 0, NULL } };
static const scpi_par_t k_asParFanPwm[]  = { { "pct", scpiT_INT, 0, NULL, -1, 100, -1, NULL } };
static const scpi_par_t k_asParDKey[]    = { { "code", scpiT_INT, 0, NULL, 0, 18, 0, NULL } };
static const scpi_par_t k_asParDScr[]    = { { "screen", scpiT_INT, 0, NULL, 0, 17, 0, NULL } };
static const scpi_par_t k_asParDFlt[]    = { { "mask", scpiT_INT, 0, NULL, 0, 65535, 0, NULL } };
#if EL15_ENABLE_PERF
static const scpi_par_t k_asParPerfIdx[] = { { "idx", scpiT_INT, scpiPF_OPT, NULL, 0, (float)(el15PERF_COUNT - 1U), 0, NULL } };
#endif
static const scpi_par_t k_asParDcrI[]   = { { "amps", scpiT_REAL, scpiPF_MMD, "A", 0.05f, EL15_CURR_MAX, 0.5f, NULL } };
static const scpi_par_t k_asParTMode[]   = { { "mode", scpiT_KW, 0, NULL, 0, 0, 0, k_apcKwTMode } };
static const scpi_par_t k_asParTALev[]   = { { "amps", scpiT_REAL, scpiPF_MMD, "A", EL15_CURR_MIN, EL15_CURR_MAX, 0.1f, NULL } };
static const scpi_par_t k_asParTBLev[]   = { { "amps", scpiT_REAL, scpiPF_MMD, "A", EL15_CURR_MIN, EL15_CURR_MAX, 1.0f, NULL } };
static const scpi_par_t k_asParTFreq[]   = { { "hz",   scpiT_REAL, scpiPF_MMD, "HZ", EL15_TRAN_FREQ_MIN, EL15_TRAN_FREQ_MAX, 10.0f, NULL } };
static const scpi_par_t k_asParTDuty[]   = { { "pct",  scpiT_REAL, scpiPF_MMD, NULL, EL15_TRAN_DUTY_MIN, EL15_TRAN_DUTY_MAX, 50.0f, NULL } };
static const scpi_par_t k_asParTPwid[]   = { { "sec",  scpiT_REAL, scpiPF_MMD, "S",  EL15_TRAN_PW_MIN, EL15_TRAN_PW_MAX, 0.05f, NULL } };
static const scpi_par_t k_asParTimDur[] = { { "sec",  scpiT_INT,  scpiPF_MMD, "S",  0, (float)EL15_TIMER_MAX_S, 0, NULL } };
static const scpi_par_t k_asParLCnt[]    = { { "cnt",  scpiT_INT,  0, NULL, 1, (float)EL15_LIST_MAX_STEPS, 2, NULL } };
static const scpi_par_t k_asParLRep[]    = { { "cyc",  scpiT_INT,  0, NULL, 0, (float)EL15_LIST_REP_MAX, 1, NULL } };
static const scpi_par_t k_asParLStepQ[] = { { "step", scpiT_INT,  0, NULL, 1, (float)EL15_LIST_MAX_STEPS, 1, NULL } };
static const scpi_par_t k_asParLStepS[] = {
    { "step",  scpiT_INT,  0, NULL, 1, (float)EL15_LIST_MAX_STEPS, 1, NULL },
    { "func",  scpiT_KW,   0, NULL, 0, 0, 0, k_apcKwFunc },
    { "level", scpiT_REAL, 0, NULL, 0.0f, EL15_RES_MAX, 0.0f, NULL },
    { "dwell", scpiT_REAL, 0, "S",  0.05f, (float)EL15_TIMER_MAX_S, 2.0f, NULL },
};
static const scpi_par_t k_asParLogIdx[] = { { "index", scpiT_INT, scpiPF_OPT, NULL, 0, (int32_t)(el15LOG_MAX_SESSION_REC - 1U), 0, NULL } };
static const scpi_par_t k_asParTracTier[] = { { "tier", scpiT_INT, scpiPF_OPT, NULL, 1, 2, 1, NULL } };
static const scpi_par_t k_asParTracData[] = {
    { "tier",  scpiT_INT, scpiPF_OPT, NULL, 1, 2, 1, NULL },
    { "start", scpiT_INT, scpiPF_OPT, NULL, 0, (int32_t)el15HIST_T1_CAP, 0, NULL },
    { "count", scpiT_INT, scpiPF_OPT, NULL, 1, (int32_t)el15TRAC_T1_PAGE_MAX, 0, NULL },
};

// ###################################### handlers ###############################################

static int xCmdInpSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)n;
    bool bOn = (v[0].i != 0);
    // P1 Safety: INP OFF is ALWAYS permitted from any channel regardless of lease
    if (bOn && !bEl15ScpiLockAllowsChan(c ? c->Chan : 0U)) {
        return -221;
    }
    if (xEl15CtrlSetLoad(s_psCtrl, bOn) != 0) {
        return -221; // Settings conflict (fault latched)
    }
    if (bOn) {
        s_psCtrl->bLoadStartedRemote = true;
    }
    return 0;
}

static int xCmdInpQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%d", s_psCtrl->bLoadOn ? 1 : 0);
    return 0;
}

static int xCmdProtClear(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)v; (void)n;
    vEl15SafetyClear(&s_psCtrl->sSafety);
    return 0;
}

static int xCmdProtTripped(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%d", bEl15SafetyIsTripped(&s_psCtrl->sSafety) ? 1 : 0);
    return 0;
}

static int xCmdFuncSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    vEl15CtrlSetFunc(s_psCtrl, (el15_func_e)v[0].i);
    return 0;
}

static int xCmdFuncQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%s", k_apcKwFuncShort[s_psCtrl->eFunc]);
    return 0;
}

static int xCmdModeSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    vEl15CtrlSetOpMode(s_psCtrl, (el15_opmode_e)v[0].i);
    return 0;
}

static int xCmdModeQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%s", k_apcKwModeShort[s_psCtrl->eOpMode]);
    return 0;
}

static void vReplyFloatOrNan(scpi_t *c, float val, uint8_t dec)
{
    if (isfinite(val)) {
        char acBuf[24];
        xEl15FmtF(acBuf, sizeof(acBuf), val, dec, NULL);
        vScpiReply(c, "%s", acBuf);
    } else {
        vScpiReply(c, "9.91E+37");
    }
}

static int xCmdCurrSet(scpi_t *c, const scpi_val_t *v, int n)   { (void)c; (void)n; s_psCtrl->fCurr_A = v[0].d; return 0; }
static int xCmdCurrQry(scpi_t *c, const scpi_val_t *v, int n)   { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fCurr_A, 5U); return 0; }
static int xCmdVoltSet(scpi_t *c, const scpi_val_t *v, int n)   { (void)c; (void)n; s_psCtrl->fVolt_V = v[0].d; return 0; }
static int xCmdVoltQry(scpi_t *c, const scpi_val_t *v, int n)   { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fVolt_V, 5U); return 0; }
static int xCmdResSet(scpi_t *c, const scpi_val_t *v, int n)    { (void)c; (void)n; s_psCtrl->fRes_Ohm = v[0].d; return 0; }
static int xCmdResQry(scpi_t *c, const scpi_val_t *v, int n)    { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fRes_Ohm, (s_psCtrl->fRes_Ohm >= 1000.0f) ? 2U : 3U); return 0; }
static int xCmdPowSet(scpi_t *c, const scpi_val_t *v, int n)    { (void)c; (void)n; s_psCtrl->fPow_W = v[0].d; return 0; }
static int xCmdPowQry(scpi_t *c, const scpi_val_t *v, int n)    { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fPow_W, 4U); return 0; }
static int xCmdDcrI1Set(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->fDcrI1_A = v[0].d; return 0; }
static int xCmdDcrI1Qry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fDcrI1_A, 4U); return 0; }
static int xCmdDcrI2Set(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->fDcrI2_A = v[0].d; return 0; }
static int xCmdDcrI2Qry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fDcrI2_A, 4U); return 0; }

static int xCmdTranModeSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    el15_tran_mode_e eNext = (el15_tran_mode_e)v[0].i;
    if (s_psCtrl->sTran.eMode != eNext) {
        (void)xEl15CtrlSetLoad(s_psCtrl, false); // P1: force Load OFF when switching transient mode
        s_psCtrl->sTran.eMode = eNext;
        vPersistSeq();
    }
    return 0;
}
static int xCmdTranModeQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%s", k_apcKwTModeShort[s_psCtrl->sTran.eMode]); return 0; }
static int xCmdTranASet(scpi_t *c, const scpi_val_t *v, int n)    { (void)c; (void)n; s_psCtrl->sTran.fLevelA_A = v[0].d; vPersistSeq(); return 0; }
static int xCmdTranAQry(scpi_t *c, const scpi_val_t *v, int n)    { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sTran.fLevelA_A, 4U); return 0; }
static int xCmdTranBSet(scpi_t *c, const scpi_val_t *v, int n)    { (void)c; (void)n; s_psCtrl->sTran.fLevelB_A = v[0].d; vPersistSeq(); return 0; }
static int xCmdTranBQry(scpi_t *c, const scpi_val_t *v, int n)    { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sTran.fLevelB_A, 4U); return 0; }
static int xCmdTranFreqSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->sTran.fFreq_Hz = v[0].d; vPersistSeq(); return 0; }
static int xCmdTranFreqQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sTran.fFreq_Hz, 2U); return 0; }
static int xCmdTranDutySet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->sTran.fDuty_pct = v[0].d; vPersistSeq(); return 0; }
static int xCmdTranDutyQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sTran.fDuty_pct, 2U); return 0; }
static int xCmdTranPwSet(scpi_t *c, const scpi_val_t *v, int n)   { (void)c; (void)n; s_psCtrl->sTran.fPwidth_s = v[0].d; vPersistSeq(); return 0; }
static int xCmdTranPwQry(scpi_t *c, const scpi_val_t *v, int n)   { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sTran.fPwidth_s, 4U); return 0; }
static int xCmdTranStatQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    static const char *const kLvl[3] = { "OFF", "A", "B" };
    uint8_t u8L = s_psCtrl->bLoadOn ? s_psCtrl->sTran.u8ActiveLvl : (uint8_t)EL15_TRAN_LVL_OFF;
    if (u8L > 2U) u8L = 0U;
    vScpiReply(c, "%s", kLvl[u8L]);
    return 0;
}
static int xCmdTrigImm(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)v; (void)n;
    if (!s_psCtrl || !s_psCtrl->bLoadOn || s_psCtrl->eOpMode != EL15_OPMODE_TRAN ||
        bEl15SafetyIsTripped(&s_psCtrl->sSafety) ||
        (s_psCtrl->sTran.eMode != EL15_TRAN_PULS && s_psCtrl->sTran.eMode != EL15_TRAN_TOGG) ||
        !s_sEnv.pfTranTrig) {
        return -221;
    }
    return s_sEnv.pfTranTrig(s_sEnv.pvTranTrigUd) ? 0 : -221;
}

static int xCmdTimSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    if (s_psCtrl->bLoadOn) return -221; // P1: reject timer mutation while active
    s_psCtrl->u32TimerDur_ms = (uint32_t)v[0].i * 1000UL;
    return 0;
}
static int xCmdTimQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%lu", (unsigned long)(s_psCtrl->u32TimerDur_ms / 1000UL));
    return 0;
}
static int xCmdTimRemQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    uint32_t u32Ms = s_psCtrl->bLoadOn ? s_psCtrl->u32TimerRem_ms : 0U;
    vScpiReply(c, "%lu.%02lu", (unsigned long)(u32Ms / 1000UL), (unsigned long)((u32Ms % 1000UL) / 10UL));
    return 0;
}
static int xCmdListCntSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    if (s_psCtrl->sList.bRunning) return -221; // P1: reject sequence mutation while running
    s_psCtrl->sList.u8Count = (uint8_t)v[0].i;
    vPersistSeq();
    return 0;
}
static int xCmdListCntQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%u", (unsigned)s_psCtrl->sList.u8Count);
    return 0;
}
static int xCmdListRepSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    if (s_psCtrl->sList.bRunning) return -221;
    s_psCtrl->sList.u16Repeat = (uint16_t)v[0].i;
    vPersistSeq();
    return 0;
}
static int xCmdListRepQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%u", (unsigned)s_psCtrl->sList.u16Repeat);
    return 0;
}
static int xCmdListStepSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)c; (void)n;
    if (s_psCtrl->sList.bRunning) return -221;
    uint8_t u8Idx = (uint8_t)(v[0].i - 1);
    el15_func_e eFunc = (el15_func_e)v[1].i;
    float fLvl = v[2].d;
    uint32_t u32Dw = (uint32_t)(v[3].d * 1000.0f + 0.5f);
    if (u8Idx >= EL15_LIST_MAX_STEPS || !bEl15ListStepValidHw(eFunc, fLvl, u32Dw)) {
        return -222;
    }
    s_psCtrl->sList.asSteps[u8Idx].eFunc     = eFunc;
    s_psCtrl->sList.asSteps[u8Idx].fLevel    = fLvl;
    s_psCtrl->sList.asSteps[u8Idx].u32Dwell_ms = u32Dw;
    vPersistSeq();
    return 0;
}
static int xCmdListStepQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)n;
    uint8_t u8Idx = (uint8_t)(v[0].i - 1);
    if (u8Idx >= EL15_LIST_MAX_STEPS) return -222;
    const el15_list_step_t *s = &s_psCtrl->sList.asSteps[u8Idx];
    char acLvl[20];
    xEl15FmtF(acLvl, sizeof(acLvl), s->fLevel, 3U, NULL);
    vScpiReply(c, "%u,%s,%s,%lu.%03lu",
               (unsigned)(u8Idx + 1U), k_apcKwFuncShort[s->eFunc], acLvl,
               (unsigned long)(s->u32Dwell_ms / 1000UL), (unsigned long)(s->u32Dwell_ms % 1000UL));
    return 0;
}
static int xCmdListStatQry(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    uint32_t u32Rem = s_psCtrl->sList.bRunning ? s_psCtrl->sList.u32StepRem_ms : 0U;
    vScpiReply(c, "%u,%u,%u,%lu.%02lu",
               s_psCtrl->sList.bRunning ? 1U : 0U,
               s_psCtrl->sList.bRunning ? (unsigned)(s_psCtrl->sList.u8ActiveStep + 1U) : 0U,
               s_psCtrl->sList.bRunning ? (unsigned)s_psCtrl->sList.u16ActiveCyc : 0U,
               (unsigned long)(u32Rem / 1000UL), (unsigned long)((u32Rem % 1000UL) / 10UL));
    return 0;
}

// Native firmware advantage: FULL protection levels over SCPI!
static int xCmdOvpSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->sSafety.sCfg.fOvp_V = v[0].d; return 0; }
static int xCmdOvpQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sSafety.sCfg.fOvp_V, 3U); return 0; }
static int xCmdOcpSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->sSafety.sCfg.fOcp_A = v[0].d; return 0; }
static int xCmdOcpQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sSafety.sCfg.fOcp_A, 4U); return 0; }
static int xCmdOppSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->sSafety.sCfg.fOpp_W = v[0].d; return 0; }
static int xCmdOppQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sSafety.sCfg.fOpp_W, 3U); return 0; }
static int xCmdOtpSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->sSafety.sCfg.fOtp_degC = v[0].d; return 0; }
static int xCmdOtpQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sSafety.sCfg.fOtp_degC, 2U); return 0; }
static int xCmdUvpSet(scpi_t *c, const scpi_val_t *v, int n) {
    (void)c; (void)n;
    s_psCtrl->sSafety.sCfg.fUvp_V = v[0].d;
    s_psCtrl->sSafety.sCfg.bUvpEnabled = (v[0].d > 0.0f);
    return 0;
}
static int xCmdUvpQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sSafety.sCfg.fUvp_V, 3U); return 0; }

static int xReplyFaultBit(scpi_t *c, uint16_t u16Bit)
{
    vScpiReply(c, "%d", (s_psCtrl->sSafety.u16LatchedFaults & u16Bit) ? 1 : 0);
    return 0;
}
static int xCmdOvpTrip(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; return xReplyFaultBit(c, EL15_FLT_OVP); }
static int xCmdOcpTrip(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; return xReplyFaultBit(c, EL15_FLT_OCP); }
static int xCmdOppTrip(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; return xReplyFaultBit(c, EL15_FLT_OPP); }
static int xCmdOtpTrip(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; return xReplyFaultBit(c, EL15_FLT_OTP); }

static int xCmdSenseSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->bRemoteSense = (v[0].i == 1); return 0; }
static int xCmdSenseQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%s", s_psCtrl->bRemoteSense ? "EXT" : "INT"); return 0; }

static int xCmdBattSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->fBatt_A = v[0].d; return 0; }
static int xCmdBattQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fBatt_A, 5U); return 0; }
static int xCmdBCutSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->fBattCutoff_V = v[0].d; return 0; }
static int xCmdBCutQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->fBattCutoff_V, 3U); return 0; }

static int xCmdMeasV(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sMeas.fVolt_V, 5U); return 0; }
static int xCmdMeasI(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sMeas.fCurr_A, 5U); return 0; }
static int xCmdMeasP(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sMeas.fPow_W, 5U); return 0; }
static int xCmdMeasR(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sMeas.fRes_Ohm, 4U); return 0; }
static int xCmdMeasAh(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%lu.%06lu", (unsigned long)s_psCtrl->sMeas.u32Charge_Ah, (unsigned long)s_psCtrl->sMeas.u32Charge_uAh);
    return 0;
}
static int xCmdMeasWh(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%lu.%06lu", (unsigned long)s_psCtrl->sMeas.u32Energy_Wh, (unsigned long)s_psCtrl->sMeas.u32Energy_uWh);
    return 0;
}
static int xCmdMeasEt(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    vScpiReply(c, "%lu.%02lu", (unsigned long)s_psCtrl->sMeas.u32Elapsed_s, (unsigned long)(s_psCtrl->sMeas.u32Elapsed_us / 10000UL));
    return 0;
}
static int xCmdMeasDcr(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sMeas.fDcr_Ohm, 5U); return 0; }
static int xCmdTempQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vReplyFloatOrNan(c, s_psCtrl->sMeas.fTemp_degC, 2U); return 0; }
static int xCmdFanQry(scpi_t *c, const scpi_val_t *v, int n)  { (void)v; (void)n; vScpiReply(c, "%u", (unsigned)s_psCtrl->sMeas.u8FanSpeed); return 0; }
static int xCmdPowEcoSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->bEcoEnabled = (v[0].i != 0); return 0; }
static int xCmdPowEcoQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%d", s_psCtrl->bEcoEnabled ? 1 : 0); return 0; }

static int xCmdRem(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)v; (void)n; s_psCtrl->bPanelLocked = true; return 0; }
static int xCmdLoc(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)v; (void)n; s_psCtrl->bPanelLocked = false; return 0; }

static int xCmdSav(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; return (xEl15CtrlSave(s_psCtrl, (uint8_t)v[0].i) == 0) ? 0 : -222; }
static int xCmdRcl(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; return (xEl15CtrlRecall(s_psCtrl, (uint8_t)v[0].i) == 0) ? 0 : -221; }

static int xCmdBleEnSet(scpi_t *c, const scpi_val_t *v, int n) { (void)c; (void)n; s_psCtrl->bBtEnabled = (v[0].i != 0); vPersistSettingsCb(); return 0; }
static int xCmdBleEnQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%d", s_psCtrl->bBtEnabled ? 1 : 0); return 0; }
static int xCmdBleNmSet(scpi_t *c, const scpi_val_t *v, int n) {
    (void)c; (void)n;
    if (!bValidBleName(v[0].s)) {
        return -222;
    }
    strncpy(s_psCtrl->acBleName, v[0].s, sizeof(s_psCtrl->acBleName) - 1U);
    s_psCtrl->acBleName[sizeof(s_psCtrl->acBleName) - 1U] = '\0';
    s_psCtrl->bBleNameDirty = true;
    vPersistSettingsCb();
    return 0;
}
static int xCmdBleNmQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%s", s_psCtrl->acBleName); return 0; }

static int xCmdBtFailSet(scpi_t *c, const scpi_val_t *v, int n) {
    (void)c; (void)n;
    s_psCtrl->bBtFailsafeOff = (v[0].i != 0);
    vPersistSettingsCb();
    return 0;
}
static int xCmdBtFailQry(scpi_t *c, const scpi_val_t *v, int n) {
    (void)v; (void)n;
    vScpiReply(c, "%d", s_psCtrl->bBtFailsafeOff ? 1 : 0);
    return 0;
}

static int xCmdLockReqQry(scpi_t *c, const scpi_val_t *v, int n) {
    (void)v; (void)n;
    if (!c) return -221;
    if (s_i8LockOwner < 0 || s_i8LockOwner == (int8_t)c->Chan) {
        s_i8LockOwner = (int8_t)c->Chan;
        vScpiReply(c, "1");
    } else {
        vScpiReply(c, "0");
    }
    return 0;
}

static int xCmdLockRel(scpi_t *c, const scpi_val_t *v, int n) {
    (void)c; (void)v; (void)n;
    s_i8LockOwner = -1;
    return 0;
}

static int xCmdLockOwnQry(scpi_t *c, const scpi_val_t *v, int n) {
    (void)v; (void)n;
    const char *pcOwn = (s_i8LockOwner == 0) ? "USB" : ((s_i8LockOwner == 1) ? "BT" : "NONE");
    vScpiReply(c, "%s", pcOwn);
    return 0;
}

static int xCmdDiagSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)n;
    // D-01: Privileged DIAG unlock is strictly USB-only
    if (!bChanIsUsb(c)) return -221;
    s_psCtrl->bDiagUnlocked = (v[0].i != 0);
    if (s_psCtrl->bDiagUnlocked) {
        s_bDiagActivity = true;
    } else {
        vDiagLockCleanup();
    }
    return 0;
}
static int xCmdDiagQry(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%d", s_psCtrl->bDiagUnlocked ? 1 : 0); return 0; }

static int xCmdDfuSet(scpi_t *c, const scpi_val_t *v, int n)
{
    (void)v; (void)n;
    if (!bUsbDiagMutateOk(c)) {
        return -221; // USB-only boot-locked safety gate
    }
    xEl15CtrlSetLoad(s_psCtrl, false);
    s_psCtrl->bDfuRequested = true;
    return 0;
}

static int xCmdMemNst(scpi_t *c, const scpi_val_t *v, int n) { (void)v; (void)n; vScpiReply(c, "%u", (unsigned)EL15_SAV_SLOTS); return 0; }

static int xCmdProfLoad(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psProf) return -221;
    if (xEl15ProfSelect(s_sEnv.psProf, (uint8_t)psV[0].i, s_psCtrl) != 0) return -221;
    if (s_sEnv.psStorage && s_sEnv.psStorage->bMounted) {
        (void)xEl15StorageSaveProfiles(s_sEnv.psStorage, s_sEnv.psProf);
    }
    return 0;
}

static int xCmdProfSave(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!s_sEnv.psProf || !s_psCtrl) return -221;
    uint8_t u8Slot = (uint8_t)psV[0].i;
    const char *pcName = NULL;
    if (bScpiGiven(psC, 1)) {
        if (!bValidProfName(psV[1].s)) return -222;
        pcName = psV[1].s;
    } else if (s_sEnv.psProf->asProf[u8Slot].u8Valid) {
        pcName = s_sEnv.psProf->asProf[u8Slot].acName;
    }
    el15_profile_t sP;
    vEl15ProfFromCtrl(&sP, s_psCtrl, pcName, u8Slot);
    if (xEl15ProfSave(s_sEnv.psProf, u8Slot, &sP) != 0) return -221;
    if (s_sEnv.psStorage && s_sEnv.psStorage->bMounted) {
        (void)xEl15StorageSaveProfiles(s_sEnv.psStorage, s_sEnv.psProf);
    }
    return 0;
}

static int xCmdProfDel(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psProf) return -221;
    if (xEl15ProfDelete(s_sEnv.psProf, (uint8_t)psV[0].i) != 0) return -221;
    if (s_sEnv.psStorage && s_sEnv.psStorage->bMounted) {
        (void)xEl15StorageSaveProfiles(s_sEnv.psStorage, s_sEnv.psProf);
    }
    return 0;
}

static int xCmdProfListQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psProf) return -221;
    bool bFirst = true;
    for (uint8_t i = 0U; i < el15PROF_MAX; i++) {
        if (!s_sEnv.psProf->asProf[i].u8Valid) continue;
        vScpiReplyAdd(psC, "%s%u:\"%s\"", bFirst ? "" : ",", (unsigned)i, s_sEnv.psProf->asProf[i].acName);
        bFirst = false;
    }
    return 0;
}

static int xCmdProfActQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    uint8_t u8Idx = 0U;
    const el15_profile_t *psP = psEl15ProfModeBanner(s_sEnv.psProf, &u8Idx);
    if (!psP) return -221;
    vScpiReply(psC, "%u,\"%s\"", (unsigned)u8Idx, psP->acName);
    return 0;
}

static int xCmdDispBrigSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psDisp) return -221;
    s_sEnv.psDisp->u8ActiveLvl = (uint8_t)psV[0].i;
    return 0;
}

static int xCmdDispBrigQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psDisp) return -221;
    vScpiReply(psC, "%u", (unsigned)s_sEnv.psDisp->u8ActiveLvl);
    return 0;
}

static int xCmdDispDimLvlSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psDisp) return -221;
    s_sEnv.psDisp->u8DimLvl = (uint8_t)psV[0].i;
    return 0;
}

static int xCmdDispDimLvlQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psDisp) return -221;
    vScpiReply(psC, "%u", (unsigned)s_sEnv.psDisp->u8DimLvl);
    return 0;
}

static int xCmdDispSavTimSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psDisp) return -221;
    s_sEnv.psDisp->u32SleepDelay_ms = (uint32_t)psV[0].i * 1000U;
    return 0;
}

static int xCmdDispSavTimQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psDisp) return -221;
    vScpiReply(psC, "%u", (unsigned)(s_sEnv.psDisp->u32SleepDelay_ms / 1000U));
    return 0;
}

static int xCmdDispStatQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psDisp) return -221;
    static const char *const apcSt[] = { "ACTIVE", "DIM", "SLEEP" };
    vScpiReply(psC, "%s,%u", apcSt[s_sEnv.psDisp->eState], (unsigned)u8El15DispPwrDuty_pct(s_sEnv.psDisp));
    return 0;
}

static int xCmdDispTextSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!s_psCtrl) return -221;
    int32_t i32Sec  = bScpiGiven(psC, 1) ? psV[1].i : 0;
    int32_t i32Beep = bScpiGiven(psC, 2) ? psV[2].i : 0;
    int xRc = xEl15PopupShow(&s_psCtrl->sPopup, psV[0].s, i32Sec, i32Beep, s_u32ScpiNow_ms);
    if (xRc == 0 && s_sEnv.psDisp) {
        (void)bEl15DispPwrWake(s_sEnv.psDisp, el15WAKE_ALARM, s_u32ScpiNow_ms);
    }
    return xRc;
}

static int xCmdDispTextQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_psCtrl) return -221;
    uint16_t u16Rem = u16El15PopupRem_s(&s_psCtrl->sPopup, s_u32ScpiNow_ms);
    vScpiReply(psC, "%u,%u,%u",
               (unsigned)s_psCtrl->sPopup.u8Active, (unsigned)u16Rem,
               (unsigned)s_psCtrl->sPopup.u8Ack);
    return 0;
}

static int xCmdDispTextClr(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)psV; (void)n;
    if (!s_psCtrl) return -221;
    vEl15PopupClear(&s_psCtrl->sPopup, false);
    return 0;
}

static int xCmdPlotWinSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psHist) return -221;
    return (xEl15HistSetWindow(s_sEnv.psHist, (uint32_t)psV[0].i) == 0) ? 0 : -222;
}

static int xCmdPlotWinQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psHist) return -221;
    vScpiReply(psC, "%u", (unsigned)eEl15HistGetWindow(s_sEnv.psHist));
    return 0;
}

static int xCmdBootSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_psCtrl) return -221;
    s_psCtrl->u8BootMode = (uint8_t)psV[0].i;
    vPersistSettingsCb();
    return 0;
}
static int xCmdBootQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    uint8_t u8M = (s_psCtrl && s_psCtrl->u8BootMode < 9U) ? s_psCtrl->u8BootMode : 0U;
    vScpiReply(psC, "%s", k_apcKwBootShort[u8M]);
    return 0;
}

static int xCmdRateSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    int32_t r = psV[0].i;
    if (r != 40 && r != 90 && r != 180 && r != 350 && r != 660 && r != 1200 && r != 2000) {
        return -222;
    }
    s_sEnv.u16AdcRate_sps = (uint16_t)r;
    return 0;
}

static int xCmdRateQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    vScpiReply(psC, "%u", (unsigned)s_sEnv.u16AdcRate_sps);
    return 0;
}

static int xCmdLogCountQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!s_sEnv.psStorage || !s_sEnv.psStorage->bMounted) return -221;
    vScpiReply(psC, "%u,%u", (unsigned)s_sEnv.psStorage->u32SessCount, (unsigned)s_sEnv.psStorage->u32EvtCount);
    return 0;
}

static int xResolveLogIdx(scpi_t *psC, const scpi_val_t *psV, uint32_t u32Cnt, uint32_t *pu32Idx)
{
    if (!s_sEnv.psStorage || !s_sEnv.psStorage->bMounted) return -221;
    if (u32Cnt == 0U) {
        vScpiReply(psC, "EMPTY");
        return 1;
    }
    uint32_t u32Idx = bScpiGiven(psC, 0) ? (uint32_t)psV[0].i : (u32Cnt - 1U);
    if (u32Idx >= u32Cnt) return -222;
    *pu32Idx = u32Idx;
    return 0;
}

static int xCmdLogEvtQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    uint32_t u32Idx = 0U;
    int iR = xResolveLogIdx(psC, psV, s_sEnv.psStorage ? s_sEnv.psStorage->u32EvtCount : 0U, &u32Idx);
    if (iR != 0) return (iR > 0) ? 0 : iR;
    el15_evt_rec_t sEv;
    if (xEl15StorageReadEvent(s_sEnv.psStorage, u32Idx, &sEv) != 0) return -200;
    vScpiReply(psC, "%lu,%d,0x%04X", (unsigned long)sEv.u32Time_ms, (int)sEv.i16Code, (unsigned)sEv.u16FaultMask);
    return 0;
}

static void vFmtSignedFixed(char *pcBuf, size_t xCap, int32_t i32Val, uint32_t u32Div, uint8_t u8Dec)
{
    uint32_t u32Abs = (i32Val < 0) ? (0U - (uint32_t)i32Val) : (uint32_t)i32Val;
    const char *pcSgn = (i32Val < 0) ? "-" : "";
    if (u8Dec == 4U) {
        (void)snprintf(pcBuf, xCap, "%s%lu.%04lu", pcSgn, (unsigned long)(u32Abs / u32Div), (unsigned long)(u32Abs % u32Div));
    } else {
        (void)snprintf(pcBuf, xCap, "%s%lu.%02lu", pcSgn, (unsigned long)(u32Abs / u32Div), (unsigned long)(u32Abs % u32Div));
    }
}

static int xCmdLogSessQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    uint32_t u32Idx = 0U;
    int iR = xResolveLogIdx(psC, psV, s_sEnv.psStorage ? s_sEnv.psStorage->u32SessCount : 0U, &u32Idx);
    if (iR != 0) return (iR > 0) ? 0 : iR;
    el15_sess_rec_t sRec;
    if (xEl15StorageReadSession(s_sEnv.psStorage, u32Idx, &sRec) != 0) return -200;
    char acV[16], acI[16], acT[16];
    vFmtSignedFixed(acV, sizeof(acV), sRec.i32Volt_100uV, 10000UL, 4U);
    vFmtSignedFixed(acI, sizeof(acI), sRec.i32Curr_100uA, 10000UL, 4U);
    vFmtSignedFixed(acT, sizeof(acT), (int32_t)sRec.i16Temp_cC, 100UL, 2U);
    vScpiReply(psC, "%lu,%s,%s,%lu.%06lu,%lu.%06lu,%s,0x%02X",
               (unsigned long)sRec.u32Time_ms, acV, acI,
               (unsigned long)(sRec.u32Ah_uAh / 1000000UL), (unsigned long)(sRec.u32Ah_uAh % 1000000UL),
               (unsigned long)(sRec.u32Wh_uWh / 1000000UL), (unsigned long)(sRec.u32Wh_uWh % 1000000UL),
               acT, (unsigned)sRec.u8Flags);
    return 0;
}

static int xCmdLogClear(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)psV; (void)n;
    if (!s_sEnv.psStorage || !s_sEnv.psStorage->bMounted || (s_psCtrl && s_psCtrl->bLoadOn)) return -221;
    (void)xEl15StorageClearSession(s_sEnv.psStorage);
    (void)xEl15StorageClearEvents(s_sEnv.psStorage);
    return 0;
}

// C-09: Compile-time proof that max-page Tier 1 (32 samples) and Tier 2 (16 buckets) replies fit in scpiREPLY_MAX
_Static_assert(16U + el15TRAC_T1_PAGE_MAX * 28U < scpiREPLY_MAX, "TRAC:DATA? T1 max page must fit in scpiREPLY_MAX");
_Static_assert(16U + el15TRAC_T2_PAGE_MAX * 42U < scpiREPLY_MAX, "TRAC:DATA? T2 max page must fit in scpiREPLY_MAX");

static const el15_hist_t *psTraceSource(void)
{
    if (s_sEnv.bTraceFrozen && s_sEnv.psHistFreeze) {
        return s_sEnv.psHistFreeze;
    }
    return s_sEnv.psHist;
}

static int xCmdTracFreezeSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psC; (void)n;
    if (!s_sEnv.psHist) return -221;
    if (psV[0].i != 0) {
        if (!s_sEnv.psHistFreeze || s_sEnv.bOtaCommitReq ||
            (s_sEnv.pbPlotPaused && *s_sEnv.pbPlotPaused)) {
            return -221;
        }
        (void)bEl15HistCopy(s_sEnv.psHistFreeze, s_sEnv.psHist);
        s_sEnv.bTraceFrozen = true;
    } else {
        s_sEnv.bTraceFrozen = false;
    }
    return 0;
}

static int xCmdTracFreezeQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    vScpiReply(psC, "%d", s_sEnv.bTraceFrozen ? 1 : 0);
    return 0;
}

static int xCmdTracPoinQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    const el15_hist_t *psH = psTraceSource();
    if (!psH) return -221;
    if (!bScpiGiven(psC, 0)) {
        vScpiReply(psC, "%lu,%lu,%u,%u",
                   (unsigned long)psH->sRing.u32T1Count, (unsigned long)psH->sRing.u32T2Count,
                   (unsigned)el15HIST_T1_HZ, (unsigned)(el15HIST_T1_HZ / el15HIST_T2_DECIM));
    } else if (psV[0].i == 1) {
        vScpiReply(psC, "%lu", (unsigned long)psH->sRing.u32T1Count);
    } else {
        vScpiReply(psC, "%lu", (unsigned long)psH->sRing.u32T2Count);
    }
    return 0;
}

static int xCmdTracDataQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    const el15_hist_t *psH = psTraceSource();
    if (!psH) return -221;

    uint8_t  u8Tier     = bScpiGiven(psC, 0) ? (uint8_t)psV[0].i : 1U;
    uint32_t u32Start   = bScpiGiven(psC, 1) ? (uint32_t)psV[1].i : 0U;
    uint32_t u32MaxPage = (u8Tier == 1U) ? el15TRAC_T1_PAGE_MAX : el15TRAC_T2_PAGE_MAX;
    uint32_t u32Count   = bScpiGiven(psC, 2) ? (uint32_t)psV[2].i : u32MaxPage;
    if (u32Count < 1U || u32Count > u32MaxPage) return -222;

    uint32_t u32Total = (u8Tier == 1U) ? psH->sRing.u32T1Count : psH->sRing.u32T2Count;
    if (u32Start > u32Total) return -222;

    uint32_t u32Ret = u32Total - u32Start;
    if (u32Ret > u32Count) u32Ret = u32Count;
    if (u32Ret == 0U) {
        vScpiReply(psC, "%u,%lu,0,%lu", (unsigned)u8Tier, (unsigned long)u32Start, (unsigned long)u32Total);
        return 0;
    }

    vScpiReply(psC, "%u,%lu,%lu,%lu|",
               (unsigned)u8Tier, (unsigned long)u32Start, (unsigned long)u32Ret, (unsigned long)u32Total);
    for (uint32_t k = 0U; k < u32Ret; k++) {
        const char *pcSep = (k > 0U) ? ";" : "";
        if (u8Tier == 1U) {
            el15_hist_t1_t s1;
            if (!bEl15HistReadT1(psH, u32Start + k, &s1)) break;
            char acV[16], acI[16];
            vFmtSignedFixed(acV, sizeof(acV), s1.i32Volt_100uV, 10000UL, 4U);
            vFmtSignedFixed(acI, sizeof(acI), s1.i32Curr_100uA, 10000UL, 4U);
            vScpiReplyAdd(psC, "%s%s,%s", pcSep, acV, acI);
        } else {
            el15_hist_t2_t s2;
            if (!bEl15HistReadT2(psH, u32Start + k, &s2)) break;
            const uint16_t au16[6] = {
                s2.u16VMin_mV, s2.u16VMax_mV, s2.u16VAvg_mV,
                s2.u16IMin_mA, s2.u16IMax_mA, s2.u16IAvg_mA
            };
            for (uint8_t j = 0U; j < 6U; j++) {
                vScpiReplyAdd(psC, "%s%u.%03u", (j == 0U) ? pcSep : ",",
                              (unsigned)(au16[j] / 1000U), (unsigned)(au16[j] % 1000U));
            }
        }
    }
    return 0;
}

static bool bParseHex32(const char *p, uint32_t *pu32Out)
{
    if (!p) return false;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    size_t xLen = strlen(p);
    if (xLen != 8U && !(xLen == 1U && p[0] == '0')) return false;
    uint32_t u32Crc = 0U;
    for (size_t i = 0U; i < xLen; i++) {
        int d = xEl15HexNib(p[i]);
        if (d < 0) return false;
        u32Crc = (u32Crc << 4) | (uint32_t)d;
    }
    *pu32Out = u32Crc;
    return true;
}

static __attribute__((noinline)) bool bOtaReady(const scpi_t *psC)
{
    return bChanIsUsb(psC) && s_sEnv.psOta != NULL;
}

static int xCmdOtaBeg(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bOtaReady(psC) || !psV[1].s) return -221;
    uint32_t u32Crc = 0U;
    if ((uint32_t)psV[0].i < el15OTA_MIN_BYTES || !bParseHex32(psV[1].s, &u32Crc)) return -222;
    s_sEnv.bOtaCommitReq = false;
    s_bDiagActivity      = true;
    return (xEl15OtaBegin(s_sEnv.psOta, s_psCtrl, (uint32_t)psV[0].i, u32Crc) == 0) ? 0 : -221;
}

static int xCmdOtaData(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bOtaReady(psC) || !psV[0].s) return -221;
    s_bDiagActivity = true;
    return (xEl15OtaWriteHex(s_sEnv.psOta, psV[0].s) == 0) ? 0 : -221;
}

static int xCmdOtaPosQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bOtaReady(psC)) return -221;
    vScpiReply(psC, "%u", (unsigned)s_sEnv.psOta->u32Received);
    return 0;
}

static int xCmdOtaVerQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bOtaReady(psC)) return -221;
    s_bDiagActivity = true;
    vScpiReply(psC, "%d", (xEl15OtaVerify(s_sEnv.psOta) == 0) ? 1 : 0);
    return 0;
}

static int xCmdOtaStatQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bOtaReady(psC)) return -221;
    static const char *const apcSt[] = { "IDLE", "STAGING", "VERIFIED", "ERROR" };
    vScpiReply(psC, "%s,%u,%u", apcSt[s_sEnv.psOta->eState],
               (unsigned)s_sEnv.psOta->u32Received, (unsigned)s_sEnv.psOta->u32ExpectedSize);
    return 0;
}

static int xCmdOtaAbort(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bOtaReady(psC)) return -221;
    vEl15OtaAbort(s_sEnv.psOta);
    s_sEnv.bOtaCommitReq = false;
    return 0;
}

static int xCmdOtaCommit(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bOtaReady(psC) || !bEl15OtaCanCommit(s_sEnv.psOta, s_psCtrl)) return -221;
    s_bDiagActivity      = true;
    s_sEnv.bOtaCommitReq = true;
    return 0;
}

_Static_assert(el15WEB_READ_MAX * 2U + 4U < scpiREPLY_MAX, "SYST:WEB:READ? reply must fit in scpiREPLY_MAX");

static __attribute__((noinline)) int xWebWriteGate(const scpi_t *psC, bool bNeedStage)
{
    if (!bChanIsUsb(psC)) return -200; // P1: USB-CDC only (reject BLE)
    if (!s_psCtrl || !s_psCtrl->bDiagUnlocked || s_psCtrl->bLoadOn ||
        !s_sEnv.psStorage || !s_sEnv.psStorage->bMounted ||
        (s_sEnv.psOta && s_sEnv.psOta->eState != el15OTA_IDLE) ||
        (bNeedStage && !s_sEnv.psStorage->bWebStaging)) {
        return -221;
    }
    s_bDiagActivity = true;
    return 0;
}

static int xCmdWebInfoQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    uint32_t u32Sz  = (s_sEnv.psStorage && s_sEnv.psStorage->bMounted) ? s_sEnv.psStorage->u32WebSize  : 0U;
    uint32_t u32Crc = (u32Sz > 0U) ? s_sEnv.psStorage->u32WebCrc32 : 0U;
    vScpiReply(psC, "%lu,%08lX,%s", (unsigned long)u32Sz, (unsigned long)u32Crc, EL15_FW_VERSION);
    return 0;
}

static int xCmdWebReadQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!psC || !psC->pfWrite || !s_sEnv.psStorage || !s_sEnv.psStorage->bMounted ||
        (s_sEnv.psOta && s_sEnv.psOta->eState != el15OTA_IDLE)) {
        return -221;
    }
    uint8_t au8Bin[el15WEB_READ_MAX];
    int iGot = xEl15StorageWebRead(s_sEnv.psStorage, (uint32_t)psV[0].i, au8Bin, (uint32_t)psV[1].i);
    if (iGot <= 0) return -222;
    static const char kHex[] = "0123456789ABCDEF";
    char acHex[el15WEB_READ_MAX * 2U + 1U];
    for (int i = 0; i < iGot; i++) {
        acHex[i * 2]     = kHex[au8Bin[i] >> 4];
        acHex[i * 2 + 1] = kHex[au8Bin[i] & 0x0FU];
    }
    acHex[iGot * 2] = '\n';
    psC->pfWrite(acHex, iGot * 2 + 1, psC->pvUd);
    psC->bReplied = true;
    return 0;
}

static int xCmdWebBeg(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    int iG = xWebWriteGate(psC, false);
    if (iG != 0) return iG;
    uint32_t u32Crc = 0U;
    if (!bParseHex32(psV[1].s, &u32Crc)) return -222;
    return (xEl15StorageWebBegin(s_sEnv.psStorage, (uint32_t)psV[0].i, u32Crc) == 0) ? 0 : -222;
}

static int xCmdWebData(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    int iG = xWebWriteGate(psC, true);
    if (iG != 0) return iG;
    uint8_t au8Bin[el15WEB_CHUNK_MAX];
    int iN = xEl15HexDecode(psV[0].s, au8Bin, (uint32_t)sizeof(au8Bin));
    if (iN <= 0) return -222;
    return (xEl15StorageWebWrite(s_sEnv.psStorage, au8Bin, (uint32_t)iN) == 0) ? 0 : -200;
}

static int xCmdWebFin(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    int iG = xWebWriteGate(psC, true);
    if (iG != 0) return iG;
    return (xEl15StorageWebFinish(s_sEnv.psStorage) == 0) ? 0 : -200;
}

static int xCmdFanPwmSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bUsbDiagMutateOk(psC)) return -221;
    s_bDiagActivity         = true;
    s_sEnv.i8FanPwmOverride = (int8_t)psV[0].i;
    return 0;
}

static int xCmdFanPwmQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    vScpiReply(psC, "%d", (int)s_sEnv.i8FanPwmOverride);
    return 0;
}

static const scpi_cmd_t k_asEl15Cmds[];
static size_t xEl15CmdCount(void);

static bool bStrCaseContains(const char *pcHay, const char *pcNeedle)
{
    if (!pcNeedle || !pcNeedle[0]) return true;
    if (!pcHay) return false;
    for (const char *h = pcHay; *h; h++) {
        const char *a = h;
        const char *b = pcNeedle;
        while (*a && *b) {
            char ca = (*a >= 'a' && *a <= 'z') ? (char)(*a - 32) : *a;
            char cb = (*b >= 'a' && *b <= 'z') ? (char)(*b - 32) : *b;
            if (ca != cb) break;
            a++; b++;
        }
        if (*b == '\0') return true;
    }
    return false;
}

static bool bCmdMatchesFilter(const char *pcPath, const char *pcFilt)
{
    if (!pcFilt || !pcFilt[0]) return true;
    if (bStrCaseContains(pcPath, pcFilt)) return true;
    // Also match SCPI short-form (uppercase + ':' + '*', stripping lowercase and '[' ']')
    char acShort[64];
    size_t j = 0U;
    for (size_t i = 0U; pcPath[i] && j + 1U < sizeof(acShort); i++) {
        char ch = pcPath[i];
        if ((ch >= 'A' && ch <= 'Z') || ch == ':' || ch == '*') {
            acShort[j++] = ch;
        }
    }
    acShort[j] = '\0';
    return bStrCaseContains(acShort, pcFilt);
}

static int xCmdHelpSyntQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!psC || !psC->pfWrite) return -221;
    const char *pcFilt = (bScpiGiven(psC, 0) && psV[0].s && psV[0].s[0]) ? psV[0].s : NULL;
    static const char *const apcT[] = { "", "INT", "REAL", "BOOL", "KW", "STR", "CLIST" };
    char acLine[192];
    size_t xCnt = xEl15CmdCount();
    bool bAny = false;
    for (size_t i = 0U; i < xCnt; i++) {
        const scpi_cmd_t *c = &k_asEl15Cmds[i];
        if (!bCmdMatchesFilter(c->pcPath, pcFilt)) continue;
        int k = snprintf(acLine, sizeof(acLine), "%s", c->pcPath);
        if (c->pfSet && c->nSet > 0U && c->psSet) {
            for (uint8_t p = 0U; p < c->nSet && k < (int)sizeof(acLine) - 24; p++) {
                const scpi_par_t *pr = &c->psSet[p];
                const char *pcTy = (pr->Type < 7U) ? apcT[pr->Type] : "?";
                k += snprintf(acLine + k, sizeof(acLine) - (size_t)k, "%s<%s:%s>",
                              (p == 0U) ? " " : ",", pr->pcName ? pr->pcName : "v", pcTy);
            }
        }
        if (c->pfQry && k < (int)sizeof(acLine) - 8) {
            k += snprintf(acLine + k, sizeof(acLine) - (size_t)k, "%s?", c->pfSet ? " | " : "");
        }
        if (c->pcHelp && k < (int)sizeof(acLine) - 10) {
            k += snprintf(acLine + k, sizeof(acLine) - (size_t)k, " ; %s", c->pcHelp);
        }
        if (k >= (int)sizeof(acLine) - 1) k = (int)sizeof(acLine) - 2;
        acLine[k++] = '\n';
        psC->pfWrite(acLine, k, psC->pvUd);
        bAny = true;
    }
    if (!bAny) {
        const char *pcNone = "NO MATCH\n";
        psC->pfWrite(pcNone, (int)strlen(pcNone), psC->pvUd);
    }
    psC->bReplied = true;
    return 0;
}

static int xCmdHelpTopQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    uint8_t u8Cnt = u8El15HelpTopicCount();
    vScpiReply(psC, "%u", (unsigned)u8Cnt);
    for (uint8_t i = 0U; i < u8Cnt; i++) {
        const el15_help_topic_t *t = psEl15HelpTopic(i);
        if (t) vScpiReplyAdd(psC, ",\"%s:%s\"", t->pcId, t->pcTitle);
    }
    return 0;
}

static int xCmdHelpTopicQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bScpiGiven(psC, 0) || !psV[0].s || !psV[0].s[0]) {
        return xCmdHelpTopQry(psC, psV, 0);
    }
    int iIdx = iEl15HelpFindTopic(psV[0].s);
    if (iIdx < 0) return -224;
    int32_t i32Start = bScpiGiven(psC, 1) ? psV[1].i : 0;
    if (i32Start < 0) return -222;

    bool bDiag = s_psCtrl ? s_psCtrl->bDiagUnlocked : false;
    const el15_help_topic_t *t = psEl15HelpTopic((uint8_t)iIdx);
    uint8_t u8Total = u8El15HelpVisibleCount((uint8_t)iIdx, bDiag);

    // Pack up to 245 chars per PyVISA-safe line matching ate-atorch-t3-open SYSTem:HELP?
    char acLines[220];
    size_t xPos = 0U;
    uint8_t u8Ret = 0U;
    if (i32Start < (int32_t)u8Total) {
        for (uint8_t l = (uint8_t)i32Start; l < u8Total; l++) {
            char acLn[el15HELP_LINE_BUF_SZ];
            size_t xLen = xEl15HelpVisibleLine((uint8_t)iIdx, bDiag, l, NULL, acLn, sizeof(acLn));
            if (xLen == 0U) break;
            if (xPos + 1U + xLen >= sizeof(acLines)) {
                if (u8Ret == 0U) {
                    size_t xFit = sizeof(acLines) - 2U;
                    acLines[xPos++] = '|';
                    memcpy(acLines + xPos, acLn, xFit);
                    xPos += xFit;
                    u8Ret++;
                }
                break;
            }
            acLines[xPos++] = '|';
            memcpy(acLines + xPos, acLn, xLen);
            xPos += xLen;
            u8Ret++;
        }
    }
    acLines[xPos] = '\0';
    vScpiReply(psC, "%s,%ld,%u,%u%s", t->pcId, (long)i32Start, (unsigned)u8Ret, (unsigned)u8Total, acLines);
    return 0;
}

static int xCmdHelpJsonQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!psC || !psC->pfWrite) return -221;
    (void)xScpiDumpJson(psC->pfWrite, psC->pvUd);
    psC->bReplied = true;
    return 0;
}

static int xCmdDiagHwQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bChanIsUsb(psC)) return -221;
    if (!s_sEnv.psDiag) {
        vScpiReply(psC, "0x000000,0,0x000,-1,0,0,0,0,0,0,0x0FFF0000");
        return 0;
    }
    const el15_hw_diag_t *d = s_sEnv.psDiag;
    vScpiReply(psC, "0x%06X,%u,0x%03X,%d,%u,%ld,%ld,%u,%ld,%u,0x%08X",
               (unsigned)d->u32LcdId, (unsigned)d->u8AdcType, (unsigned)d->u16KeyMask,
               (int)d->i8LastKey, (unsigned)d->u16Adc2Raw,
               (long)d->i32AdcCh0, (long)d->i32AdcCh1, (unsigned)d->u8BtPb8,
               (long)d->i32AdcCh2, (unsigned)d->u8PolPb9, (unsigned)d->u32DacDual);
    return 0;
}

static int xCmdDiagCalQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bChanIsUsb(psC)) return -221;
    uint8_t u8Flags = s_sEnv.psDiag ? s_sEnv.psDiag->u8CalFlags : 0U;
    uint8_t u8Adc   = s_sEnv.psDiag ? s_sEnv.psDiag->u8AdcType  : 0U;
    vScpiReply(psC, "%u,%u,%u,%u",
               (unsigned)((u8Flags >> 0) & 1U),
               (unsigned)((u8Flags >> 1) & 1U),
               (unsigned)((u8Flags >> 2) & 1U),
               (unsigned)u8Adc);
    return 0;
}

static int xCmdDiagKeySet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bUsbDiagMutateOk(psC)) return -221;
    int32_t i32Code = psV[0].i;
    if (i32Code == 9) return -222;
    s_bDiagActivity = true;
    if (s_sEnv.pfDiagKey) {
        s_sEnv.pfDiagKey((uint8_t)i32Code, s_sEnv.pvDiagKeyUd);
    }
    return 0;
}

static int xCmdDiagScrSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bUsbDiagMutateOk(psC)) return -221;
    s_bDiagActivity = true;
    if (s_sEnv.pfDiagScr) {
        s_sEnv.pfDiagScr((uint8_t)psV[0].i, s_sEnv.pvDiagScrUd);
    }
    return 0;
}

static int xCmdDiagFltSet(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bUsbDiagMutateOk(psC)) return -221;
    s_bDiagActivity = true;
    uint16_t u16Mask = (uint16_t)psV[0].i;
    if (u16Mask == 0U) {
        vEl15SafetyClearInjected(&s_psCtrl->sSafety);
        vEl15SafetyClear(&s_psCtrl->sSafety);
    } else {
        (void)xEl15CtrlSetLoad(s_psCtrl, false); // P1: always force load OFF before fault latch
        vEl15SafetyInject(&s_psCtrl->sSafety, u16Mask);
    }
    return 0;
}

#if EL15_ENABLE_PERF
_Static_assert((el15PERF_COUNT * 64U) < scpiREPLY_MAX, "DIAG:PERF? all-bucket reply must fit in scpiREPLY_MAX");

static void vAppendPerfBucket(scpi_t *psC, uint8_t u8Idx, bool bFirst)
{
    const el15_perf_bucket_t *psB = psEl15PerfGet((el15_perf_id_e)u8Idx);
    const char *pcName = pcEl15PerfName((el15_perf_id_e)u8Idx);
    if (!psB) return;
    if (bFirst) {
        vScpiReply(psC, "%u,%s,%lu,%lu,%lu,%08lx%08lx",
                   (unsigned)u8Idx, pcName,
                   (unsigned long)psB->u32Count, (unsigned long)psB->u32MinCyc, (unsigned long)psB->u32MaxCyc,
                   (unsigned long)psB->u32SumHi, (unsigned long)psB->u32SumLo);
    } else {
        vScpiReplyAdd(psC, ";%u,%s,%lu,%lu,%lu,%08lx%08lx",
                      (unsigned)u8Idx, pcName,
                      (unsigned long)psB->u32Count, (unsigned long)psB->u32MinCyc, (unsigned long)psB->u32MaxCyc,
                      (unsigned long)psB->u32SumHi, (unsigned long)psB->u32SumLo);
    }
}

static int xCmdDiagPerfQry(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)n;
    if (!bChanIsUsb(psC)) return -221;
    if (bScpiGiven(psC, 0)) {
        vAppendPerfBucket(psC, (uint8_t)psV[0].i, true);
    } else {
        for (uint8_t i = 0U; i < (uint8_t)el15PERF_COUNT; i++) {
            vAppendPerfBucket(psC, i, i == 0U);
        }
    }
    return 0;
}

static int xCmdDiagPerfReset(scpi_t *psC, const scpi_val_t *psV, int n)
{
    (void)psV; (void)n;
    if (!bUsbDiagMutateOk(psC)) return -221;
    s_bDiagActivity = true;
    vEl15PerfReset();
    return 0;
}
#endif

// ###################################### table ##################################################

#define EL15_CMD(path, flg, pset, nset, fset, pqry, nqry, fqry, hlp) \
    { (path), (pset), (fset), (pqry), (fqry), (hlp), (flg), (nset), (nqry) }

static const scpi_cmd_t k_asEl15Cmds[] = {
    EL15_CMD("*SAV",                                   0, k_asParSlot,    1, xCmdSav,        NULL, 0, NULL,           "Save state slot 0..9"),
    EL15_CMD("*RCL",                                   0, k_asParSlot,    1, xCmdRcl,        NULL, 0, NULL,           "Recall state slot 0..9"),
    EL15_CMD("*TRG",                                   0, NULL,      0, xCmdTrigImm,    NULL, 0, NULL,           "Trigger TRAN"),
    EL15_CMD("TRIGger[:IMMediate]",                    0, NULL,      0, xCmdTrigImm,    NULL, 0, NULL,           "Trigger TRAN"),
    EL15_CMD("MEMory:NSTates",                         0, NULL,      0, NULL,           NULL, 0, xCmdMemNst,    "Number of *SAV/*RCL slots"),

    EL15_CMD("INPut[:STATe]",                          0, k_asParBool,    1, xCmdInpSet,    NULL, 0, xCmdInpQry,    "Load input ON/OFF"),
    EL15_CMD("OUTPut[:STATe]",                         0, k_asParBool,    1, xCmdInpSet,    NULL, 0, xCmdInpQry,    "Alias for INPut:STATe"),
    EL15_CMD("INPut:PROTection:CLEar",                 0, NULL,      0, xCmdProtClear, NULL, 0, NULL,           "Clear latched protection faults"),
    EL15_CMD("INPut:PROTection:TRIPped",               0, NULL,      0, NULL,           NULL, 0, xCmdProtTripped,"Query if any fault is latched"),

    EL15_CMD("[SOURce:]FUNCtion",                      0, k_asParFunc,    1, xCmdFuncSet,   NULL, 0, xCmdFuncQry,   "CC/CV/CR/CP mode"),
    EL15_CMD("[SOURce:]FUNCtion:MODE",                 0, k_asParMode,    1, xCmdModeSet,   NULL, 0, xCmdModeQry,   "FIX/BATT/DCR/TRAN/LIST"),

    EL15_CMD("[SOURce:]CURRent[:LEVel][:IMMediate][:AMPLitude]",    0, k_asParCurr, 1, xCmdCurrSet, NULL, 0, xCmdCurrQry, "CC setpoint (A)"),
    EL15_CMD("[SOURce:]VOLTage[:LEVel][:IMMediate][:AMPLitude]",    0, k_asParVolt, 1, xCmdVoltSet, NULL, 0, xCmdVoltQry, "CV setpoint (V)"),
    EL15_CMD("[SOURce:]RESistance[:LEVel][:IMMediate][:AMPLitude]", 0, k_asParRes,  1, xCmdResSet,  NULL, 0, xCmdResQry,  "CR setpoint (ohm)"),
    EL15_CMD("[SOURce:]POWer[:LEVel][:IMMediate][:AMPLitude]",      0, k_asParPow,  1, xCmdPowSet,  NULL, 0, xCmdPowQry,  "CP setpoint (W)"),

    EL15_CMD("[SOURce:]VOLTage:PROTection[:LEVel]",    0, k_asParOvp,     1, xCmdOvpSet,    NULL, 0, xCmdOvpQry,    "OVP level (V)"),
    EL15_CMD("[SOURce:]CURRent:PROTection[:LEVel]",    0, k_asParOcp,     1, xCmdOcpSet,    NULL, 0, xCmdOcpQry,    "OCP level (A)"),
    EL15_CMD("[SOURce:]POWer:PROTection[:LEVel]",      0, k_asParOpp,     1, xCmdOppSet,    NULL, 0, xCmdOppQry,    "OPP level (W)"),
    EL15_CMD("SYSTem:TEMPerature:PROTection[:LEVel]",  0, k_asParOtp,     1, xCmdOtpSet,    NULL, 0, xCmdOtpQry,    "OTP level (C)"),
    EL15_CMD("[SOURce:]VOLTage:OFF",                   0, k_asParUvp,     1, xCmdUvpSet,    NULL, 0, xCmdUvpQry,    "UVP cutoff (V, 0=off)"),

    EL15_CMD("[SOURce:]VOLTage:PROTection:TRIPped",    0, NULL,      0, NULL,           NULL, 0, xCmdOvpTrip,   "OVP tripped?"),
    EL15_CMD("[SOURce:]CURRent:PROTection:TRIPped",    0, NULL,      0, NULL,           NULL, 0, xCmdOcpTrip,   "OCP tripped?"),
    EL15_CMD("[SOURce:]POWer:PROTection:TRIPped",      0, NULL,      0, NULL,           NULL, 0, xCmdOppTrip,   "OPP tripped?"),
    EL15_CMD("SYSTem:TEMPerature:PROTection:TRIPped",  0, NULL,      0, NULL,           NULL, 0, xCmdOtpTrip,   "OTP tripped?"),

    EL15_CMD("[SOURce:]VOLTage:SENSe[:SOURce]",        0, k_asParSense,   1, xCmdSenseSet,  NULL, 0, xCmdSenseQry,  "INT (2-wire) / EXT (XT30 4-wire)"),
    EL15_CMD("[SOURce:]BATTery:LEVel",                 0, k_asParCurr,    1, xCmdBattSet,   NULL, 0, xCmdBattQry,   "Battery discharge current (A)"),
    EL15_CMD("[SOURce:]BATTery:CUToff",                0, k_asParBCut,    1, xCmdBCutSet,   NULL, 0, xCmdBCutQry,   "Battery cutoff voltage (V)"),
    EL15_CMD("[SOURce:]DCR:I1",                        0, k_asParDcrI,   1, xCmdDcrI1Set, NULL, 0, xCmdDcrI1Qry, "DCR low pulse I1 (A)"),
    EL15_CMD("[SOURce:]DCR:I2",                        0, k_asParDcrI,   1, xCmdDcrI2Set, NULL, 0, xCmdDcrI2Qry, "DCR high pulse I2 (A)"),
    EL15_CMD("[SOURce:]TRANsient:MODE",                0, k_asParTMode,   1, xCmdTranModeSet,NULL, 0, xCmdTranModeQry,"TRAN mode"),
    EL15_CMD("[SOURce:]TRANsient:ALEVel",              0, k_asParTALev,   1, xCmdTranASet,   NULL, 0, xCmdTranAQry,   "TRAN lvl A (A)"),
    EL15_CMD("[SOURce:]TRANsient:BLEVel",              0, k_asParTBLev,   1, xCmdTranBSet,   NULL, 0, xCmdTranBQry,   "TRAN lvl B (A)"),
    EL15_CMD("[SOURce:]TRANsient:FREQuency",           0, k_asParTFreq,   1, xCmdTranFreqSet,NULL, 0, xCmdTranFreqQry,"TRAN freq (Hz)"),
    EL15_CMD("[SOURce:]TRANsient:DCYCle",              0, k_asParTDuty,   1, xCmdTranDutySet,NULL, 0, xCmdTranDutyQry,"TRAN duty (%)"),
    EL15_CMD("[SOURce:]TRANsient:PWIDth",              0, k_asParTPwid,   1, xCmdTranPwSet,  NULL, 0, xCmdTranPwQry,  "TRAN width (s)"),
    EL15_CMD("[SOURce:]TRANsient:STATe",               0, NULL,      0, NULL,           NULL, 0, xCmdTranStatQry,"TRAN state"),
    EL15_CMD("[SOURce:]TIMer[:LEVel]",                 0, k_asParTimDur, 1, xCmdTimSet,     NULL, 0, xCmdTimQry,     "Auto-stop timer (s)"),
    EL15_CMD("[SOURce:]TIMer:REMaining",               0, NULL,      0, NULL,           NULL, 0, xCmdTimRemQry,  "Timer remaining (s)"),
    EL15_CMD("[SOURce:]LIST:COUNt",                    0, k_asParLCnt,    1, xCmdListCntSet, NULL, 0, xCmdListCntQry, "LIST steps 1..16"),
    EL15_CMD("[SOURce:]LIST:STEP",                     0, k_asParLStepS, 4, xCmdListStepSet,k_asParLStepQ,1,xCmdListStepQry,"LIST step cfg"),
    EL15_CMD("[SOURce:]LIST:REPeat",                   0, k_asParLRep,    1, xCmdListRepSet, NULL, 0, xCmdListRepQry, "LIST repeats (0=inf)"),
    EL15_CMD("[SOURce:]LIST:STATe",                    0, NULL,      0, NULL,           NULL, 0, xCmdListStatQry,"LIST status"),

    EL15_CMD("MEASure[:SCALar][:VOLTage][:DC]",        0, NULL,      0, NULL,           NULL, 0, xCmdMeasV,     "Measured voltage (V)"),
    EL15_CMD("MEASure[:SCALar]:CURRent[:DC]",          0, NULL,      0, NULL,           NULL, 0, xCmdMeasI,     "Measured current (A)"),
    EL15_CMD("MEASure[:SCALar]:POWer[:DC]",            0, NULL,      0, NULL,           NULL, 0, xCmdMeasP,     "Measured power (W)"),
    EL15_CMD("MEASure[:SCALar]:RESistance[:DC]",       0, NULL,      0, NULL,           NULL, 0, xCmdMeasR,     "Measured resistance (ohm)"),
    EL15_CMD("MEASure:AHOur",                          0, NULL,      0, NULL,           NULL, 0, xCmdMeasAh,    "Measured capacity (Ah)"),
    EL15_CMD("MEASure:WHOur",                          0, NULL,      0, NULL,           NULL, 0, xCmdMeasWh,    "Measured energy (Wh)"),
    EL15_CMD("MEASure:ETIMe",                          0, NULL,      0, NULL,           NULL, 0, xCmdMeasEt,    "Elapsed load time (s)"),
    EL15_CMD("MEASure:DCResistance",                   0, NULL,      0, NULL,           NULL, 0, xCmdMeasDcr,   "Internal resistance (ohm)"),

    EL15_CMD("FETCh[:SCALar][:VOLTage][:DC]",          0, NULL,      0, NULL,           NULL, 0, xCmdMeasV,     "Cached voltage (V)"),
    EL15_CMD("FETCh[:SCALar]:CURRent[:DC]",            0, NULL,      0, NULL,           NULL, 0, xCmdMeasI,     "Cached current (A)"),
    EL15_CMD("FETCh[:SCALar]:POWer[:DC]",              0, NULL,      0, NULL,           NULL, 0, xCmdMeasP,     "Cached power (W)"),
    EL15_CMD("FETCh[:SCALar]:RESistance[:DC]",         0, NULL,      0, NULL,           NULL, 0, xCmdMeasR,     "Cached resistance (ohm)"),
    EL15_CMD("FETCh:AHOur",                            0, NULL,      0, NULL,           NULL, 0, xCmdMeasAh,    "Cached capacity (Ah)"),
    EL15_CMD("FETCh:WHOur",                            0, NULL,      0, NULL,           NULL, 0, xCmdMeasWh,    "Cached energy (Wh)"),
    EL15_CMD("FETCh:ETIMe",                            0, NULL,      0, NULL,           NULL, 0, xCmdMeasEt,    "Cached elapsed time (s)"),
    EL15_CMD("FETCh:DCResistance",                     0, NULL,      0, NULL,           NULL, 0, xCmdMeasDcr,   "Cached DCR (ohm)"),

    EL15_CMD("SYSTem:MEASure[:SCALar]:TEMPerature[:THERmistor][:DC]", 0, NULL, 0, NULL, NULL, 0, xCmdTempQry,   "Heatsink temp (C)"),
    EL15_CMD("SYSTem:FAN:SPEed",                       0, NULL,      0, NULL,           NULL, 0, xCmdFanQry,    "Fan step 0..5"),
    EL15_CMD("SYSTem:FAN:PWM",                         0, k_asParFanPwm,  1, xCmdFanPwmSet,  NULL, 0, xCmdFanPwmQry,  "Fan PWM override (-1/0..100%)"),
    EL15_CMD("SYSTem:POWer:ECO",                       0, k_asParBool,    1, xCmdPowEcoSet,  NULL, 0, xCmdPowEcoQry,  "Idle WFI & fan soft-start"),
    EL15_CMD("SYSTem:REMote",                          0, NULL,      0, xCmdRem,        NULL, 0, NULL,           "Lock keypad"),
    EL15_CMD("SYSTem:RWLock",                          0, NULL,      0, xCmdRem,        NULL, 0, NULL,           "Lock keypad (alias)"),
    EL15_CMD("SYSTem:LOCal",                           0, NULL,      0, xCmdLoc,        NULL, 0, NULL,           "Unlock keypad"),

    EL15_CMD("SYSTem:COMMunicate:BLE:ENABle",          0, k_asParBool,    1, xCmdBleEnSet,  NULL, 0, xCmdBleEnQry,  "BT enable"),
    EL15_CMD("SYSTem:COMMunicate:BLE:NAME",            0, k_asParBleName, 1, xCmdBleNmSet,  NULL, 0, xCmdBleNmQry,  "BT name (1..9 ch)"),
    EL15_CMD("SYSTem:COMMunicate:BT:FAILsafe",         0, k_asParBool,    1, xCmdBtFailSet, NULL, 0, xCmdBtFailQry, "Load OFF on link drop"),
    EL15_CMD("SYSTem:LOCK:REQuest",                    0, NULL,      0, NULL,            NULL, 0, xCmdLockReqQry,"Acquire control lease"),
    EL15_CMD("SYSTem:LOCK:RELease",                    0, NULL,      0, xCmdLockRel,    NULL, 0, NULL,            "Release control lease"),
    EL15_CMD("SYSTem:LOCK:OWNer",                      0, NULL,      0, NULL,            NULL, 0, xCmdLockOwnQry,"Lease owner (NONE/USB/BT)"),
    EL15_CMD("SYSTem:DIAGnostic",                      0, k_asParBool,    1, xCmdDiagSet,    NULL, 0, xCmdDiagQry,    "DIAG unlock (USB)"),
    EL15_CMD("SYSTem:DFU",                             0, NULL,      0, xCmdDfuSet,     NULL, 0, NULL,            "Reboot to DFU (hold Gear)"),
    EL15_CMD("SYSTem:BOOT:MODE",                       0, k_asParBoot,    1, xCmdBootSet,     NULL, 0, xCmdBootQry,     "Boot screen"),
    EL15_CMD("SYSTem:HELP",                            0, NULL,      0, NULL,            k_asParHelpQ,  2, xCmdHelpTopicQry,"Paged help [topic[,line]]"),
    EL15_CMD("SYSTem:HELP:TOPics",                     0, NULL,      0, NULL,            NULL,     0, xCmdHelpTopQry,  "9 help topics"),
    EL15_CMD("SYSTem:HELP:SYNTax",                     0, NULL,      0, NULL,            k_asParOptStr, 1, xCmdHelpSyntQry, "Syntax [filter]"),
    EL15_CMD("SYSTem:HELP:JSON",                       0, NULL,      0, NULL,            NULL, 0, xCmdHelpJsonQry,  "Command table JSON"),
    EL15_CMD("PROFile:LOAD",                           0, k_asParPSlot,   1, xCmdProfLoad,    NULL, 0, NULL,            "Load profile 0..7"),
    EL15_CMD("PROFile:SAVe",                           0, k_asParPSav,    2, xCmdProfSave,    NULL, 0, NULL,            "Save profile 0..7 [name]"),
    EL15_CMD("PROFile:DELete",                         0, k_asParPDel,    1, xCmdProfDel,     NULL, 0, NULL,            "Delete profile 1..7"),
    EL15_CMD("PROFile:LIST",                           0, NULL,      0, NULL,            NULL, 0, xCmdProfListQry, "List profiles"),
    EL15_CMD("PROFile:ACTive",                         0, NULL,      0, NULL,            NULL, 0, xCmdProfActQry,  "Active profile"),
    EL15_CMD("DISPlay:BRIGhtness",                     0, k_asParBrig,    1, xCmdDispBrigSet, NULL, 0, xCmdDispBrigQry, "LCD brightness 1..10"),
    EL15_CMD("DISPlay:DIM:LEVel",                      0, k_asParDimLvl,  1, xCmdDispDimLvlSet, NULL, 0, xCmdDispDimLvlQry,"Dim level 0..10"),
    EL15_CMD("DISPlay:SAVer:TIMe",                     0, k_asParTimS,   1, xCmdDispSavTimSet, NULL, 0, xCmdDispSavTimQry,"Saver timeout (s)"),
    EL15_CMD("DISPlay:STATe",                          0, NULL,      0, NULL,            NULL, 0, xCmdDispStatQry, "Display state & PWM%"),
    EL15_CMD("DISPlay:PLOT:WINDow",                    0, k_asParWinS,   1, xCmdPlotWinSet,  NULL, 0, xCmdPlotWinQry,  "Plot window (s)"),
    EL15_CMD("DISPlay:TEXT[:DATA]",                    0, k_asParDispText, 3, xCmdDispTextSet, NULL, 0, xCmdDispTextQry, "Popup text[,s[,beep]]"),
    EL15_CMD("DISPlay:TEXT:CLEar",                     0, NULL,          0, xCmdDispTextClr, NULL, 0, NULL,            "Close popup"),
    EL15_CMD("SENSe:SAMPling:RATE",                    0, k_asParRate,    1, xCmdRateSet,     NULL, 0, xCmdRateQry,     "ADC rate (40..2000 SPS)"),
    EL15_CMD("DATA:LOG:COUNt",                         0, NULL,      0, NULL,            NULL, 0, xCmdLogCountQry, "Session,event counts"),
    EL15_CMD("DATA:LOG:EVENt",                         0, NULL,      0, NULL,            k_asParLogIdx, 1, xCmdLogEvtQry, "Read event [idx]"),
    EL15_CMD("DATA:LOG:SESSion",                       0, NULL,      0, NULL,            k_asParLogIdx, 1, xCmdLogSessQry,"Read session [idx]"),
    EL15_CMD("DATA:LOG:CLEar",                         0, NULL,      0, xCmdLogClear,    NULL, 0, NULL,            "Clear logs"),
    EL15_CMD("TRACe:FREEze",                           0, k_asParBool,    1, xCmdTracFreezeSet, NULL, 0, xCmdTracFreezeQry, "Freeze history snapshot"),
    EL15_CMD("TRACe:POINts",                           0, NULL,      0, NULL,            k_asParTracTier, 1, xCmdTracPoinQry, "History counts [1|2]"),
    EL15_CMD("TRACe:DATA",                             0, NULL,      0, NULL,            k_asParTracData, 3, xCmdTracDataQry, "Paged trace [tier[,start[,cnt]]]"),
    EL15_CMD("SYSTem:OTA:BEGin",                       0, k_asParStageBeg, 2, xCmdOtaBeg,    NULL, 0, NULL,            "OTA begin (USB+DIAG)"),
    EL15_CMD("SYSTem:OTA:DATA",                        0, k_asParHexStr,  1, xCmdOtaData,     NULL, 0, NULL,            "OTA hex chunk (USB)"),
    EL15_CMD("SYSTem:OTA:POSition",                    0, NULL,      0, NULL,            NULL, 0, xCmdOtaPosQry,   "OTA offset (USB)"),
    EL15_CMD("SYSTem:OTA:VERify",                      0, NULL,      0, NULL,            NULL, 0, xCmdOtaVerQry,   "OTA verify (USB)"),
    EL15_CMD("SYSTem:OTA:STATus",                      0, NULL,      0, NULL,            NULL, 0, xCmdOtaStatQry,  "OTA status (USB)"),
    EL15_CMD("SYSTem:OTA:ABORt",                       0, NULL,      0, xCmdOtaAbort,    NULL, 0, NULL,            "OTA abort (USB)"),
    EL15_CMD("SYSTem:OTA:COMMit",                      0, NULL,      0, xCmdOtaCommit,   NULL, 0, NULL,            "OTA commit (USB+DIAG)"),
    EL15_CMD("SYSTem:WEB:INFO",                        0, NULL,      0, NULL,            NULL, 0, xCmdWebInfoQry,  "Web info"),
    EL15_CMD("SYSTem:WEB:READ",                        0, NULL,      0, NULL,            k_asParWebRd, 2, xCmdWebReadQry,"Web read"),
    EL15_CMD("SYSTem:WEB:BEGin",                       0, k_asParStageBeg, 2, xCmdWebBeg,    NULL, 0, NULL,            "Web begin"),
    EL15_CMD("SYSTem:WEB:DATA",                        0, k_asParHexStr,  1, xCmdWebData,     NULL, 0, NULL,            "Web data"),
    EL15_CMD("SYSTem:WEB:FINish",                      0, NULL,      0, xCmdWebFin,      NULL, 0, NULL,            "Web commit"),
    EL15_CMD("DIAGnostic:HW",                          0, NULL,      0, NULL,            NULL, 0, xCmdDiagHwQry,   "HW telemetry (USB)"),
    EL15_CMD("DIAGnostic:CALibration",                 0, NULL,      0, NULL,            NULL, 0, xCmdDiagCalQry,  "OEM cal flags (USB)"),
    EL15_CMD("DIAGnostic:KEY",                         0, k_asParDKey,    1, xCmdDiagKeySet,  NULL, 0, NULL,            "Inject key (USB+DIAG)"),
    EL15_CMD("DIAGnostic:SCReen",                      0, k_asParDScr,    1, xCmdDiagScrSet,  NULL, 0, NULL,            "Jump screen (USB+DIAG)"),
    EL15_CMD("DIAGnostic:FAULt",                       0, k_asParDFlt,    1, xCmdDiagFltSet,  NULL, 0, NULL,            "Inject fault (USB+DIAG)"),
#if EL15_ENABLE_PERF
    EL15_CMD("DIAGnostic:PERF",                        0, NULL,      0, NULL,            k_asParPerfIdx, 1, xCmdDiagPerfQry, "DWT CYCCNT buckets (USB)"),
    EL15_CMD("DIAGnostic:PERF:RESet",                  0, NULL,      0, xCmdDiagPerfReset, NULL,    0, NULL,            "Reset DWT perf counters (USB+DIAG)"),
#endif
};

static size_t xEl15CmdCount(void)
{
    return sizeof(k_asEl15Cmds) / sizeof(k_asEl15Cmds[0]);
}

static const scpi_table_t k_sEl15Tab = {
    .pcName = "EL15",
    .psCmd  = k_asEl15Cmds,
    .nCmd   = (uint16_t)(sizeof(k_asEl15Cmds) / sizeof(k_asEl15Cmds[0])),
};

int xEl15ScpiInit(el15_ctrl_t *ctrl, const char *idn)
{
    if (!ctrl || !idn) {
        return -1;
    }
    s_psCtrl = ctrl;
    memset(&s_sEnv, 0, sizeof(s_sEnv));
    s_sEnv.psCtrl           = ctrl;
    s_sEnv.u16AdcRate_sps   = 1200U;
    s_sEnv.i8FanPwmOverride = -1;
    s_i8LockOwner           = -1;
    s_bDiagActivity         = false;
    s_bDiagPrev             = false;
    s_u32DiagLast_ms        = 0U;

    scpi_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.pcIdn    = idn;
    cfg.ErrDepth = 16;
    cfg.nChan    = 2; // ch0 = USB-CDC, ch1 = Bluetooth SPP/BLE
    cfg.pfRst    = vCbRst;
    cfg.pfCls    = vCbCls;
    cfg.pfTst    = xCbTst;
    cfg.pfOper   = u32CbOper;
    cfg.pfQues   = u32CbQues;
    cfg.pfGate   = bScpiGate;

    if (xScpiStart(&cfg) != 0) {
        return -1;
    }
    return xScpiAdd(&k_sEl15Tab);
}
