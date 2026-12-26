// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_scpi.h — Keysight EL30000 / SCPI-99 command layer for Alientek EL15
#ifndef EL15_SCPI_H
#define EL15_SCPI_H

#include "el15_ctrl.h"
#include "scpi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Bind ctrl instance and register EL15 command table on top of z-comp/scpi.
// idn: e.g. "ALIENTEK,EL15-OPEN,SIM0001,0.1.0"
int el15_scpi_init(el15_ctrl_t *ctrl, const char *idn);

#ifdef __cplusplus
}
#endif

#endif // EL15_SCPI_H
