// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_rx_ring.h — Lock-free SPSC RX ring with exact overflow and reset tracking
#ifndef EL15_RX_RING_H
#define EL15_RX_RING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EL15_RX_OVF_Q_CAP  8U // Power of two
#define EL15_RX_OVF_Q_MASK (EL15_RX_OVF_Q_CAP - 1U)

typedef enum {
    EL15_RX_POP_EMPTY    = 0,
    EL15_RX_POP_BYTE     = 1,
    EL15_RX_POP_RESET    = 2,
    EL15_RX_POP_OVERFLOW = 3,
} el15_rx_pop_t;

typedef struct {
    uint32_t u32Pos;  // Exact stream byte position of overflow gap
    uint32_t u32Rseq; // Reset sequence active when this gap was recorded (R3-02)
} el15_rx_ovf_ent_t;

typedef struct {
    uint8_t           *pu8Buf;
    uint32_t           u32Cap;        // Power of two
    uint32_t           u32Mask;       // u32Cap - 1

    // Producer-written
    volatile uint32_t  u32Head;
    uint8_t            u8Dropping;    // Discarding bytes through next '\n' after overflow
    uint8_t            u8GapPending;  // Overflow queue full: refuse bytes until slot frees (R3-01)
    uint8_t            u8GapNeedLf;   // While u8GapPending, whether mid-line (need '\n')
    volatile el15_rx_ovf_ent_t asOvfQ[EL15_RX_OVF_Q_CAP];
    volatile uint32_t  u32OvfHead;
    volatile uint32_t  u32ResetPos;
    volatile uint32_t  u32ResetSeq;

    // Consumer-written
    volatile uint32_t  u32Tail;
    volatile uint32_t  u32OvfTail;
    volatile uint32_t  u32ResetAck;
} el15_rx_ring_t;

int           xEl15RxRingInit(el15_rx_ring_t *psRing, uint8_t *pu8Buf, uint32_t u32Cap);
size_t        xEl15RxRingPush(el15_rx_ring_t *psRing, const uint8_t *pu8Data, size_t xLen);
void          vEl15RxRingMarkReset(el15_rx_ring_t *psRing);
el15_rx_pop_t eEl15RxRingPop(el15_rx_ring_t *psRing, uint8_t *pu8OutByte);

static inline bool bEl15RxRingIdle(const el15_rx_ring_t *psRing)
{
    return psRing &&
           psRing->u32Head == psRing->u32Tail &&
           psRing->u32OvfHead == psRing->u32OvfTail &&
           psRing->u32ResetSeq == psRing->u32ResetAck;
}

#ifdef __cplusplus
}
#endif

#endif // EL15_RX_RING_H
