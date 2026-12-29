// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_rx_ring.c — Lock-free SPSC RX ring with exact overflow and reset tracking
#include "el15_rx_ring.h"

#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define EL15_BARRIER() __asm__ volatile("" ::: "memory")
#else
#define EL15_BARRIER() do {} while (0)
#endif

int xEl15RxRingInit(el15_rx_ring_t *psRing, uint8_t *pu8Buf, uint32_t u32Cap)
{
    if (!psRing || !pu8Buf || u32Cap < 2U || (u32Cap & (u32Cap - 1U)) != 0U) {
        return -1;
    }
    memset(psRing, 0, sizeof(*psRing));
    psRing->pu8Buf  = pu8Buf;
    psRing->u32Cap  = u32Cap;
    psRing->u32Mask = u32Cap - 1U;
    return 0;
}

void vEl15RxRingMarkReset(el15_rx_ring_t *psRing)
{
    if (!psRing) {
        return;
    }
    psRing->u8Dropping   = 0U;
    psRing->u8GapPending = 0U;
    psRing->u8GapNeedLf  = 0U;
    psRing->u32ResetPos  = psRing->u32Head;
    EL15_BARRIER();
    psRing->u32ResetSeq  = psRing->u32ResetSeq + 1U;
}

static int xTryRecordOverflow(el15_rx_ring_t *psRing, uint32_t u32Pos)
{
    uint32_t u32Oh   = psRing->u32OvfHead;
    uint32_t u32Ot   = psRing->u32OvfTail;
    uint32_t u32Rseq = psRing->u32ResetSeq;

    if (u32Oh != u32Ot) {
        uint32_t u32Idx = (u32Oh - 1U) & EL15_RX_OVF_Q_MASK;
        if (psRing->asOvfQ[u32Idx].u32Pos == u32Pos && psRing->asOvfQ[u32Idx].u32Rseq == u32Rseq) {
            return 0;
        }
    }
    if ((uint32_t)(u32Oh - u32Ot) >= EL15_RX_OVF_Q_CAP) {
        return -1;
    }
    uint32_t u32Slot = u32Oh & EL15_RX_OVF_Q_MASK;
    psRing->asOvfQ[u32Slot].u32Pos  = u32Pos;
    psRing->asOvfQ[u32Slot].u32Rseq = u32Rseq;
    EL15_BARRIER();
    psRing->u32OvfHead = u32Oh + 1U;
    return 0;
}

size_t xEl15RxRingPush(el15_rx_ring_t *psRing, const uint8_t *pu8Data, size_t xLen)
{
    if (!psRing || !pu8Data || xLen == 0U) {
        return 0U;
    }

    size_t xAccepted = 0U;
    for (size_t xI = 0U; xI < xLen; xI++) {
        uint8_t u8B = pu8Data[xI];

        // R3-01: Overflow queue full; accept zero bytes until a slot frees
        if (psRing->u8GapPending) {
            if (xTryRecordOverflow(psRing, psRing->u32Head) != 0) {
                psRing->u8GapNeedLf = (u8B != '\n') ? 1U : 0U;
                continue;
            }
            psRing->u8GapPending = 0U;
            if (psRing->u8GapNeedLf) {
                psRing->u8GapNeedLf = 0U;
                if (u8B != '\n') {
                    psRing->u8Dropping = 1U;
                }
                continue;
            }
        }

        if (psRing->u8Dropping) {
            if (u8B == '\n') {
                psRing->u8Dropping = 0U;
            }
            continue;
        }

        uint32_t u32H = psRing->u32Head;
        uint32_t u32T = psRing->u32Tail;
        if ((uint32_t)(u32H - u32T) >= psRing->u32Cap) {
            if (xTryRecordOverflow(psRing, u32H) != 0) {
                psRing->u8GapPending = 1U;
                psRing->u8GapNeedLf  = (u8B != '\n') ? 1U : 0U;
            } else if (u8B != '\n') {
                psRing->u8Dropping = 1U;
            }
            continue;
        }

        psRing->pu8Buf[u32H & psRing->u32Mask] = u8B;
        EL15_BARRIER();
        psRing->u32Head = u32H + 1U;
        xAccepted++;
    }
    return xAccepted;
}

el15_rx_pop_t eEl15RxRingPop(el15_rx_ring_t *psRing, uint8_t *pu8OutByte)
{
    if (!psRing) {
        return EL15_RX_POP_EMPTY;
    }

    // 1. Connect/disconnect reset skips pre-reset bytes and strictly pre-reset gaps
    uint32_t u32Rseq = psRing->u32ResetSeq;
    if (u32Rseq != psRing->u32ResetAck) {
        EL15_BARRIER();
        uint32_t u32Rpos = psRing->u32ResetPos;
        psRing->u32Tail = u32Rpos;
        while (psRing->u32OvfTail != psRing->u32OvfHead) {
            uint32_t u32Idx     = psRing->u32OvfTail & EL15_RX_OVF_Q_MASK;
            uint32_t u32EntRseq = psRing->asOvfQ[u32Idx].u32Rseq;
            if ((int32_t)(u32EntRseq - u32Rseq) < 0) {
                psRing->u32OvfTail = psRing->u32OvfTail + 1U;
            } else {
                break;
            }
        }
        EL15_BARRIER();
        psRing->u32ResetAck = u32Rseq;
        return EL15_RX_POP_RESET;
    }

    // 2. Exact stream-position overflow boundary check
    if (psRing->u32OvfTail != psRing->u32OvfHead) {
        uint32_t u32Idx  = psRing->u32OvfTail & EL15_RX_OVF_Q_MASK;
        uint32_t u32Opos = psRing->asOvfQ[u32Idx].u32Pos;
        if (psRing->u32Tail == u32Opos) {
            psRing->u32OvfTail = psRing->u32OvfTail + 1U;
            return EL15_RX_POP_OVERFLOW;
        }
    }

    // 3. Pop next valid byte
    uint32_t u32T = psRing->u32Tail;
    if (u32T == psRing->u32Head) {
        return EL15_RX_POP_EMPTY;
    }
    uint8_t u8B = psRing->pu8Buf[u32T & psRing->u32Mask];
    EL15_BARRIER();
    psRing->u32Tail = u32T + 1U;
    if (pu8OutByte) {
        *pu8OutByte = u8B;
    }
    return EL15_RX_POP_BYTE;
}
