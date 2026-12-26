// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_atk_proto.h — Optional compile-gated Alientek atk-xtool BT protocol compatibility
// Coexists cleanly with ASCII SCPI on USART1 BT via 0xAF binary start-byte demux.
// Wire specification verified from eez-load-el15/docs/protocol.md (S1/S2/HW).
#ifndef EL15_ATK_PROTO_H
#define EL15_ATK_PROTO_H

#include "el15_config.h"
#include "el15_ctrl.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15ATK_MAGIC_REQ       0xAFU
#define el15ATK_MAGIC_RSP       0xDFU
#define el15ATK_DEV_ID          0x0307U
#define el15ATK_DEV_BCAST       0xFFFFU
#define el15ATK_MAX_DATA        16U
#define el15ATK_TIMEOUT_MS      100U

typedef int (*el15_atk_write_fn)(const void *pvData, int iLen, void *pvUd);

typedef struct {
    el15_ctrl_t       *psCtrl;
    el15_atk_write_fn  pfWrite;
    void              *pvUd;
    uint8_t            u8HwVer_x10;  // 10 = HW 1.0 (SC1641), 20 = HW 2.0 (LTD2220)
    uint8_t            u8AppVer_x10; // e.g. 18 = v1.8 compat
    uint8_t            au8Rx[5U + el15ATK_MAX_DATA + 1U];
    uint8_t            u8Pos;
    uint8_t            u8Expected;
    uint32_t           u32LastByte_ms;
    uint32_t           u32FramesOk;
    uint32_t           u32FramesErr;
} el15_atk_proto_t;

#if EL15_ENABLE_ATK_PROTO

void vEl15AtkInit(el15_atk_proto_t *psAtk, el15_ctrl_t *psCtrl,
                  el15_atk_write_fn pfWrite, void *pvUd, uint8_t u8HwVer_x10);

// Feeds one RX byte from BT stream. Returns true if consumed by atk-xtool binary framing
// (0xAF start or active frame), or false if byte belongs to ASCII SCPI.
bool bEl15AtkFeedByte(el15_atk_proto_t *psAtk, uint8_t u8Byte, uint32_t u32Now_ms);

// Utility: computes Alientek 8-bit additive checksum (-sum(bytes)) & 0xFF.
uint8_t u8El15AtkChecksum(const uint8_t *pu8Buf, uint32_t u32Len);

#else

static inline void vEl15AtkInit(el15_atk_proto_t *psAtk, el15_ctrl_t *psCtrl,
                                el15_atk_write_fn pfWrite, void *pvUd, uint8_t u8HwVer_x10)
{
    (void)psAtk; (void)psCtrl; (void)pfWrite; (void)pvUd; (void)u8HwVer_x10;
}

static inline bool bEl15AtkFeedByte(el15_atk_proto_t *psAtk, uint8_t u8Byte, uint32_t u32Now_ms)
{
    (void)psAtk; (void)u8Byte; (void)u32Now_ms;
    return false;
}

#endif // EL15_ENABLE_ATK_PROTO

#ifdef __cplusplus
}
#endif

#endif // EL15_ATK_PROTO_H
