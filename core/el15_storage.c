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

// Legacy ELS2 on-flash layout using raw uint64_t IEEE-754 double bits (avoids libgcc __aeabi_d2f)
typedef struct {
    uint32_t u32Magic;
    uint32_t u32Reserved;
    uint64_t au64Dbl[13];
    uint32_t u32DimDelay_ms;
    uint32_t u32SleepDelay_ms;
    char     acBleName[12];
    uint8_t  u8UvpEnabled;
    uint8_t  u8ActiveLvl;
    uint8_t  u8DimLvl;
    uint8_t  u8BtEnabled;
    uint8_t  u8RemoteSense;
    uint8_t  u8BuzzerLvl;
    uint8_t  u8BootMode;
    uint8_t  u8BtFailsafeOff;
    uint32_t u32Crc32;
} el15_settings_v2_t;

static float fIeee754DoubleBitsToFloat(uint64_t u64Bits)
{
    uint32_t u32Sign = (uint32_t)(u64Bits >> 63) << 31;
    int32_t  i32Exp  = (int32_t)((u64Bits >> 52) & 0x7FFULL);
    uint64_t u64Frac = u64Bits & 0x000FFFFFFFFFFFFFULL;
    uint32_t u32Out;
    if (i32Exp == 0x7FF) {
        u32Out = u32Sign | 0x7F800000UL | (u64Frac ? 0x00400000UL : 0UL);
    } else if (i32Exp == 0) {
        u32Out = u32Sign;
    } else {
        int32_t i32E32 = i32Exp - 1023 + 127;
        if (i32E32 <= 0) {
            u32Out = u32Sign;
        } else if (i32E32 >= 255) {
            u32Out = u32Sign | 0x7F800000UL;
        } else {
            uint32_t u32Mant = (uint32_t)((u64Frac + (1ULL << 28)) >> 29);
            if (u32Mant >= (1UL << 23)) { u32Mant = 0UL; i32E32++; }
            u32Out = (i32E32 >= 255) ? (u32Sign | 0x7F800000UL)
                                     : (u32Sign | ((uint32_t)i32E32 << 23) | u32Mant);
        }
    }
    float fVal = 0.0f;
    memcpy(&fVal, &u32Out, sizeof(fVal));
    return fVal;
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
    sOut.fOvp_V           = psCfg->fOvp_V;
    sOut.fOcp_A           = psCfg->fOcp_A;
    sOut.fOpp_W           = psCfg->fOpp_W;
    sOut.fOtp_degC        = psCfg->fOtp_degC;
    sOut.fUvp_V           = psCfg->fUvp_V;
    sOut.fCurr_A          = psCfg->fCurr_A;
    sOut.fVolt_V          = psCfg->fVolt_V;
    sOut.fRes_Ohm         = psCfg->fRes_Ohm;
    sOut.fPow_W           = psCfg->fPow_W;
    sOut.fBatt_A          = psCfg->fBatt_A;
    sOut.fBattCut_V       = psCfg->fBattCut_V;
    sOut.fDcrI1_A         = psCfg->fDcrI1_A;
    sOut.fDcrI2_A         = psCfg->fDcrI2_A;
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
    union {
        el15_settings_t    sV3;
        el15_settings_v2_t sV2;
    } uBuf;
    memset(&uBuf, 0, sizeof(uBuf));

    lfs_file_t sFile;
    struct lfs_file_config sFc;
    memset(&sFc, 0, sizeof(sFc));
    sFc.buffer = psSt->au8FileBuf;
    if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/cfg/settings.bin", LFS_O_RDONLY, &sFc) != LFS_ERR_OK) {
        return -2;
    }
    lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, &uBuf, sizeof(uBuf));
    (void)lfs_file_close(&psSt->sLfs, &sFile);

    if (xR == (lfs_ssize_t)sizeof(el15_settings_t) && uBuf.sV3.u32Magic == el15SETTINGS_MAGIC) {
        if (el15_crc32(&uBuf.sV3, offsetof(el15_settings_t, u32Crc32)) != uBuf.sV3.u32Crc32) {
            return -4;
        }
        *psCfg = uBuf.sV3;
        return 0;
    }
    // A2: Seamless zero-double migration from legacy ELS2 (double) settings on upgraded units
    if (xR == (lfs_ssize_t)sizeof(el15_settings_v2_t) && uBuf.sV2.u32Magic == el15SETTINGS_MAGIC_V2) {
        if (el15_crc32(&uBuf.sV2, offsetof(el15_settings_v2_t, u32Crc32)) != uBuf.sV2.u32Crc32) {
            return -4;
        }
        el15_settings_t sMig;
        memset(&sMig, 0, sizeof(sMig));
        sMig.u32Magic         = el15SETTINGS_MAGIC;
        sMig.fOvp_V           = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[0]);
        sMig.fOcp_A           = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[1]);
        sMig.fOpp_W           = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[2]);
        sMig.fOtp_degC        = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[3]);
        sMig.fUvp_V           = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[4]);
        sMig.fCurr_A          = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[5]);
        sMig.fVolt_V          = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[6]);
        sMig.fRes_Ohm         = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[7]);
        sMig.fPow_W           = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[8]);
        sMig.fBatt_A          = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[9]);
        sMig.fBattCut_V       = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[10]);
        sMig.fDcrI1_A         = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[11]);
        sMig.fDcrI2_A         = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[12]);
        sMig.u32DimDelay_ms   = uBuf.sV2.u32DimDelay_ms;
        sMig.u32SleepDelay_ms = uBuf.sV2.u32SleepDelay_ms;
        strncpy(sMig.acBleName, uBuf.sV2.acBleName, sizeof(sMig.acBleName) - 1U);
        sMig.u8UvpEnabled     = uBuf.sV2.u8UvpEnabled;
        sMig.u8ActiveLvl      = uBuf.sV2.u8ActiveLvl;
        sMig.u8DimLvl         = uBuf.sV2.u8DimLvl;
        sMig.u8BtEnabled      = uBuf.sV2.u8BtEnabled;
        sMig.u8RemoteSense    = uBuf.sV2.u8RemoteSense;
        sMig.u8BuzzerLvl      = uBuf.sV2.u8BuzzerLvl;
        sMig.u8BootMode       = uBuf.sV2.u8BootMode;
        sMig.u8BtFailsafeOff  = uBuf.sV2.u8BtFailsafeOff;
        sMig.u32Crc32         = el15_crc32(&sMig, offsetof(el15_settings_t, u32Crc32));
        *psCfg = sMig;
        return 0;
    }
    return -3;
}

int xEl15StorageAppendSessionBatch(el15_storage_t *psSt, const el15_sess_rec_t *psRecs, uint32_t u32Count)
{
    if (!psSt || !psSt->bMounted || (!psRecs && u32Count > 0U)) return -1;
    if (u32Count == 0U) return 0;

    uint32_t u32Done = 0U;
    while (u32Done < u32Count) {
        if (psSt->u32SessCount >= el15LOG_MAX_SESSION_REC) {
            if (lfs_rename(&psSt->sLfs, "/log/session.bin", "/log/session.old") != LFS_ERR_OK) {
                (void)lfs_remove(&psSt->sLfs, "/log/session.old");
                if (lfs_rename(&psSt->sLfs, "/log/session.bin", "/log/session.old") != LFS_ERR_OK) {
                    psSt->u32SessCount = u32FileRecords(psSt, "/log/session.bin", sizeof(el15_sess_rec_t));
                    return -3;
                }
            }
            psSt->u32SessCount = 0U;
        }
        uint32_t u32Space = el15LOG_MAX_SESSION_REC - psSt->u32SessCount;
        uint32_t u32Chunk = u32Count - u32Done;
        if (u32Chunk > u32Space) u32Chunk = u32Space;

        lfs_file_t sFile;
        struct lfs_file_config sFc;
        memset(&sFc, 0, sizeof(sFc));
        sFc.buffer = psSt->au8FileBuf;
        if (lfs_file_opencfg(&psSt->sLfs, &sFile, "/log/session.bin",
                             LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND, &sFc) != LFS_ERR_OK) {
            psSt->u32SessCount = u32FileRecords(psSt, "/log/session.bin", sizeof(el15_sess_rec_t));
            return -2;
        }
        uint32_t u32Written = 0U;
        for (uint32_t i = 0U; i < u32Chunk; i++) {
            el15_sess_rec_t sR = psRecs[u32Done + i];
            sR.u8Crc8 = u8El15Crc8(&sR, offsetof(el15_sess_rec_t, u8Crc8));
            if (lfs_file_write(&psSt->sLfs, &sFile, &sR, sizeof(sR)) != (lfs_ssize_t)sizeof(sR)) {
                (void)lfs_file_close(&psSt->sLfs, &sFile);
                psSt->u32SessCount = u32FileRecords(psSt, "/log/session.bin", sizeof(el15_sess_rec_t));
                return -3;
            }
            u32Written++;
        }
        if (lfs_file_close(&psSt->sLfs, &sFile) != LFS_ERR_OK) {
            psSt->u32SessCount = u32FileRecords(psSt, "/log/session.bin", sizeof(el15_sess_rec_t));
            return -3;
        }
        psSt->u32SessCount += u32Written;
        u32Done            += u32Written;
    }
    return 0;
}

int xEl15StorageAppendSession(el15_storage_t *psSt, el15_sess_rec_t sRec)
{
    return xEl15StorageAppendSessionBatch(psSt, &sRec, 1U);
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
