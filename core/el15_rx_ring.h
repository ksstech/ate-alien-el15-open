/*
 * ATORCH T3 Open Firmware — Lock-Free SPSC BLE RX Ring with Exact Overflow & Reset Tracking
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.
 *
 * Pure C99, zero SDK dependencies — host-testable (R2-01, R3-01, R3-02).
 */
#ifndef EL15_RX_RING_H
#define EL15_RX_RING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EL15_RX_OVF_Q_CAP  8U /* power of two */
#define EL15_RX_OVF_Q_MASK (EL15_RX_OVF_Q_CAP - 1U)

typedef enum {
    EL15_RX_POP_EMPTY    = 0,
    EL15_RX_POP_BYTE     = 1,
    EL15_RX_POP_RESET    = 2,
    EL15_RX_POP_OVERFLOW = 3,
} el15_rx_pop_t;

typedef struct {
    uint32_t pos;  /* exact stream byte position of overflow gap */
    uint32_t rseq; /* reset_seq active when this gap was recorded (R3-02) */
} el15_rx_ovf_ent_t;

typedef struct {
    uint8_t          *buf;
    uint32_t          cap;          /* power of two */
    uint32_t          mask;         /* cap - 1 */

    /* Producer-written */
    volatile uint32_t head;
    uint8_t           dropping;     /* discarding bytes through next '\n' after overflow */
    uint8_t           gap_pending;  /* ovf_q was full: refuse all bytes until slot frees (R3-01) */
    uint8_t           gap_need_lf;  /* while gap_pending, whether we are mid-line (need '\n') */
    volatile el15_rx_ovf_ent_t ovf_q[EL15_RX_OVF_Q_CAP];
    volatile uint32_t ovf_head;
    volatile uint32_t reset_pos;
    volatile uint32_t reset_seq;

    /* Consumer-written */
    volatile uint32_t tail;
    volatile uint32_t ovf_tail;
    volatile uint32_t reset_ack;
} el15_rx_ring_t;

/* Initialize ring with power-of-two backing buffer `buf` of size `cap`.
 * Returns 0 on success, -1 on invalid arguments.
 */
int el15_rx_ring_init(el15_rx_ring_t *r, uint8_t *buf, uint32_t cap);

/* Producer (btstack task): push incoming bytes into the ring.
 * On full ring, records exact stream position of the gap and drops bytes through
 * the next '\n' (inclusive). If the overflow-marker queue itself is full, enters
 * `gap_pending` and accepts zero bytes until a queue slot frees (never splices lines).
 * Returns number of bytes accepted into the ring.
 */
size_t el15_rx_ring_push(el15_rx_ring_t *r, const uint8_t *data, size_t len);

/* Producer (btstack task): mark connect/disconnect stream reset at current `head`.
 * Bytes pushed AFTER this call are preserved; pre-reset bytes and pre-reset overflow
 * markers are skipped by consumer, while post-reset overflow markers (even at reset_pos)
 * are preserved.
 */
void el15_rx_ring_mark_reset(el15_rx_ring_t *r);

/* Consumer (scpi task): pop next event or byte in stream order.
 * - EL15_RX_POP_RESET:    caller resets line assembler; tail advanced to reset_pos.
 * - EL15_RX_POP_OVERFLOW: tail reached exact overflow gap; caller resets line assembler
 *                       (discarding partial truncated prefix) and queues SCPI -363.
 * - EL15_RX_POP_BYTE:     *out_byte holds next valid byte.
 * - EL15_RX_POP_EMPTY:    no pending events or bytes.
 */
el15_rx_pop_t el15_rx_ring_pop(el15_rx_ring_t *r, uint8_t *out_byte);

#ifdef __cplusplus
}
#endif

#endif /* EL15_RX_RING_H */
