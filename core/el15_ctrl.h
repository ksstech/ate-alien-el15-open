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
#define EL15_CURR_MIN          0.0f
#define EL15_CURR_MAX          12.0f
#define EL15_VOLT_MIN          0.1f
#define EL15_VOLT_MAX          60.0f
#define EL15_RES_MIN           0.1f
#define EL15_RES_MAX           7500.0f
#define EL15_POW_MIN           0.0f
#define EL15_POW_MAX           150.0f
#define EL15_TRAN_FREQ_MIN     0.1f
#define EL15_TRAN_FREQ_MAX     500.0f
#define EL15_TRAN_DUTY_MIN     1.0f
#define EL15_TRAN_DUTY_MAX     99.0f
#define EL15_TRAN_PW_MIN       0.001f
#define EL15_TRAN_PW_MAX       10.0f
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
    el15_tran_mode_e eMode;
    float            fLevelA_A;
    float            fLevelB_A;
    float            fFreq_Hz;
    float            fDuty_pct;
    float            fPwidth_s;
    volatile uint8_t u8ActiveLvl; // el15_tran_lvl_e
} el15_tran_cfg_t;

typedef struct {
    el15_func_e eFunc;
    float       fLevel;
    uint32_t    u32Dwell_ms;
} el15_list_step_t;

typedef struct {
    el15_list_step_t asSteps[EL15_LIST_MAX_STEPS];
    uint8_t          u8Count;
    uint16_t         u16Repeat;     // 0 = infinite, 1..9999 = finite cycles
    uint8_t          u8ActiveStep;  // 0-based active step
    uint16_t         u16ActiveCyc;  // 1-based active cycle
    uint32_t         u32StepRem_ms;
    bool             bRunning;
} el15_list_t;

typedef struct {
    bool          bValid;
    el15_func_e   eFunc;
    el15_opmode_e eOpMode;
    float         fCurr_A;
    float         fVolt_V;
    float         fRes_Ohm;
    float         fPow_W;
    float         fBatt_A;
    float         fBattCutoff_V;
    uint32_t      u32Crc32;
} el15_state_slot_t;

typedef struct {
    float    fVolt_V;
    float    fCurr_A;
    float    fPow_W;
    float    fRes_Ohm;
    float    fTemp_degC;
    float    fCharge_Ah;
    float    fEnergy_Wh;
    float    fElapsed_s;
    float    fDcr_Ohm;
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
    uint8_t  u8FanSpeed;          // 0..5
} el15_meas_t;

#define el15POPUP_MAX_LINES    4U
#define el15POPUP_MAX_LINE_LEN 24U
#define el15POPUP_TEXT_CAP     100U // 4 * 24 + 3 '|' + NUL
#define el15POPUP_MAX_SEC      600U
#define el15POPUP_MAX_BEEP_MS  500U

typedef struct {
    char     acText[el15POPUP_TEXT_CAP]; // '|' separated lines, printable ASCII
    uint32_t u32End_ms;
    uint16_t u16Seconds;
    uint16_t u16Beep_ms;
    uint16_t u16Rem_s;
    uint8_t  u8Active;
    uint8_t  u8Ack;
    uint8_t  u8GoFired;
    uint8_t  u8LineCnt;
    bool     bDirty;
    bool     bInitBeep;
} el15_popup_t;

typedef struct {
    el15_safety_t     sSafety;
    el15_func_e       eFunc;
    el15_opmode_e     eOpMode;
    bool              bLoadOn;
    bool              bLoadStartedRemote; // A-14: Distinguish remote vs local front-panel run
    bool              bPanelLocked;
    bool              bRemoteSense;       // XT30 4-wire Kelvin
    bool              bDiagUnlocked;      // Volatile SYST:DIAG gate (boot locked!)
    bool              bDfuRequested;
    bool              bBtEnabled;
    bool              bBtFailsafeOff;     // A-14: Force Load OFF on remote link drop (P1 default ON)
    bool              bBleNameDirty;      // C-01: Program AT+SBN/AT+SSN and persist
    bool              bBattCutoffEvent;   // A-23: Set when BATT auto-stops at cutoff V
    bool              bTimerDoneEvent;    // C-08: Set when SOURce:TIMer auto-stops
    bool              bListDoneEvent;     // C-08: Set when LIST finite sequence ends
    uint16_t          u16Leak_ms;         // C-03: Consecutive ms of off-state leakage > 50 mA
    char              acBleName[12];
    float             fCurr_A;
    float             fVolt_V;
    float             fRes_Ohm;
    float             fPow_W;
    float             fBatt_A;
    float             fBattCutoff_V;
    float             fDcrI1_A;
    float             fDcrI2_A;
    el15_tran_cfg_t   sTran;
    uint32_t          u32TimerDur_ms;     // C-08: 0 = disabled, 1000..86400000 ms
    uint32_t          u32TimerRem_ms;
    el15_list_t       sList;
    uint8_t           u8BuzzerLvl;        // 0..4
    uint8_t           u8BootMode;         // 0=MAIN, 1=CC, 2=CV, 3=CR, 4=CP, 5=BATT, 6=DCR, 7=TRAN, 8=LIST
    uint8_t           u8HwRev10;          // Hardware revision x10 (20 = HW 2.0, 10 = HW 1.0)
    bool              bEcoEnabled;        // Volatile SYST:POW:ECO (boot ON; guarded WFI + fan ramp)
    char              acSerial[16];       // Unit factory serial number from OEM sector 511
    el15_meas_t       sMeas;
    el15_popup_t      sPopup;
    el15_state_slot_t asSav[EL15_SAV_SLOTS];
} el15_ctrl_t;

void     vEl15CtrlInit(el15_ctrl_t *psCtrl, void (*pfGateOff)(void));
void     vEl15CtrlReset(el15_ctrl_t *psCtrl);
void     vEl15CtrlResetCounters(el15_ctrl_t *psCtrl);
// Zero-double hardware-FP32 fixed-point formatter (avoids C11 varargs float->double promotion)
size_t   xEl15FmtF(char *pcBuf, size_t xCap, float fVal, uint8_t u8Dec, const char *pcSuffix);
// Returns true if active operating setpoint exceeds its OVP/OCP/OPP guardrail (P1 safety)
bool     bEl15CtrlHasLimitConflict(const el15_ctrl_t *psCtrl, const char **ppcMsg);
// Validates a single LIST step against hardware limits (C-08)
bool     bEl15ListStepValidHw(el15_func_e eFunc, float fLevel, uint32_t u32Dwell_ms);
// Returns 0=OK, 1=exceeds OxP, 2=hardware-invalid for LIST step u8Idx (E6)
uint8_t  u8El15ListStepConflict(const el15_ctrl_t *psCtrl, uint8_t u8Idx);
int      xEl15CtrlSetLoad(el15_ctrl_t *psCtrl, bool bOn);
void     vEl15CtrlSetFunc(el15_ctrl_t *psCtrl, el15_func_e eFunc);
void     vEl15CtrlSetOpMode(el15_ctrl_t *psCtrl, el15_opmode_e eMode);

// *SAV / *RCL (CRC32-protected)
int      xEl15CtrlSave(el15_ctrl_t *psCtrl, uint8_t u8Slot);
int      xEl15CtrlRecall(el15_ctrl_t *psCtrl, uint8_t u8Slot);
uint32_t u32El15Crc32Step(uint32_t u32Crc, const void *pvData, size_t xLen);
uint32_t u32El15Crc32(const void *pvData, size_t xLen);
int      xEl15HexNib(char cCh);
int      xEl15HexDecode(const char *pcHex, uint8_t *pu8Out, uint32_t u32Cap);

// Update measurements + run safety check + integrate Ah/Wh in 64-bit integer fixed-point
uint16_t u16El15CtrlUpdateMeas(el15_ctrl_t *psCtrl, float fVolt_V, float fCurr_A,
                               float fTemp_degC, float fDt_s,
                               uint16_t u16HwFaultFlags);
// #2: Progressive fan soft-start slew step (50 ms cadence; P1 thermal floor forces 100% immediately)
uint8_t  u8El15FanSlewStep(uint8_t u8Cur_pct, uint8_t u8Target_pct,
                           bool bEcoEnabled, bool bThermalFloor);

// Operator popup state machine (DISPlay:TEXT)
int      xEl15PopupShow(el15_popup_t *psPop, const char *pcText,
                        int32_t i32Sec, int32_t i32Beep_ms, uint32_t u32Now_ms);
uint16_t u16El15PopupRem_s(const el15_popup_t *psPop, uint32_t u32Now_ms);
uint16_t u16El15PopupTick(el15_popup_t *psPop, uint32_t u32Now_ms);
bool     bEl15PopupAck(el15_popup_t *psPop);
void     vEl15PopupClear(el15_popup_t *psPop, bool bResetAck);

// IEEE 488.2 / SCPI-99 status helpers
uint32_t u32El15CtrlOperCond(const el15_ctrl_t *psCtrl);
uint32_t u32El15CtrlQuesCond(const el15_ctrl_t *psCtrl);

#ifdef __cplusplus
}
#endif

#endif // EL15_CTRL_H
