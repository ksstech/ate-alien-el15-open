// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_ota.c — Stage-Verify-Then-RAM-Commit OTA over SCPI (USB-CDC)
#include "el15_ota.h"

#include <string.h>

_Static_assert(sizeof(el15_img_hdr_t) == 16U, "EL15 OTA header must stay 16 bytes");

static uint32_t u32Crc32Step(uint32_t u32Crc, const uint8_t *pu8Data, uint32_t u32Len)
{
    for (uint32_t i = 0U; i < u32Len; i++) {
        u32Crc ^= (uint32_t)pu8Data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t u32Mask = (uint32_t)-(int32_t)(u32Crc & 1UL);
            u32Crc = (u32Crc >> 1) ^ (0xEDB88320UL & u32Mask);
        }
    }
    return u32Crc;
}

static int iHexNib(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int xCloseStageFile(el15_ota_t *psOta)
{
    if (!psOta || !psOta->bFileOpen) return 0;
    psOta->bFileOpen = false;
    if (!psOta->psStorage || !psOta->psStorage->bMounted) return 0;
    return (lfs_file_close(&psOta->psStorage->sLfs, &psOta->sFile) == LFS_ERR_OK) ? 0 : -1;
}

void vEl15OtaInit(el15_ota_t *psOta, el15_storage_t *psStorage)
{
    if (!psOta) return;
    memset(psOta, 0, sizeof(*psOta));
    psOta->psStorage = psStorage;
    psOta->eState    = el15OTA_IDLE;
}

int xEl15OtaBegin(el15_ota_t *psOta, el15_ctrl_t *psCtrl, uint32_t u32Size, uint32_t u32Crc32)
{
    if (!psOta || !psOta->psStorage || !psOta->psStorage->bMounted || !psCtrl) {
        return -1;
    }
    // P1: Require boot-locked SYST:DIAG ON and force load OFF before OTA staging
    if (!psCtrl->diag_unlocked) {
        return -2;
    }
    if (u32Size < el15OTA_MIN_BYTES || u32Size > el15OTA_MAX_BYTES) {
        return -3;
    }
    el15_ctrl_set_load(psCtrl, false);
    (void)xCloseStageFile(psOta);
    (void)lfs_remove(&psOta->psStorage->sLfs, "/ota/stage.bin");
    // A-17: Reclaim rotated archive logs so OTA staging never hits ENOSPC
    (void)lfs_remove(&psOta->psStorage->sLfs, "/log/session.old");
    (void)lfs_remove(&psOta->psStorage->sLfs, "/log/events.old");

    // B-03: Keep staging file open across chunks to avoid per-chunk LittleFS metadata commits
    memset(&psOta->sFc, 0, sizeof(psOta->sFc));
    psOta->sFc.buffer = psOta->psStorage->au8FileBuf;
    if (lfs_file_opencfg(&psOta->psStorage->sLfs, &psOta->sFile, "/ota/stage.bin",
                         LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &psOta->sFc) != LFS_ERR_OK) {
        psOta->eState = el15OTA_ERROR;
        return -4;
    }
    psOta->bFileOpen        = true;
    psOta->eState           = el15OTA_STAGING;
    psOta->u32ExpectedSize  = u32Size;
    psOta->u32ExpectedCrc32 = u32Crc32;
    psOta->u32Received      = 0U;
    psOta->u32LastSyncPos   = 0U;
    psOta->u32CalcCrc32     = 0xFFFFFFFFUL;
    return 0;
}

int xEl15OtaWriteChunk(el15_ota_t *psOta, const uint8_t *pu8Data, uint32_t u32Len)
{
    if (!psOta || psOta->eState != el15OTA_STAGING || !psOta->bFileOpen || !pu8Data || u32Len == 0U) {
        return -1;
    }
    // D-03: Overflow-safe bounds check
    if (u32Len > (psOta->u32ExpectedSize - psOta->u32Received)) {
        (void)xCloseStageFile(psOta);
        psOta->eState = el15OTA_ERROR;
        return -2;
    }
    lfs_ssize_t xW = lfs_file_write(&psOta->psStorage->sLfs, &psOta->sFile, pu8Data, u32Len);
    if (xW != (lfs_ssize_t)u32Len) {
        (void)xCloseStageFile(psOta);
        psOta->eState = el15OTA_ERROR;
        return -4;
    }
    psOta->u32Received  += u32Len;
    psOta->u32CalcCrc32  = u32Crc32Step(psOta->u32CalcCrc32, pu8Data, u32Len);
    // Periodic sync every 4 KiB (or on final byte)
    if ((psOta->u32Received - psOta->u32LastSyncPos) >= 4096U ||
        psOta->u32Received == psOta->u32ExpectedSize) {
        if (lfs_file_sync(&psOta->psStorage->sLfs, &psOta->sFile) != LFS_ERR_OK) {
            (void)xCloseStageFile(psOta);
            psOta->eState = el15OTA_ERROR;
            return -5;
        }
        psOta->u32LastSyncPos = psOta->u32Received;
    }
    return 0;
}

int xEl15OtaWriteHex(el15_ota_t *psOta, const char *pcHex)
{
    if (!psOta || !pcHex) return -1;
    uint8_t au8Bin[128];
    uint32_t u32N = 0U;
    while (*pcHex) {
        int hi = iHexNib(pcHex[0]);
        int lo = (pcHex[1] != '\0') ? iHexNib(pcHex[1]) : -1;
        if (hi < 0 || lo < 0) return -2;
        au8Bin[u32N++] = (uint8_t)((hi << 4) | lo);
        pcHex += 2;
        if (u32N == sizeof(au8Bin)) {
            int iRv = xEl15OtaWriteChunk(psOta, au8Bin, u32N);
            if (iRv != 0) return iRv;
            u32N = 0U;
        }
    }
    if (u32N > 0U) {
        return xEl15OtaWriteChunk(psOta, au8Bin, u32N);
    }
    return 0;
}

int xEl15OtaVerify(el15_ota_t *psOta)
{
    if (!psOta || !psOta->psStorage || !psOta->psStorage->bMounted) return -1;
    if (psOta->eState != el15OTA_STAGING && psOta->eState != el15OTA_VERIFIED) return -2;
    if (psOta->u32Received != psOta->u32ExpectedSize) return -3;

    if (xCloseStageFile(psOta) != 0) {
        psOta->eState = el15OTA_ERROR;
        return -4;
    }

    // Re-read staged image from LittleFS to verify stored flash integrity, vectors & EL15 header
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psOta->psStorage->au8FileBuf;
    if (lfs_file_opencfg(&psOta->psStorage->sLfs, &sFile, "/ota/stage.bin", LFS_O_RDONLY, &sFc) != LFS_ERR_OK) {
        return -4;
    }

    uint8_t  au8Buf[128];
    uint8_t  au8HdrRaw[16];
    uint32_t u32HdrGot = 0U;
    uint32_t u32Total  = 0U;
    uint32_t u32Crc    = 0xFFFFFFFFUL;
    uint32_t u32Msp    = 0U;
    uint32_t u32Reset  = 0U;
    memset(au8HdrRaw, 0, sizeof(au8HdrRaw));
    for (;;) {
        lfs_ssize_t xR = lfs_file_read(&psOta->psStorage->sLfs, &sFile, au8Buf, sizeof(au8Buf));
        if (xR < 0) {
            (void)lfs_file_close(&psOta->psStorage->sLfs, &sFile);
            return -5;
        }
        if (xR == 0) break;
        if (u32Total == 0U && xR >= 8) {
            memcpy(&u32Msp,   au8Buf + 0U, 4U);
            memcpy(&u32Reset, au8Buf + 4U, 4U);
        }
        // Extract 16-byte EL15 app image marker spanning [el15OTA_HDR_OFFSET .. +16)
        uint32_t u32End = u32Total + (uint32_t)xR;
        if (u32End > el15OTA_HDR_OFFSET && u32Total < (el15OTA_HDR_OFFSET + sizeof(au8HdrRaw))) {
            uint32_t u32S = (u32Total > el15OTA_HDR_OFFSET) ? u32Total : el15OTA_HDR_OFFSET;
            uint32_t u32E = (u32End < (el15OTA_HDR_OFFSET + sizeof(au8HdrRaw)))
                                ? u32End : (el15OTA_HDR_OFFSET + sizeof(au8HdrRaw));
            memcpy(au8HdrRaw + (u32S - el15OTA_HDR_OFFSET), au8Buf + (u32S - u32Total), u32E - u32S);
            u32HdrGot += (u32E - u32S);
        }
        u32Crc    = u32Crc32Step(u32Crc, au8Buf, (uint32_t)xR);
        u32Total += (uint32_t)xR;
    }
    (void)lfs_file_close(&psOta->psStorage->sLfs, &sFile);

    if (u32Total != psOta->u32ExpectedSize || (~u32Crc) != psOta->u32ExpectedCrc32) {
        psOta->eState = el15OTA_ERROR;
        return -6;
    }
    // Validate AT32F403AVGT7 vector table (MSP in 224 KiB SRAM, Reset Thumb in 124 KiB ZW slot)
    if (u32Msp < 0x20000400UL || u32Msp > 0x20038000UL ||
        (u32Reset & 1UL) == 0UL || u32Reset < 0x08001001UL || u32Reset >= (0x08001000UL + el15OTA_MAX_BYTES)) {
        psOta->eState = el15OTA_ERROR;
        return -7;
    }
    // D-01: Validate 16-byte EL15 app marker (rejects non-EL15 binaries and el15_dumper.bin)
    el15_img_hdr_t sHdr;
    memcpy(&sHdr, au8HdrRaw, sizeof(sHdr));
    if (u32HdrGot != sizeof(au8HdrRaw) ||
        sHdr.u32Magic != el15OTA_IMG_MAGIC ||
        sHdr.u16BoardId != el15OTA_BOARD_ID ||
        sHdr.u16ImgType != el15OTA_IMG_TYPE_APP) {
        psOta->eState = el15OTA_ERROR;
        return -8;
    }
    psOta->eState = el15OTA_VERIFIED;
    return 0;
}

void vEl15OtaAbort(el15_ota_t *psOta)
{
    if (!psOta) return;
    (void)xCloseStageFile(psOta);
    if (psOta->psStorage && psOta->psStorage->bMounted) {
        (void)lfs_remove(&psOta->psStorage->sLfs, "/ota/stage.bin");
    }
    psOta->eState      = el15OTA_IDLE;
    psOta->u32Received = 0U;
}

bool bEl15OtaCanCommit(const el15_ota_t *psOta, const el15_ctrl_t *psCtrl)
{
    return psOta && psCtrl && psOta->eState == el15OTA_VERIFIED &&
           psCtrl->diag_unlocked && !psCtrl->load_on;
}
