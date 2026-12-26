// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ota.h — Stage-Verify-Then-RAM-Commit OTA over SCPI (BT SPP/BLE & USB-CDC)
// Stages image in LittleFS /ota/stage.bin, verifies CRC32 + Cortex-M4 vector table,
// and commits strictly inside 0x08001000..0x0801FFFF (4 KiB bootloader untouched).
#ifndef EL15_OTA_H
#define EL15_OTA_H

#include "el15_ctrl.h"
#include "el15_storage.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15OTA_MAX_BYTES   (124UL * 1024UL) // 0x08001000..0x0801FFFF ZW app slot

typedef enum {
    el15OTA_IDLE     = 0,
    el15OTA_STAGING  = 1,
    el15OTA_VERIFIED = 2,
    el15OTA_ERROR    = 3,
} el15_ota_state_e;

typedef struct {
    el15_storage_t  *psStorage;
    el15_ota_state_e eState;
    uint32_t         u32ExpectedSize;
    uint32_t         u32ExpectedCrc32;
    uint32_t         u32Received;
    uint32_t         u32CalcCrc32;
} el15_ota_t;

void vEl15OtaInit(el15_ota_t *psOta, el15_storage_t *psStorage);
int  xEl15OtaBegin(el15_ota_t *psOta, el15_ctrl_t *psCtrl, uint32_t u32Size, uint32_t u32Crc32);
int  xEl15OtaWriteChunk(el15_ota_t *psOta, const uint8_t *pu8Data, uint32_t u32Len);
int  xEl15OtaWriteHex(el15_ota_t *psOta, const char *pcHex);
int  xEl15OtaVerify(el15_ota_t *psOta);
void vEl15OtaAbort(el15_ota_t *psOta);
bool bEl15OtaCanCommit(const el15_ota_t *psOta, const el15_ctrl_t *psCtrl);

#ifdef __cplusplus
}
#endif

#endif // EL15_OTA_H
