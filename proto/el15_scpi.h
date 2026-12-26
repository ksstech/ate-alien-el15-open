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
    el15_ctrl_t       *psCtrl;
    el15_prof_store_t *psProf;
    el15_disp_pwr_t   *psDisp;
    el15_hist_t       *psHist;
    el15_storage_t    *psStorage;
    el15_ota_t        *psOta;
    uint16_t           u16AdcRate_sps;
    uint8_t            u8BootMode; // 0=MAIN, 1=CC, 2=CV, 3=CR, 4=CP, 5=BATT, 6=DCR
    bool               bOtaCommitReq;
} el15_scpi_env_t;

// Backward-compatible init (optional prof/disp/hist/storage/ota attached via Bind helpers)
int  el15_scpi_init(el15_ctrl_t *ctrl, const char *idn);
void vEl15ScpiBindEnv(el15_prof_store_t *psProf, el15_disp_pwr_t *psDisp, el15_hist_t *psHist);
void vEl15ScpiBindStorage(el15_storage_t *psStorage, el15_ota_t *psOta);
const el15_scpi_env_t *psEl15ScpiEnv(void);

#ifdef __cplusplus
}
#endif

#endif // EL15_SCPI_H
