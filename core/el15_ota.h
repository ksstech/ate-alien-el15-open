// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ota.h — Stage-Verify-Then-RAM-Commit OTA over SCPI (USB-CDC)
// Stages image in LittleFS /ota/stage.bin, verifies CRC32 + Cortex-M4 vector table
// + 16 B EL15 app marker at offset 0x184, and commits inside 0x08001000..0x0801FFFF.
#ifndef EL15_OTA_H
#define EL15_OTA_H

#include "el15_ctrl.h"
#include "el15_storage.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15OTA_MAX_BYTES       (124UL * 1024UL) // 0x08001000..0x0801FFFF ZW app slot
#define el15OTA_HDR_OFFSET      0x184UL          // Immediately after 97-entry vector table
#define el15OTA_MIN_BYTES       (el15OTA_HDR_OFFSET + 16UL)
#define el15OTA_IMG_MAGIC       0x35314C45UL     // "EL15" little-endian
#define el15OTA_BOARD_ID        0x0307U          // Alientek EL15
#define el15OTA_IMG_TYPE_APP    0x0001U          // Full open firmware app (rejects dumper)
#define el15OTA_HDR_VER         1U

typedef struct {
    uint32_t u32Magic;
    uint16_t u16BoardId;
    uint16_t u16ImgType;
    uint16_t u16HdrVer;
    uint16_t u16Flags;
    uint32_t u32Reserved;
} el15_img_hdr_t;

typedef enum {
    el15OTA_IDLE     = 0,
    el15OTA_STAGING  = 1,
    el15OTA_VERIFIED = 2,
    el15OTA_ERROR    = 3,
} el15_ota_state_e;

typedef struct {
    el15_storage_t         *psStorage;
    el15_ota_state_e        eState;
    uint32_t                u32ExpectedSize;
    uint32_t                u32ExpectedCrc32;
    uint32_t                u32Received;
    uint32_t                u32CalcCrc32;
    uint32_t                u32LastSyncPos;
    bool                    bFileOpen;
    uint8_t                 au8FileBuf[el15LOG_CACHE_SZ]; // R2-01: Dedicated cache isolated from psStorage->au8FileBuf
    lfs_file_t              sFile;
    struct lfs_file_config  sFc;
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
