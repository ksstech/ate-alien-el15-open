/*
 * ATORCH T3 Open Firmware — Lock-Free SPSC BLE RX Ring with Exact Overflow & Reset Tracking
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd.
 */
#include "el15_rx_ring.h"

#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define EL15_BARRIER() __asm__ volatile("" ::: "memory")
#else
#define EL15_BARRIER() do {} while (0)
#endif

int el15_rx_ring_init(el15_rx_ring_t *r, uint8_t *buf, uint32_t cap)
{
    if (!r || !buf || cap < 2U || (cap & (cap - 1U)) != 0U) {
        return -1;
    }
    memset(r, 0, sizeof(*r));
    r->buf  = buf;
    r->cap  = cap;
    r->mask = cap - 1U;
    return 0;
}

void el15_rx_ring_mark_reset(el15_rx_ring_t *r)
{
    if (!r) {
        return;
    }
    r->dropping    = 0;
    r->gap_pending = 0;
    r->gap_need_lf = 0;
    r->reset_pos   = r->head;
    EL15_BARRIER();
    r->reset_seq   = r->reset_seq + 1U;
}

/* Record an overflow gap at `(pos, r->reset_seq)`.
 * Deduplicates ONLY when the previous queued entry has the same `pos` AND the
 * same `reset_seq` (R3-02). Returns 0 if recorded/deduped, -1 if ovf_q is full (R3-01).
 */
static int try_record_overflow(el15_rx_ring_t *r, uint32_t pos)
{
    uint32_t oh   = r->ovf_head;
    uint32_t ot   = r->ovf_tail;
    uint32_t rseq = r->reset_seq;

    if (oh != ot) {
        uint32_t idx = (oh - 1U) & EL15_RX_OVF_Q_MASK;
        if (r->ovf_q[idx].pos == pos && r->ovf_q[idx].rseq == rseq) {
            return 0; /* already recorded for this exact (pos, reset_seq) */
        }
    }
    if ((uint32_t)(oh - ot) >= EL15_RX_OVF_Q_CAP) {
        return -1; /* queue saturated */
    }
    uint32_t slot = oh & EL15_RX_OVF_Q_MASK;
    r->ovf_q[slot].pos  = pos;
    r->ovf_q[slot].rseq = rseq;
    EL15_BARRIER();
    r->ovf_head = oh + 1U;
    return 0;
}

size_t el15_rx_ring_push(el15_rx_ring_t *r, const uint8_t *data, size_t len)
{
    if (!r || !data || len == 0) {
        return 0;
    }

    size_t accepted = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];

        /* R3-01: overflow queue was full — accept zero bytes until a slot frees */
        if (r->gap_pending) {
            if (try_record_overflow(r, r->head) != 0) {
                /* Still saturated: drop byte and track line boundary */
                r->gap_need_lf = (b != '\n') ? 1U : 0U;
                continue;
            }
            /* Slot freed and gap is now recorded at unchanged r->head */
            r->gap_pending = 0;
            if (r->gap_need_lf) {
                r->gap_need_lf = 0;
                if (b != '\n') {
                    r->dropping = 1;
                }
                continue;
            }
            /* Previous dropped burst already ended on '\n': fall through and
             * attempt to push `b` as the start of a fresh line! */
        }

        if (r->dropping) {
            if (b == '\n') {
                r->dropping = 0;
            }
            continue;
        }

        uint32_t h = r->head;
        uint32_t t = r->tail;
        if ((uint32_t)(h - t) >= r->cap) {
            if (try_record_overflow(r, h) != 0) {
                r->gap_pending = 1;
                r->gap_need_lf = (b != '\n') ? 1U : 0U;
            } else if (b != '\n') {
                r->dropping = 1;
            }
            continue;
        }

        r->buf[h & r->mask] = b;
        EL15_BARRIER();
        r->head = h + 1U;
        accepted++;
    }
    return accepted;
}

el15_rx_pop_t el15_rx_ring_pop(el15_rx_ring_t *r, uint8_t *out_byte)
{
    if (!r) {
        return EL15_RX_POP_EMPTY;
    }

    /* 1. Connect/disconnect reset skips pre-reset bytes and strictly pre-reset gaps */
    uint32_t rseq = r->reset_seq;
    if (rseq != r->reset_ack) {
        EL15_BARRIER();
        uint32_t rpos = r->reset_pos;
        r->tail = rpos;
        while (r->ovf_tail != r->ovf_head) {
            uint32_t idx = r->ovf_tail & EL15_RX_OVF_Q_MASK;
            uint32_t ent_rseq = r->ovf_q[idx].rseq;
            /* R3-02: discard only gaps recorded BEFORE this reset_seq;
             * preserve post-reset gaps even when ent.pos == rpos. */
            if ((int32_t)(ent_rseq - rseq) < 0) {
                r->ovf_tail = r->ovf_tail + 1U;
            } else {
                break;
            }
        }
        EL15_BARRIER();
        r->reset_ack = rseq;
        return EL15_RX_POP_RESET;
    }

    /* 2. Exact stream-position overflow boundary check */
    if (r->ovf_tail != r->ovf_head) {
        uint32_t idx  = r->ovf_tail & EL15_RX_OVF_Q_MASK;
        uint32_t opos = r->ovf_q[idx].pos;
        if (r->tail == opos) {
            r->ovf_tail = r->ovf_tail + 1U;
            return EL15_RX_POP_OVERFLOW;
        }
    }

    /* 3. Pop next valid byte */
    uint32_t t = r->tail;
    if (t == r->head) {
        return EL15_RX_POP_EMPTY;
    }
    uint8_t b = r->buf[t & r->mask];
    EL15_BARRIER();
    r->tail = t + 1U;
    if (out_byte) {
        *out_byte = b;
    }
    return EL15_RX_POP_BYTE;
}
