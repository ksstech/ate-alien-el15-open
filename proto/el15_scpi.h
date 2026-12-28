// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_scpi.h — Keysight EL30000 / SCPI-99 command layer for Alientek EL15
#ifndef EL15_SCPI_H
#define EL15_SCPI_H

#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_hist.h"
#include "el15_ota.h"
#include "el15_profile.h"
#include "el15_storage.h"
#include "scpi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t u32LcdId;
    uint8_t  u8AdcType;
    uint16_t u16KeyMask;
    int8_t   i8LastKey;
    uint16_t u16Adc2Raw;
    int32_t  i32AdcCh0;
    int32_t  i32AdcCh1;
    uint8_t  u8BtPb8;
    int32_t  i32AdcCh2;
    uint8_t  u8PolPb9;
    uint32_t u32DacDual;
} el15_hw_diag_t;

typedef void (*el15_diag_key_fn)(uint8_t u8Code, void *pvUd);
typedef void (*el15_diag_scr_fn)(uint8_t u8Screen, void *pvUd);

typedef struct {
    el15_ctrl_t          *psCtrl;
    el15_prof_store_t    *psProf;
    el15_disp_pwr_t      *psDisp;
    el15_hist_t          *psHist;
    el15_storage_t       *psStorage;
    el15_ota_t           *psOta;
    const el15_hw_diag_t *psDiag;
    el15_diag_key_fn      pfDiagKey;
    void                 *pvDiagKeyUd;
    el15_diag_scr_fn      pfDiagScr;
    void                 *pvDiagScrUd;
    uint16_t              u16AdcRate_sps;
    uint8_t               u8BootMode; // 0=MAIN, 1=CC, 2=CV, 3=CR, 4=CP, 5=BATT, 6=DCR
    int8_t                i8FanPwmOverride; // -1=AUTO thermal, 0..100=manual test PWM %
    bool                  bOtaCommitReq;
} el15_scpi_env_t;

// Backward-compatible init (optional prof/disp/hist/storage/ota/diag attached via Bind helpers)
int  el15_scpi_init(el15_ctrl_t *ctrl, const char *idn);
void vEl15ScpiBindEnv(el15_prof_store_t *psProf, el15_disp_pwr_t *psDisp, el15_hist_t *psHist);
void vEl15ScpiBindStorage(el15_storage_t *psStorage, el15_ota_t *psOta);
void vEl15ScpiBindDiag(const el15_hw_diag_t *psDiag);
void vEl15ScpiBindKeyCb(el15_diag_key_fn pfCb, void *pvUd);
void vEl15ScpiBindScrCb(el15_diag_scr_fn pfCb, void *pvUd);
const el15_scpi_env_t *psEl15ScpiEnv(void);

#ifdef __cplusplus
}
#endif

#endif // EL15_SCPI_H
