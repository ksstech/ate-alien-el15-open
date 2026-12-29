// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_storage.h — Zero-heap LittleFS persistent profiles, session history & freestanding event log
#ifndef EL15_STORAGE_H
#define EL15_STORAGE_H

#include "el15_profile.h"
#include "lfs.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15LOG_CACHE_SZ        256U
#define el15LOG_LOOKAHEAD_SZ    64U
#define el15LOG_MAX_SESSION_REC 2048U // 48 KiB circular session log ceiling (guarantees OTA headroom)
#define el15LOG_MAX_EVENT_REC   512U  // 4 KiB circular freestanding error/fault ring
#define el15SETTINGS_MAGIC_V2   0x454C5332UL // Legacy "ELS2" (double fields, auto-migrated on read)
#define el15SETTINGS_MAGIC      0x454C5333UL // Current "ELS3" (float fields)
#define el15SEQ_MAGIC           0x31515345UL // "ESQ1" (/cfg/seq.bin TRAN + LIST persistence)
#define el15WEB_MAGIC           0x42455745UL // "EWEB" 12-byte header prefix in /web/app.gz
#define el15WEB_MAX_BYTES       65536UL      // 64 KiB max gzipped web bundle (preserves OTA/log headroom)
#define el15WEB_READ_MAX        256U         // Max bytes per SYST:WEB:READ? reply (512 hex chars)
#define el15WEB_CHUNK_MAX       192U         // Max bytes per SYST:WEB:DATA chunk (384 hex chars)

typedef struct {
    uint32_t u32Magic;
    uint32_t u32Size;
    uint32_t u32Crc32;
} el15_web_hdr_t;

// CRC32-protected persistent instrument settings (/cfg/settings.bin, ELS3 float layout)
typedef struct {
    uint32_t u32Magic;
    uint32_t u32Reserved;
    float    fOvp_V;
    float    fOcp_A;
    float    fOpp_W;
    float    fOtp_degC;
    float    fUvp_V;
    float    fCurr_A;
    float    fVolt_V;
    float    fRes_Ohm;
    float    fPow_W;
    float    fBatt_A;
    float    fBattCut_V;
    float    fDcrI1_A;
    float    fDcrI2_A;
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
} el15_settings_t;

// Compact CRC32-protected TRAN & LIST sequence step (/cfg/seq.bin, ESQ1 layout)
typedef struct {
    uint8_t  u8Func;      // el15_func_e (0..3)
    uint8_t  au8Pad[3];
    float    fLevel;      // A / V / Ohm / W
    uint32_t u32Dwell_ms; // 50..86400000 ms
} el15_seq_step_t;

// Persistent TRAN & LIST configuration (/cfg/seq.bin; excludes volatile runtime fields and timer_dur_ms)
typedef struct {
    uint32_t        u32Magic;      // el15SEQ_MAGIC ("ESQ1")
    uint8_t         u8TranMode;    // el15_tran_mode_e (0..2)
    uint8_t         u8ListCount;   // 1..16
    uint16_t        u16ListRepeat; // 0..9999
    float           fTranA_A;
    float           fTranB_A;
    float           fTranFreq_Hz;
    float           fTranDuty_pct;
    float           fTranPw_s;
    el15_seq_step_t asSteps[EL15_LIST_MAX_STEPS];
    uint32_t        u32Crc32;
} el15_seq_cfg_t;

// 24-byte CRC-8 binary session sample record
typedef struct {
    uint32_t u32Time_ms;
    int32_t  i32Volt_100uV;
    int32_t  i32Curr_100uA;
    uint32_t u32Ah_uAh;
    uint32_t u32Wh_uWh;
    int16_t  i16Temp_cC; // 0.01 degC
    uint8_t  u8Flags;    // bit0=load_on, bit1=4W, bit2=fault, bit3=summary
    uint8_t  u8Crc8;
} el15_sess_rec_t;

// 8-byte freestanding fault/error event record (retained when disconnected from SCPI host)
typedef struct {
    uint32_t u32Time_ms;
    int16_t  i16Code;
    uint16_t u16FaultMask;
} el15_evt_rec_t;

typedef struct {
    int (*pfRead)(uint32_t u32Block, uint32_t u32Off, void *pvBuf, uint32_t u32Len, void *pvCtx);
    int (*pfProg)(uint32_t u32Block, uint32_t u32Off, const void *pvBuf, uint32_t u32Len, void *pvCtx);
    int (*pfErase)(uint32_t u32Block, void *pvCtx);
    void    *pvCtx;
    uint32_t u32BlockSize;
    uint32_t u32BlockCount;
} el15_blkdev_t;

typedef struct {
    lfs_t                  sLfs;
    struct lfs_config      sCfg;
    struct lfs_file_config sFileCfg;
    el15_blkdev_t          sDev;
    uint8_t                au8ReadBuf[el15LOG_CACHE_SZ];
    uint8_t                au8ProgBuf[el15LOG_CACHE_SZ];
    uint8_t                au8LookBuf[el15LOG_LOOKAHEAD_SZ];
    uint8_t                au8FileBuf[el15LOG_CACHE_SZ];
    bool                   bMounted;
    uint32_t               u32SessCount;
    uint32_t               u32EvtCount;
    uint32_t               u32WebSize;
    uint32_t               u32WebCrc32;
    uint32_t               u32WebExpSize;
    uint32_t               u32WebExpCrc;
    uint32_t               u32WebGot;
    bool                   bWebStaging;
} el15_storage_t;

uint8_t u8El15Crc8(const void *pvData, size_t xLen);
int     xEl15StorageMount(el15_storage_t *psSt, const el15_blkdev_t *psDev, bool bFormatOnErr);
void    vEl15StorageUnmount(el15_storage_t *psSt);

// Persistent CRC32 test profiles (/cfg/profiles.bin)
int     xEl15StorageSaveProfiles(el15_storage_t *psSt, const el15_prof_store_t *psProf);
int     xEl15StorageLoadProfiles(el15_storage_t *psSt, el15_prof_store_t *psProf);

// Persistent CRC32 instrument settings (/cfg/settings.bin)
int     xEl15StorageSaveSettings(el15_storage_t *psSt, const el15_settings_t *psCfg);
int     xEl15StorageLoadSettings(el15_storage_t *psSt, el15_settings_t *psCfg);

// Persistent CRC32 TRAN & LIST configuration (/cfg/seq.bin, P1 load-OFF gated)
int     xEl15StorageSaveSeq(el15_storage_t *psSt, const el15_seq_cfg_t *psSeq);
int     xEl15StorageLoadSeq(el15_storage_t *psSt, el15_seq_cfg_t *psSeq);
int     xEl15StorageSaveSeqCtrl(el15_storage_t *psSt, const el15_ctrl_t *psCtrl);
int     xEl15StorageLoadSeqCtrl(el15_storage_t *psSt, el15_ctrl_t *psCtrl);

// Persistent session telemetry log (/log/session.bin)
int     xEl15StorageAppendSession(el15_storage_t *psSt, el15_sess_rec_t sRec);
int     xEl15StorageAppendSessionBatch(el15_storage_t *psSt, const el15_sess_rec_t *psRecs, uint32_t u32Count);
int     xEl15StorageReadSession(el15_storage_t *psSt, uint32_t u32Idx, el15_sess_rec_t *psOut);
int     xEl15StorageClearSession(el15_storage_t *psSt);

// Freestanding error/fault event log (/log/events.bin)
int     xEl15StorageAppendEvent(el15_storage_t *psSt, uint32_t u32Time_ms, int16_t i16Code, uint16_t u16FaultMask);
int     xEl15StorageReadEvent(el15_storage_t *psSt, uint32_t u32Idx, el15_evt_rec_t *psOut);
int     xEl15StorageClearEvents(el15_storage_t *psSt);

// Hosted gzipped WebBLE console bundle (/web/app.gz, 12-byte EWEB header prefix)
int     xEl15StorageWebBegin(el15_storage_t *psSt, uint32_t u32Size, uint32_t u32Crc32);
int     xEl15StorageWebWrite(el15_storage_t *psSt, const uint8_t *pu8Data, uint32_t u32Len);
int     xEl15StorageWebFinish(el15_storage_t *psSt);
int     xEl15StorageWebRead(el15_storage_t *psSt, uint32_t u32Off, uint8_t *pu8Out, uint32_t u32Len);
void    vEl15StorageWebAbort(el15_storage_t *psSt);

#ifdef __cplusplus
}
#endif

#endif // EL15_STORAGE_H
