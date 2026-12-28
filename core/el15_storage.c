// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_storage.c — Zero-heap LittleFS persistent profiles, session history & freestanding event log
#include "el15_storage.h"

#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(el15_sess_rec_t) == 24U, "Session record must stay 24 bytes");
_Static_assert(sizeof(el15_evt_rec_t) == 8U, "Event record must stay 8 bytes");

uint8_t u8El15Crc8(const void *pvData, size_t xLen)
{
    const uint8_t *pu8 = (const uint8_t *)pvData;
    uint8_t u8Crc = 0xFFU;
    for (size_t i = 0; i < xLen; i++) {
        u8Crc ^= pu8[i];
        for (int b = 0; b < 8; b++) {
            u8Crc = (u8Crc & 0x80U) ? (uint8_t)((u8Crc << 1) ^ 0x31U) : (uint8_t)(u8Crc << 1);
        }
    }
    return u8Crc;
}

static int xLfsRead(const struct lfs_config *psC, lfs_block_t u32Blk, lfs_off_t u32Off, void *pvBuf, lfs_size_t u32Sz)
{
    const el15_storage_t *psSt = (const el15_storage_t *)psC->context;
    return (psSt->sDev.pfRead(u32Blk, u32Off, pvBuf, u32Sz, psSt->sDev.pvCtx) == 0) ? LFS_ERR_OK : LFS_ERR_IO;
}

static int xLfsProg(const struct lfs_config *psC, lfs_block_t u32Blk, lfs_off_t u32Off, const void *pvBuf, lfs_size_t u32Sz)
{
    const el15_storage_t *psSt = (const el15_storage_t *)psC->context;
    return (psSt->sDev.pfProg(u32Blk, u32Off, pvBuf, u32Sz, psSt->sDev.pvCtx) == 0) ? LFS_ERR_OK : LFS_ERR_IO;
}

static int xLfsErase(const struct lfs_config *psC, lfs_block_t u32Blk)
{
    const el15_storage_t *psSt = (const el15_storage_t *)psC->context;
    return (psSt->sDev.pfErase(u32Blk, psSt->sDev.pvCtx) == 0) ? LFS_ERR_OK : LFS_ERR_IO;
}

static int xLfsSync(const struct lfs_config *psC)
{
    (void)psC;
    return LFS_ERR_OK;
}

static uint32_t u32FileRecords(el15_storage_t *psSt, const char *pcPath, size_t xRecSz)
{
    struct lfs_info sInfo;
    if (lfs_stat(&psSt->sLfs, pcPath, &sInfo) == LFS_ERR_OK && sInfo.type == LFS_TYPE_REG) {
        return (uint32_t)(sInfo.size / xRecSz);
    }
    return 0U;
}

int xEl15StorageMount(el15_storage_t *psSt, const el15_blkdev_t *psDev, bool bFormatOnErr)
{
    if (!psSt || !psDev || !psDev->pfRead || !psDev->pfProg || !psDev->pfErase || psDev->u32BlockCount < 4U) {
        return -1;
    }
    memset(psSt, 0, sizeof(*psSt));
    psSt->sDev = *psDev;

    psSt->sCfg.context        = psSt;
    psSt->sCfg.read           = xLfsRead;
    psSt->sCfg.prog           = xLfsProg;
    psSt->sCfg.erase          = xLfsErase;
    psSt->sCfg.sync           = xLfsSync;
    psSt->sCfg.read_size      = 16U;
    psSt->sCfg.prog_size      = 16U;
    psSt->sCfg.block_size     = psDev->u32BlockSize;
    psSt->sCfg.block_count    = psDev->u32BlockCount;
    psSt->sCfg.block_cycles   = 500;
    psSt->sCfg.cache_size     = el15LOG_CACHE_SZ;
    psSt->sCfg.lookahead_size = el15LOG_LOOKAHEAD_SZ;
    psSt->sCfg.read_buffer    = psSt->au8ReadBuf;
    psSt->sCfg.prog_buffer    = psSt->au8ProgBuf;
    psSt->sCfg.lookahead_buffer = psSt->au8LookBuf;

    int iErr = lfs_mount(&psSt->sLfs, &psSt->sCfg);
    if (iErr != LFS_ERR_OK && bFormatOnErr) {
        iErr = lfs_format(&psSt->sLfs, &psSt->sCfg);
        if (iErr == LFS_ERR_OK) {
            iErr = lfs_mount(&psSt->sLfs, &psSt->sCfg);
        }
    }
    if (iErr != LFS_ERR_OK) {
        return iErr;
    }
    psSt->bMounted = true;
    (void)lfs_mkdir(&psSt->sLfs, "/cfg");
    (void)lfs_mkdir(&psSt->sLfs, "/log");
    (void)lfs_mkdir(&psSt->sLfs, "/ota");
    psSt->u32SessCount = u32FileRecords(psSt, "/log/session.bin", sizeof(el15_sess_rec_t));
    psSt->u32EvtCount  = u32FileRecords(psSt, "/log/events.bin",  sizeof(el15_evt_rec_t));
    return 0;
}

void vEl15StorageUnmount(el15_storage_t *psSt)
{
    if (psSt && psSt->bMounted) {
        (void)lfs_unmount(&psSt->sLfs);
        psSt->bMounted = false;
    }
}

int xEl15StorageSaveProfiles(el15_storage_t *psSt, const el15_prof_store_t *psProf)
{
    if (!psSt || !psSt->bMounted || !bEl15ProfVerify(psProf)) {
        return -1;
    }
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    // Atomic write-then-rename for power-loss safety (P2)
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/cfg/profiles.tmp",
                         LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &sFc) != LFS_ERR_OK) {
        return -2;
    }
    lfs_ssize_t xW = lfs_file_write(&psSt->sLfs, &sFile, psProf, sizeof(*psProf));
    int iCl = lfs_file_close(&psSt->sLfs, &sFile);
    if (xW != (lfs_ssize_t)sizeof(*psProf) || iCl != LFS_ERR_OK) {
        return -3;
    }
    return (lfs_rename(&psSt->sLfs, "/cfg/profiles.tmp", "/cfg/profiles.bin") == LFS_ERR_OK) ? 0 : -4;
}

int xEl15StorageLoadProfiles(el15_storage_t *psSt, el15_prof_store_t *psProf)
{
    if (!psSt || !psSt->bMounted || !psProf) {
        return -1;
    }
    el15_prof_store_t sTmp;
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/cfg/profiles.bin", LFS_O_RDONLY, &sFc) != LFS_ERR_OK) {
        return -2;
    }
    lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, &sTmp, sizeof(sTmp));
    (void)lfs_file_close(&psSt->sLfs, &sFile);
    if (xR != (lfs_ssize_t)sizeof(sTmp) || !bEl15ProfVerify(&sTmp)) {
        return -3;
    }
    *psProf = sTmp;
    return 0;
}

int xEl15StorageSaveSettings(el15_storage_t *psSt, const el15_settings_t *psCfg)
{
    if (!psSt || !psSt->bMounted || !psCfg) {
        return -1;
    }
    el15_settings_t sOut;
    memset(&sOut, 0, sizeof(sOut));
    sOut.u32Magic         = el15SETTINGS_MAGIC;
    sOut.u32Reserved      = 0U;
    sOut.dOvp_V           = psCfg->dOvp_V;
    sOut.dOcp_A           = psCfg->dOcp_A;
    sOut.dOpp_W           = psCfg->dOpp_W;
    sOut.dOtp_degC        = psCfg->dOtp_degC;
    sOut.dUvp_V           = psCfg->dUvp_V;
    sOut.dCurr_A          = psCfg->dCurr_A;
    sOut.dVolt_V          = psCfg->dVolt_V;
    sOut.dRes_Ohm         = psCfg->dRes_Ohm;
    sOut.dPow_W           = psCfg->dPow_W;
    sOut.dBatt_A          = psCfg->dBatt_A;
    sOut.dBattCut_V       = psCfg->dBattCut_V;
    sOut.dDcrI1_A         = psCfg->dDcrI1_A;
    sOut.dDcrI2_A         = psCfg->dDcrI2_A;
    sOut.u32DimDelay_ms   = psCfg->u32DimDelay_ms;
    sOut.u32SleepDelay_ms = psCfg->u32SleepDelay_ms;
    strncpy(sOut.acBleName, psCfg->acBleName, sizeof(sOut.acBleName) - 1U);
    sOut.u8UvpEnabled     = psCfg->u8UvpEnabled ? 1U : 0U;
    sOut.u8ActiveLvl      = psCfg->u8ActiveLvl;
    sOut.u8DimLvl         = psCfg->u8DimLvl;
    sOut.u8BtEnabled      = psCfg->u8BtEnabled ? 1U : 0U;
    sOut.u8RemoteSense    = psCfg->u8RemoteSense ? 1U : 0U;
    sOut.u8BuzzerLvl      = psCfg->u8BuzzerLvl;
    sOut.u8BootMode       = psCfg->u8BootMode;
    sOut.u8BtFailsafeOff  = psCfg->u8BtFailsafeOff ? 1U : 0U;
    sOut.u32Crc32         = el15_crc32(&sOut, offsetof(el15_settings_t, u32Crc32));

    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/cfg/settings.tmp",
                         LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &sFc) != LFS_ERR_OK) {
        return -2;
    }
    lfs_ssize_t xW = lfs_file_write(&psSt->sLfs, &sFile, &sOut, sizeof(sOut));
    int iCl = lfs_file_close(&psSt->sLfs, &sFile);
    if (xW != (lfs_ssize_t)sizeof(sOut) || iCl != LFS_ERR_OK) {
        return -3;
    }
    return (lfs_rename(&psSt->sLfs, "/cfg/settings.tmp", "/cfg/settings.bin") == LFS_ERR_OK) ? 0 : -4;
}

int xEl15StorageLoadSettings(el15_storage_t *psSt, el15_settings_t *psCfg)
{
    if (!psSt || !psSt->bMounted || !psCfg) {
        return -1;
    }
    el15_settings_t sTmp;
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/cfg/settings.bin", LFS_O_RDONLY, &sFc) != LFS_ERR_OK) {
        return -2;
    }
    lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, &sTmp, sizeof(sTmp));
    (void)lfs_file_close(&psSt->sLfs, &sFile);
    if (xR != (lfs_ssize_t)sizeof(sTmp) || sTmp.u32Magic != el15SETTINGS_MAGIC) {
        return -3;
    }
    if (el15_crc32(&sTmp, offsetof(el15_settings_t, u32Crc32)) != sTmp.u32Crc32) {
        return -4;
    }
    *psCfg = sTmp;
    return 0;
}

int xEl15StorageAppendSession(el15_storage_t *psSt, el15_sess_rec_t sRec)
{
    if (!psSt || !psSt->bMounted) return -1;
    sRec.u8Crc8 = u8El15Crc8(&sRec, offsetof(el15_sess_rec_t, u8Crc8));

    // Rotate cleanly when circular ceiling reached
    if (psSt->u32SessCount >= el15LOG_MAX_SESSION_REC) {
        (void)lfs_rename(&psSt->sLfs, "/log/session.bin", "/log/session.old");
        psSt->u32SessCount = 0U;
    }
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/log/session.bin",
                         LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND, &sFc) != LFS_ERR_OK) {
        return -2;
    }
    lfs_ssize_t xW = lfs_file_write(&psSt->sLfs, &sFile, &sRec, sizeof(sRec));
    int iCl = lfs_file_close(&psSt->sLfs, &sFile);
    if (xW != (lfs_ssize_t)sizeof(sRec) || iCl != LFS_ERR_OK) return -3;
    psSt->u32SessCount++;
    return 0;
}

int xEl15StorageReadSession(el15_storage_t *psSt, uint32_t u32Idx, el15_sess_rec_t *psOut)
{
    if (!psSt || !psSt->bMounted || !psOut || u32Idx >= psSt->u32SessCount) return -1;
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/log/session.bin", LFS_O_RDONLY, &sFc) != LFS_ERR_OK) return -2;
    (void)lfs_file_seek(&psSt->sLfs, &sFile, (lfs_soff_t)(u32Idx * sizeof(el15_sess_rec_t)), LFS_SEEK_SET);
    lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, psOut, sizeof(*psOut));
    (void)lfs_file_close(&psSt->sLfs, &sFile);
    if (xR != (lfs_ssize_t)sizeof(*psOut)) return -3;
    if (u8El15Crc8(psOut, offsetof(el15_sess_rec_t, u8Crc8)) != psOut->u8Crc8) return -4;
    return 0;
}

int xEl15StorageClearSession(el15_storage_t *psSt)
{
    if (!psSt || !psSt->bMounted) return -1;
    (void)lfs_remove(&psSt->sLfs, "/log/session.bin");
    (void)lfs_remove(&psSt->sLfs, "/log/session.old");
    psSt->u32SessCount = 0U;
    return 0;
}

int xEl15StorageAppendEvent(el15_storage_t *psSt, uint32_t u32Time_ms, int16_t i16Code, uint16_t u16FaultMask)
{
    if (!psSt || !psSt->bMounted) return -1;
    if (psSt->u32EvtCount >= el15LOG_MAX_EVENT_REC) {
        (void)lfs_rename(&psSt->sLfs, "/log/events.bin", "/log/events.old");
        psSt->u32EvtCount = 0U;
    }
    el15_evt_rec_t sEv = { u32Time_ms, i16Code, u16FaultMask };
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/log/events.bin",
                         LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND, &sFc) != LFS_ERR_OK) return -2;
    lfs_ssize_t xW = lfs_file_write(&psSt->sLfs, &sFile, &sEv, sizeof(sEv));
    int iCl = lfs_file_close(&psSt->sLfs, &sFile);
    if (xW != (lfs_ssize_t)sizeof(sEv) || iCl != LFS_ERR_OK) return -3;
    psSt->u32EvtCount++;
    return 0;
}

int xEl15StorageReadEvent(el15_storage_t *psSt, uint32_t u32Idx, el15_evt_rec_t *psOut)
{
    if (!psSt || !psSt->bMounted || !psOut || u32Idx >= psSt->u32EvtCount) return -1;
    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/log/events.bin", LFS_O_RDONLY, &sFc) != LFS_ERR_OK) return -2;
    (void)lfs_file_seek(&psSt->sLfs, &sFile, (lfs_soff_t)(u32Idx * sizeof(el15_evt_rec_t)), LFS_SEEK_SET);
    lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, psOut, sizeof(*psOut));
    (void)lfs_file_close(&psSt->sLfs, &sFile);
    return (xR == (lfs_ssize_t)sizeof(*psOut)) ? 0 : -3;
}

int xEl15StorageClearEvents(el15_storage_t *psSt)
{
    if (!psSt || !psSt->bMounted) return -1;
    (void)lfs_remove(&psSt->sLfs, "/log/events.bin");
    (void)lfs_remove(&psSt->sLfs, "/log/events.old");
    psSt->u32EvtCount = 0U;
    return 0;
}
