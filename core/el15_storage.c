// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_storage.c — Zero-heap LittleFS persistent profiles, session history & freestanding event log
#include "el15_storage.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(el15_settings_t) == 92U, "Settings ELS3 layout must stay 92 bytes");
#ifdef __arm__
_Static_assert(sizeof(el15_profile_t) == 72U, "ARM Profile record must stay 72 bytes");
_Static_assert(sizeof(el15_prof_store_t) == 588U, "ARM Profile store ELP3 layout must stay 588 bytes");
#else
_Static_assert(sizeof(el15_profile_t) == 76U, "Host Profile record must stay 76 bytes");
_Static_assert(sizeof(el15_prof_store_t) == 620U, "Host Profile store ELP3 layout must stay 620 bytes");
#endif
_Static_assert(sizeof(el15_sess_rec_t) == 24U, "Session record must stay 24 bytes");
_Static_assert(sizeof(el15_evt_rec_t) == 8U, "Event record must stay 8 bytes");
_Static_assert(sizeof(el15_web_hdr_t) == 12U, "Web bundle header must stay 12 bytes");
_Static_assert(sizeof(el15_seq_step_t) == 12U, "Sequence step record must stay 12 bytes");
_Static_assert(sizeof(el15_seq_cfg_t) == 224U, "Sequence config ESQ1 layout must stay 224 bytes");

static const char kWebTmpPath[] = "/web/app.tmp";
static const char kWebBinPath[] = "/web/app.gz";

static __attribute__((noinline)) int xOpenSt(el15_storage_t *psSt, lfs_file_t *psF, const char *pcPath, int iFlags)
{
    return lfs_file_opencfg(&psSt->sLfs, psF, pcPath, iFlags, &psSt->sFileCfg);
}

static __attribute__((noinline)) int xReadAt(el15_storage_t *psSt, const char *pcPath, uint32_t u32Off, void *pvOut, uint32_t u32Len)
{
    lfs_file_t sFile;
    if (xOpenSt(psSt, &sFile, pcPath, LFS_O_RDONLY) != LFS_ERR_OK) return -2;
    if (u32Off > 0U) (void)lfs_file_seek(&psSt->sLfs, &sFile, (lfs_soff_t)u32Off, LFS_SEEK_SET);
    lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, pvOut, u32Len);
    (void)lfs_file_close(&psSt->sLfs, &sFile);
    return (int)xR;
}

static __attribute__((noinline)) int xWriteFile(el15_storage_t *psSt, const char *pcPath, int iFlags, const void *pvData, uint32_t u32Len)
{
    lfs_file_t sFile;
    if (xOpenSt(psSt, &sFile, pcPath, iFlags) != LFS_ERR_OK) return -2;
    lfs_ssize_t xW = lfs_file_write(&psSt->sLfs, &sFile, pvData, u32Len);
    int iCl = lfs_file_close(&psSt->sLfs, &sFile);
    return (xW == (lfs_ssize_t)u32Len && iCl == LFS_ERR_OK) ? 0 : -3;
}

static __attribute__((noinline)) int xWriteAtomic(el15_storage_t *psSt, const char *pcTmp, const char *pcDst, const void *pvData, uint32_t u32Len)
{
    int iRv = xWriteFile(psSt, pcTmp, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, pvData, u32Len);
    if (iRv != 0) return iRv;
    return (lfs_rename(&psSt->sLfs, pcTmp, pcDst) == LFS_ERR_OK) ? 0 : -4;
}

static void vRefreshWebMeta(el15_storage_t *psSt)
{
    psSt->u32WebSize  = 0U;
    psSt->u32WebCrc32 = 0U;
    struct lfs_info sInfo;
    el15_web_hdr_t sHdr;
    if (lfs_stat(&psSt->sLfs, kWebBinPath, &sInfo) != LFS_ERR_OK || sInfo.type != LFS_TYPE_REG) return;
    if (xReadAt(psSt, kWebBinPath, 0U, &sHdr, sizeof(sHdr)) == (int)sizeof(sHdr) &&
        sHdr.u32Magic == el15WEB_MAGIC &&
        sHdr.u32Size >= 1U && sHdr.u32Size <= el15WEB_MAX_BYTES &&
        sInfo.size == (lfs_size_t)(sizeof(sHdr) + sHdr.u32Size)) {
        psSt->u32WebSize  = sHdr.u32Size;
        psSt->u32WebCrc32 = sHdr.u32Crc32;
    }
}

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
    psSt->sFileCfg.buffer       = psSt->au8FileBuf;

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
    static const char *const kDirs[4] = { "/cfg", "/log", "/ota", "/web" };
    for (uint8_t i = 0U; i < 4U; i++) (void)lfs_mkdir(&psSt->sLfs, kDirs[i]);
    (void)lfs_remove(&psSt->sLfs, kWebTmpPath); // Clean any power-loss orphan web upload
    psSt->u32SessCount = u32FileRecords(psSt, "/log/session.bin", sizeof(el15_sess_rec_t));
    psSt->u32EvtCount  = u32FileRecords(psSt, "/log/events.bin",  sizeof(el15_evt_rec_t));
    vRefreshWebMeta(psSt);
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
    if (!psSt || !psSt->bMounted || !bEl15ProfVerify(psProf)) return -1;
    // Atomic write-then-rename for power-loss safety (P2)
    return xWriteAtomic(psSt, "/cfg/profiles.tmp", "/cfg/profiles.bin", psProf, sizeof(*psProf));
}

int xEl15StorageLoadProfiles(el15_storage_t *psSt, el15_prof_store_t *psProf)
{
    if (!psSt || !psSt->bMounted || !psProf) return -1;
    el15_prof_store_t sTmp;
    if (xReadAt(psSt, "/cfg/profiles.bin", 0U, &sTmp, sizeof(sTmp)) != (int)sizeof(sTmp) || !bEl15ProfVerify(&sTmp)) {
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
    el15_settings_t sOut = *psCfg;
    sOut.u32Magic        = el15SETTINGS_MAGIC;
    sOut.u32Reserved     = 0U;
    sOut.acBleName[sizeof(sOut.acBleName) - 1U] = '\0';
    sOut.u8UvpEnabled    = sOut.u8UvpEnabled    ? 1U : 0U;
    sOut.u8BtEnabled     = sOut.u8BtEnabled     ? 1U : 0U;
    sOut.u8RemoteSense   = sOut.u8RemoteSense   ? 1U : 0U;
    sOut.u8BtFailsafeOff = sOut.u8BtFailsafeOff ? 1U : 0U;
    sOut.u32Crc32        = u32El15Crc32(&sOut, offsetof(el15_settings_t, u32Crc32));
    return xWriteAtomic(psSt, "/cfg/settings.tmp", "/cfg/settings.bin", &sOut, sizeof(sOut));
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

    int xR = xReadAt(psSt, "/cfg/settings.bin", 0U, &uBuf, sizeof(uBuf));
    if (xR < 0) return -2;

    if (xR == (lfs_ssize_t)sizeof(el15_settings_t) && uBuf.sV3.u32Magic == el15SETTINGS_MAGIC) {
        if (u32El15Crc32(&uBuf.sV3, offsetof(el15_settings_t, u32Crc32)) != uBuf.sV3.u32Crc32) {
            return -4;
        }
        *psCfg = uBuf.sV3;
        return 0;
    }
    // A2: Seamless zero-double migration from legacy ELS2 (double) settings on upgraded units
    if (xR == (lfs_ssize_t)sizeof(el15_settings_v2_t) && uBuf.sV2.u32Magic == el15SETTINGS_MAGIC_V2) {
        if (u32El15Crc32(&uBuf.sV2, offsetof(el15_settings_v2_t, u32Crc32)) != uBuf.sV2.u32Crc32) {
            return -4;
        }
        _Static_assert(offsetof(el15_settings_t, fDcrI2_A) - offsetof(el15_settings_t, fOvp_V) == 12U * sizeof(float), "ELS3 float block");
        _Static_assert((offsetof(el15_settings_t, u32Crc32) - offsetof(el15_settings_t, u32DimDelay_ms)) ==
                       (offsetof(el15_settings_v2_t, u32Crc32) - offsetof(el15_settings_v2_t, u32DimDelay_ms)), "ELS2/ELS3 tail layout");
        el15_settings_t sMig;
        memset(&sMig, 0, sizeof(sMig));
        sMig.u32Magic = el15SETTINGS_MAGIC;
        float *pfDst = &sMig.fOvp_V;
        for (uint8_t i = 0U; i < 13U; i++) {
            pfDst[i] = fIeee754DoubleBitsToFloat(uBuf.sV2.au64Dbl[i]);
        }
        memcpy(&sMig.u32DimDelay_ms, &uBuf.sV2.u32DimDelay_ms,
               offsetof(el15_settings_t, u32Crc32) - offsetof(el15_settings_t, u32DimDelay_ms));
        sMig.acBleName[sizeof(sMig.acBleName) - 1U] = '\0';
        sMig.u32Crc32 = u32El15Crc32(&sMig, offsetof(el15_settings_t, u32Crc32));
        *psCfg = sMig;
        return 0;
    }
    return -3;
}

static __attribute__((noinline)) int xSaveSeqInternal(el15_storage_t *psSt, el15_seq_cfg_t *psSeq)
{
    psSeq->u32Magic = el15SEQ_MAGIC;
    for (uint8_t i = 0U; i < EL15_LIST_MAX_STEPS; i++) {
        psSeq->asSteps[i].au8Pad[0] = 0U;
        psSeq->asSteps[i].au8Pad[1] = 0U;
        psSeq->asSteps[i].au8Pad[2] = 0U;
    }
    psSeq->u32Crc32 = u32El15Crc32(psSeq, offsetof(el15_seq_cfg_t, u32Crc32));
    return xWriteAtomic(psSt, "/cfg/seq.tmp", "/cfg/seq.bin", psSeq, sizeof(*psSeq));
}

int xEl15StorageSaveSeq(el15_storage_t *psSt, const el15_seq_cfg_t *psSeq)
{
    if (!psSt || !psSt->bMounted || !psSeq) return -1;
    el15_seq_cfg_t sOut = *psSeq;
    return xSaveSeqInternal(psSt, &sOut);
}

int xEl15StorageLoadSeq(el15_storage_t *psSt, el15_seq_cfg_t *psSeq)
{
    if (!psSt || !psSt->bMounted || !psSeq) return -1;
    el15_seq_cfg_t sTmp;
    if (xReadAt(psSt, "/cfg/seq.bin", 0U, &sTmp, sizeof(sTmp)) != (int)sizeof(sTmp)) return -2;
    if (sTmp.u32Magic != el15SEQ_MAGIC) return -3;
    if (u32El15Crc32(&sTmp, offsetof(el15_seq_cfg_t, u32Crc32)) != sTmp.u32Crc32) return -4;
    *psSeq = sTmp;
    return 0;
}

int __attribute__((noinline)) xEl15StorageSaveSeqCtrl(el15_storage_t *psSt, const el15_ctrl_t *psCtrl)
{
    // P1 safety gate: zero Flash writes while load is ON
    if (!psSt || !psSt->bMounted || !psCtrl || psCtrl->bLoadOn) return -1;
    _Static_assert(offsetof(el15_tran_cfg_t, fPwidth_s) - offsetof(el15_tran_cfg_t, fLevelA_A) == 4U * sizeof(float), "tran float block");
    _Static_assert(offsetof(el15_seq_cfg_t, fTranPw_s) - offsetof(el15_seq_cfg_t, fTranA_A) == 4U * sizeof(float), "seq float block");
    el15_seq_cfg_t sSeq;
    memset(&sSeq, 0, sizeof(sSeq));
    sSeq.u8TranMode    = (uint8_t)psCtrl->sTran.eMode;
    sSeq.u8ListCount   = psCtrl->sList.u8Count;
    sSeq.u16ListRepeat = psCtrl->sList.u16Repeat;
    memcpy(&sSeq.fTranA_A, &psCtrl->sTran.fLevelA_A, 5U * sizeof(float));
    for (uint8_t i = 0U; i < EL15_LIST_MAX_STEPS; i++) {
        sSeq.asSteps[i].u8Func      = (uint8_t)psCtrl->sList.asSteps[i].eFunc;
        sSeq.asSteps[i].fLevel      = psCtrl->sList.asSteps[i].fLevel;
        sSeq.asSteps[i].u32Dwell_ms = psCtrl->sList.asSteps[i].u32Dwell_ms;
    }
    return xSaveSeqInternal(psSt, &sSeq);
}

int __attribute__((noinline)) xEl15StorageLoadSeqCtrl(el15_storage_t *psSt, el15_ctrl_t *psCtrl)
{
    if (!psSt || !psSt->bMounted || !psCtrl) return -1;
    el15_seq_cfg_t sSeq;
    int iRv = xEl15StorageLoadSeq(psSt, &sSeq);
    if (iRv != 0) return iRv;

    if (sSeq.u8TranMode <= (uint8_t)EL15_TRAN_TOGG) {
        psCtrl->sTran.eMode = (el15_tran_mode_e)sSeq.u8TranMode;
    }
    static const float k_afLo[5] = { EL15_CURR_MIN, EL15_CURR_MIN, EL15_TRAN_FREQ_MIN, EL15_TRAN_DUTY_MIN, EL15_TRAN_PW_MIN };
    static const float k_afHi[5] = { EL15_CURR_MAX, EL15_CURR_MAX, EL15_TRAN_FREQ_MAX, EL15_TRAN_DUTY_MAX, EL15_TRAN_PW_MAX };
    const float *pfSrc = &sSeq.fTranA_A;
    float       *pfDst = &psCtrl->sTran.fLevelA_A;
    for (uint8_t i = 0U; i < 5U; i++) {
        if (isfinite(pfSrc[i]) && pfSrc[i] >= k_afLo[i] && pfSrc[i] <= k_afHi[i]) {
            pfDst[i] = pfSrc[i];
        }
    }
    psCtrl->sTran.u8ActiveLvl = (uint8_t)EL15_TRAN_LVL_OFF;

    if (sSeq.u8ListCount >= 1U && sSeq.u8ListCount <= EL15_LIST_MAX_STEPS) {
        psCtrl->sList.u8Count = sSeq.u8ListCount;
    }
    if (sSeq.u16ListRepeat <= EL15_LIST_REP_MAX) {
        psCtrl->sList.u16Repeat = sSeq.u16ListRepeat;
    }
    for (uint8_t i = 0U; i < EL15_LIST_MAX_STEPS; i++) {
        const el15_seq_step_t *psIn = &sSeq.asSteps[i];
        if (bEl15ListStepValidHw((el15_func_e)psIn->u8Func, psIn->fLevel, psIn->u32Dwell_ms)) {
            psCtrl->sList.asSteps[i].eFunc     = (el15_func_e)psIn->u8Func;
            psCtrl->sList.asSteps[i].fLevel    = psIn->fLevel;
            psCtrl->sList.asSteps[i].u32Dwell_ms = psIn->u32Dwell_ms;
        }
    }
    psCtrl->sList.bRunning     = false;
    psCtrl->sList.u8ActiveStep = 0U;
    psCtrl->sList.u16ActiveCyc  = 0U;
    psCtrl->sList.u32StepRem_ms = 0U;
    return 0;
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
        if (xOpenSt(psSt, &sFile, "/log/session.bin",
                    LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND) != LFS_ERR_OK) {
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
    if (xReadAt(psSt, "/log/session.bin", u32Idx * (uint32_t)sizeof(el15_sess_rec_t), psOut, sizeof(*psOut)) != (int)sizeof(*psOut)) return -3;
    if (u8El15Crc8(psOut, offsetof(el15_sess_rec_t, u8Crc8)) != psOut->u8Crc8) return -4;
    return 0;
}

static __attribute__((noinline)) int xClearLogPair(el15_storage_t *psSt, const char *pcBin, const char *pcOld, uint32_t *pu32Cnt)
{
    if (!psSt || !psSt->bMounted) return -1;
    (void)lfs_remove(&psSt->sLfs, pcBin);
    (void)lfs_remove(&psSt->sLfs, pcOld);
    *pu32Cnt = 0U;
    return 0;
}

int xEl15StorageClearSession(el15_storage_t *psSt)
{
    return xClearLogPair(psSt, "/log/session.bin", "/log/session.old", &psSt->u32SessCount);
}

int xEl15StorageAppendEvent(el15_storage_t *psSt, uint32_t u32Time_ms, int16_t i16Code, uint16_t u16FaultMask)
{
    if (!psSt || !psSt->bMounted) return -1;
    if (psSt->u32EvtCount >= el15LOG_MAX_EVENT_REC) {
        (void)lfs_rename(&psSt->sLfs, "/log/events.bin", "/log/events.old");
        psSt->u32EvtCount = 0U;
    }
    el15_evt_rec_t sEv = { u32Time_ms, i16Code, u16FaultMask };
    if (xWriteFile(psSt, "/log/events.bin", LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND, &sEv, sizeof(sEv)) != 0) return -3;
    psSt->u32EvtCount++;
    return 0;
}

int xEl15StorageReadEvent(el15_storage_t *psSt, uint32_t u32Idx, el15_evt_rec_t *psOut)
{
    if (!psSt || !psSt->bMounted || !psOut || u32Idx >= psSt->u32EvtCount) return -1;
    return (xReadAt(psSt, "/log/events.bin", u32Idx * (uint32_t)sizeof(el15_evt_rec_t), psOut, sizeof(*psOut)) == (int)sizeof(*psOut)) ? 0 : -3;
}

int xEl15StorageClearEvents(el15_storage_t *psSt)
{
    return xClearLogPair(psSt, "/log/events.bin", "/log/events.old", &psSt->u32EvtCount);
}

void vEl15StorageWebAbort(el15_storage_t *psSt)
{
    if (!psSt || !psSt->bWebStaging) return;
    if (psSt->bMounted) {
        (void)lfs_remove(&psSt->sLfs, kWebTmpPath);
    }
    psSt->bWebStaging = false;
    psSt->u32WebGot   = 0U;
}

int xEl15StorageWebBegin(el15_storage_t *psSt, uint32_t u32Size, uint32_t u32Crc32)
{
    if (!psSt || !psSt->bMounted || u32Size > el15WEB_MAX_BYTES) return -1;
    vEl15StorageWebAbort(psSt);
    if (u32Size == 0U) {
        if (u32Crc32 != 0U) return -2;
        (void)lfs_remove(&psSt->sLfs, kWebBinPath);
        psSt->u32WebSize  = 0U;
        psSt->u32WebCrc32 = 0U;
        return 0;
    }
    el15_web_hdr_t sHdr = { el15WEB_MAGIC, u32Size, u32Crc32 };
    psSt->bWebStaging = true;
    if (xWriteFile(psSt, kWebTmpPath, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &sHdr, sizeof(sHdr)) != 0) {
        vEl15StorageWebAbort(psSt);
        return -4;
    }
    psSt->u32WebExpSize = u32Size;
    psSt->u32WebExpCrc  = u32Crc32;
    psSt->u32WebGot     = 0U;
    return 0;
}

int xEl15StorageWebWrite(el15_storage_t *psSt, const uint8_t *pu8Data, uint32_t u32Len)
{
    if (!psSt || !psSt->bMounted || !psSt->bWebStaging || !pu8Data || u32Len == 0U) return -1;
    if (u32Len > (psSt->u32WebExpSize - psSt->u32WebGot) ||
        xWriteFile(psSt, kWebTmpPath, LFS_O_WRONLY | LFS_O_APPEND, pu8Data, u32Len) != 0) {
        vEl15StorageWebAbort(psSt);
        return -4;
    }
    psSt->u32WebGot += u32Len;
    return 0;
}

int xEl15StorageWebFinish(el15_storage_t *psSt)
{
    if (!psSt || !psSt->bMounted || !psSt->bWebStaging) return -1;
    if (psSt->u32WebGot != psSt->u32WebExpSize) {
        vEl15StorageWebAbort(psSt);
        return -2;
    }
    lfs_file_t sFile;
    if (xOpenSt(psSt, &sFile, kWebTmpPath, LFS_O_RDONLY) != LFS_ERR_OK) {
        vEl15StorageWebAbort(psSt);
        return -3;
    }
    (void)lfs_file_seek(&psSt->sLfs, &sFile, (lfs_soff_t)sizeof(el15_web_hdr_t), LFS_SEEK_SET);
    uint8_t  au8Buf[128];
    uint32_t u32Total = 0U;
    uint32_t u32Crc   = 0xFFFFFFFFUL;
    for (;;) {
        lfs_ssize_t xR = lfs_file_read(&psSt->sLfs, &sFile, au8Buf, sizeof(au8Buf));
        if (xR <= 0) {
            if (xR < 0) u32Total = 0U;
            break;
        }
        u32Crc    = u32El15Crc32Step(u32Crc, au8Buf, (size_t)xR);
        u32Total += (uint32_t)xR;
    }
    (void)lfs_file_close(&psSt->sLfs, &sFile);
    if (u32Total != psSt->u32WebExpSize || (~u32Crc) != psSt->u32WebExpCrc ||
        lfs_rename(&psSt->sLfs, kWebTmpPath, kWebBinPath) != LFS_ERR_OK) {
        vEl15StorageWebAbort(psSt);
        return -4;
    }
    psSt->u32WebSize  = psSt->u32WebExpSize;
    psSt->u32WebCrc32 = psSt->u32WebExpCrc;
    psSt->bWebStaging = false;
    return 0;
}

int xEl15StorageWebRead(el15_storage_t *psSt, uint32_t u32Off, uint8_t *pu8Out, uint32_t u32Len)
{
    if (!psSt || !psSt->bMounted || !pu8Out || u32Len == 0U ||
        psSt->u32WebSize == 0U || u32Off >= psSt->u32WebSize) {
        return -1;
    }
    uint32_t u32Avail = psSt->u32WebSize - u32Off;
    if (u32Len > u32Avail) u32Len = u32Avail;
    if (u32Len > el15WEB_READ_MAX) u32Len = el15WEB_READ_MAX;
    int iR = xReadAt(psSt, kWebBinPath, (uint32_t)sizeof(el15_web_hdr_t) + u32Off, pu8Out, u32Len);
    return (iR == (int)u32Len) ? iR : -3;
}
