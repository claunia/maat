/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>
#include <stddef.h>

#include "cpu.h"
#include "delay.h"
#include "flux_capture.h"
#include "flux_encode.h"
#include "flux_fiq.h"
#include "gw_protocol.h"
#include "led_status.h"
#include "memory_map.h"
#include "pinmap.h"
#include "reg_aic.h"
#include "reg_pio.h"
#include "reg_pmc.h"
#include "reg_tc.h"
#include "tc_tick.h"
#include "udp_core.h"
#include "usb_bulk.h"
#include "usb_descriptors.h"
#include "vectors.h"

/*
 * READ_FLUX (docs/spec/05-flux-capture.md).
 *
 * Capture hardware: /RDATA is TIOA2. Every falling edge triggers timer/
 * counter 2, which copies its count (the interval since the previous
 * edge) to register A, restarts from zero and raises the FIQ
 * (src/flux/flux_fiq.S). The handler writes the encoded stream to the
 * flux buffer.
 *
 * /INDEX is IRQ1, edge-triggered and forced to the same FIQ, which takes
 * the running count as the time since the last transition and queues the
 * pulse; this file writes it into the stream at the right point.
 *
 * With the packed encoding (05-flux-capture.md, 5.6) one of the
 * _fiq_packed_N handlers writes codes instead, and checks the buffer
 * against flux_fiq_state.tail once every 256 bytes. An index pulse
 * writes nothing there: it leaves the bits that were waiting in its queue
 * entry, and the next capture leaves its interval there too. This loop
 * writes them (send_packed_index),
 * where the pulse was, so the handler stays as short as the standard one.
 *
 * This file starts and stops the capture, copies the buffer to bulk IN
 * and applies the stop conditions. Their timing comes from the delay
 * timer (TC0, same clock), read once per loop: they are accurate to one
 * pass of the loop, a few tens of microseconds. The stream itself is
 * accurate to one tick, because the hardware takes the timestamps.
 *
 * Measurements (AT91SAM7S256 at MCK = 48.05 MHz, firmware built -Os):
 *
 * - CPU time per flux transition: 0.64 us (31 MCK cycles), from interrupt
 *   entry to return. Method: a read loop that only counts its passes ran
 *   116 290 times a second with no flux and 82 885 times with a real
 *   PC drive delivering 447 000 transitions a second (HD); the
 *   difference is the time the interrupt took. That leaves 71 % of the
 *   CPU for the read loop at HD rates.
 * - Bulk IN through this path carries 870 kB/s (SOURCE_BYTES, through
 *   three hubs), against about 233 kB/s needed for DD and 450 kB/s for HD.
 * - Shortest interval: the handler reads register A within about 0.4 us
 *   of its edge, and nothing masks the FIQ for longer than a few
 *   instructions. Two transitions closer than that would lose one, which
 *   the overrun counter reports and the read fails on. None was seen.
 * - Real drive (PC 3.5" HD drive, 1.44 MiB disk, IBM PC unit 0): 120
 *   reads of 3 revolutions, 41 million transitions, no overrun and no
 *   buffer overflow; "gw read --format ibm.1440" found 2880 of 2880
 *   sectors on the first pass.
 * - Gotek (HFE images): every interval read from the fixtures DSKA0080
 *   (DD) and DSKA0085 (HD) equals the image's, over 12 revolutions each;
 *   no interval is more than 1 tick away from a whole number of bit
 *   cells at HD.
 * - Gotek serving a 2.88 MB IMG (ED, 1 Mbit/s), packed encoding, width 5,
 *   base 20: all 160 tracks read on the first attempt, 2 revolutions
 *   each, no overrun and no overflow; the sectors rebuild the IMG byte for
 *   byte. 0.625 stream bytes per transition, about 587 kB/s on the
 *   zero-filled tracks that overflow with the standard encoding. The
 *   same with no pause after each seek, so that every read starts in
 *   the ~9 ms without flux a Gotek leaves while it loads the track: all
 *   160 tracks, in one maat_test session and in one per track. Before
 *   long intervals were left to the read loop, the transition after
 *   such a gap took the slow path and most of those reads overran.
 * - Index pulses at ED, measured with timer/counter 0: a Gotek puts a
 *   transition right after the pulse, and the handlers must read the
 *   capture register before each next transition loads it. The packed
 *   index path takes about 25 ticks (26 with the probe); an earlier
 *   version that wrote the escape itself took over 50, and lost a
 *   transition at a quarter of the pulses.
 */

_Static_assert(offsetof(flux_fiq_state_t, save_r0) == FLUX_STATE_SAVE_R0, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, save_r1) == FLUX_STATE_SAVE_R1, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, save_lr) == FLUX_STATE_SAVE_LR, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_count) == FLUX_STATE_INDEX_COUNT, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, overruns) == FLUX_STATE_OVERRUNS, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, ring_full) == FLUX_STATE_RING_FULL, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_mask) == FLUX_STATE_INDEX_MASK, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_masked) == FLUX_STATE_INDEX_MASKED, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, save_sr) == FLUX_STATE_SAVE_SR, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_taken) == FLUX_STATE_INDEX_TAKEN, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_queue) == FLUX_STATE_INDEX_QUEUE, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, offset) == FLUX_STATE_OFFSET, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, tail) == FLUX_STATE_TAIL, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, after_index) == FLUX_STATE_AFTER_INDEX, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, race_count) == FLUX_STATE_RACE_COUNT, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, defer_count) == FLUX_STATE_DEFER_COUNT, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, defer_taken) == FLUX_STATE_DEFER_TAKEN, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, defer_raw) == FLUX_STATE_DEFER_RAW, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, defer_limit) == FLUX_STATE_DEFER_LIMIT, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, defer_queue) == FLUX_STATE_DEFER_QUEUE, "flux_fiq.h offsets");
_Static_assert(sizeof(flux_fiq_state.defer_queue[0]) == 16, "flux_fiq.S indexes the defer queue in steps of 16");
_Static_assert(sizeof(flux_fiq_state.index_queue[0]) == 16, "flux_fiq.S indexes the queue in steps of 16");

#define FLUX_BUF ((uint8_t *)FLUX_BUF_START)

#define NO_INDEX_TICKS 48054857u /* 2.0 s (5.2) */
#define TICKS_PER_US 24u

/* Every falling edge of TIOA2 triggers the timer: the count goes to
 * register A and the counter restarts from zero (flux_fiq.S). */
#define CAPTURE_MODE (TC_CMR_TCCLKS_MCK2 | TC_CMR_ABETRG | TC_CMR_ETRGEDG_FALLING | TC_CMR_LDRA_FALLING)
#define CAPTURE_SOURCES ((1u << AIC_SRC_TC2) | (1u << AIC_SRC_IRQ1))

flux_fiq_state_t flux_fiq_state;

static uint32_t last_overruns;

/* 04-protocol.md, 4.8.2: off by default. */
static uint32_t encoding_width;
static uint32_t encoding_base;

void flux_capture_set_encoding(uint32_t width, uint32_t base)
{
    encoding_width = width;
    encoding_base  = base;
}

void flux_capture_get_encoding(uint32_t *width, uint32_t *base)
{
    *width = encoding_width;
    *base  = encoding_base;
}

void flux_capture_reset_encoding(void) { flux_capture_set_encoding(0, 0); }

uint32_t flux_capture_overruns(void) { return last_overruns; }

void flux_capture_init(void)
{
    PMC->PMC_PCER = 1u << PID_TC2;

    TC2->TC_CCR = TC_CCR_CLKDIS;
    TC2->TC_IDR = 0xFFFFFFFFu;

    /* /RDATA to TIOA2 (peripheral B), /INDEX to IRQ1 (peripheral A). Both
     * stay inputs and keep their pull-ups; GET_PIN still reads them. */
    PIOA->PIO_BSR = 1u << PIN_RDATA;
    PIOA->PIO_ASR = 1u << PIN_INDEX;
    PIOA->PIO_PDR = (1u << PIN_RDATA) | (1u << PIN_INDEX);

    AIC->AIC_IDCR              = CAPTURE_SOURCES;
    AIC->AIC_SMR[AIC_SRC_TC2]  = AIC_SRCTYPE_INT_LEVEL_SENSITIVE;
    AIC->AIC_SMR[AIC_SRC_IRQ1] = AIC_SRCTYPE_EXT_NEGATIVE_EDGE;
    AIC->AIC_FFER              = CAPTURE_SOURCES;
}

static void capture_start(const flux_read_args_t *args, bool packed)
{
    flux_fiq_state.index_count  = 0;
    flux_fiq_state.overruns     = 0;
    flux_fiq_state.ring_full    = 0;
    flux_fiq_state.index_mask   = args->index_mask;
    flux_fiq_state.index_masked = 0;
    flux_fiq_state.index_taken  = 0;

    if(packed)
    {
        static void (*const handlers[])(void) = {_fiq_packed_4, _fiq_packed_5, _fiq_packed_6};

        flux_fiq_state.offset      = 0;
        flux_fiq_state.tail        = FLUX_BUF;
        flux_fiq_state.after_index = &flux_fiq_state.index_queue[0].after;
        flux_fiq_state.defer_count = 0;
        flux_fiq_state.defer_taken = 0;
        flux_fiq_state.defer_limit = FLUX_DEFER_QUEUE_LEN;
        flux_fiq_setup_packed(FLUX_BUF, FLUX_PACKED_CONTROL(encoding_width, encoding_base) |
                                            (args->index_mask ? FLUX_PACKED_DEBOUNCE : 0u));
        vectors_set_fiq(handlers[encoding_width - FLUX_PACKED_WIDTH_MIN]);
    }
    else
    {
        flux_fiq_setup(FLUX_BUF);
        flux_fiq_set_tail(flux_fiq_stop_point(FLUX_BUF, FLUX_BUF, FLUX_BUF_SIZE));
        vectors_set_fiq(_fiq_handler);
    }

#ifdef MAAT_TEST_CAPTURE_GAP_MS
    TC2->TC_CMR = TC_CMR_TCCLKS_MCK2; /* no captures yet */
#else
    TC2->TC_CMR = CAPTURE_MODE;
#endif
    /* Forget whatever the previous read left in the timer. */
    (void)TC2->TC_SR;
    (void)TC2->TC_RA;
    (void)TC2->TC_RB;
    AIC->AIC_ICCR = CAPTURE_SOURCES;

    /* Everything is armed before the counter runs, so the handler is
     * ready for the very first transition. The timer captures nothing
     * while its clock is stopped. */
    TC2->TC_IER   = TC_SR_LDRAS | TC_SR_COVFS;
    AIC->AIC_IECR = CAPTURE_SOURCES;
    cpu_fiq_enable();

    /* The sample cursor starts here: the counter restarts from 0. */
    TC2->TC_CCR = TC_CCR_CLKEN | TC_CCR_SWTRG;
}

static void capture_stop(void)
{
    cpu_fiq_disable();
    AIC->AIC_IDCR = CAPTURE_SOURCES;
    TC2->TC_IDR   = 0xFFFFFFFFu;
    TC2->TC_CCR   = TC_CCR_CLKDIS;
}

/* Sends FLUXOP_INDEX for a pulse `ticks` after the sample cursor,
 * preceded by FLUXOP_SPACE for every whole chunk the offset holds (the
 * capture interrupt has moved its cursor by the same amount). False if
 * the host went away or aborted. */
static bool send_index(uint32_t ticks)
{
    uint8_t op[6];

    for(; ticks >= FLUX_SPACE_CHUNK; ticks -= FLUX_SPACE_CHUNK)
    {
        op[0] = 0xFF;
        op[1] = FLUXOP_SPACE;
        flux_encode_n28(FLUX_SPACE_CHUNK, op + 2);

        if(!usb_bulk_tx_write(op, sizeof(op))) return false;
    }

    op[0] = 0xFF;
    op[1] = FLUXOP_INDEX;
    flux_encode_n28(ticks, op + 2);
    gw_dispatch_bw_account(sizeof(op));

    return usb_bulk_tx_write(op, sizeof(op));
}

/* Packed encoding: an escape opened by an index pulse, not closed yet by
 * the interval after it (the capture stopped first). */
static bool packed_escape_open;

/* Packed encoding: an index pulse at its place in the stream (flux_fiq.S
 * leaves this to the read loop): the bits that were waiting, ESC and
 * padding (unless an earlier pulse opened the escape), the INDEX opcode,
 * then the interval after the pulse in byte form. `after` is that
 * interval, 0 if none came, or FLUX_AFTER_ANOTHER_INDEX. False if the host
 * went away or aborted. */
static bool send_packed_index(uint32_t slot, uint32_t after)
{
    flux_packed_t p;
    uint8_t       out[FLUX_PACKED_MAX_BYTES];
    size_t        len;
    uint32_t      bits = flux_fiq_state.index_queue[slot].bits;

    flux_packed_init(&p, encoding_width, encoding_base);
    p.acc     = bits & 0x00FFFFFFu;
    p.bits    = bits >> 24;
    p.escaped = packed_escape_open;
    len       = flux_packed_escape(&p, out);
    gw_dispatch_bw_account(len);

    if(!usb_bulk_tx_write(out, len) || !send_index(flux_fiq_state.index_queue[slot].ticks)) return false;

    packed_escape_open = after == 0 || after == FLUX_AFTER_ANOTHER_INDEX;

    if(packed_escape_open) return true;

    len = flux_packed_interval(&p, after, out);
    gw_dispatch_bw_account(len);

    return usb_bulk_tx_write(out, len);
}

/* Packed encoding: an interval the handler left to the read loop
 * (flux_fiq.S, fiq_p_capture), at its place in the stream: the bits that
 * were waiting, ESC and padding (unless an index pulse opened the escape),
 * then the interval in byte form. False if the host went away or aborted. */
static bool send_packed_deferred(uint32_t slot)
{
    flux_packed_t p;
    uint8_t       out[FLUX_PACKED_MAX_BYTES];
    size_t        len;
    uint32_t      bits  = flux_fiq_state.defer_queue[slot].bits;
    uint32_t      value = flux_fiq_state.defer_queue[slot].value;

    flux_packed_init(&p, encoding_width, encoding_base);
    p.acc     = bits & 0x00FFFFFFu;
    p.bits    = bits >> 24;
    p.escaped = packed_escape_open;
    len       = flux_packed_escape(&p, out);
    gw_dispatch_bw_account(len);

    if(!usb_bulk_tx_write(out, len)) return false;

    /* A gap too long for one FLUXOP_SPACE goes as several, as the
     * standard handler sends it. */
    for(; value >= FLUX_SPACE_CHUNK + 4096u; value -= FLUX_SPACE_CHUNK)
    {
        out[0] = 0xFF;
        out[1] = FLUXOP_SPACE;
        flux_encode_n28(FLUX_SPACE_CHUNK, out + 2);
        gw_dispatch_bw_account(6);

        if(!usb_bulk_tx_write(out, 6)) return false;
    }

    len                = flux_packed_interval(&p, value, out);
    packed_escape_open = false;
    gw_dispatch_bw_account(len);

    return usb_bulk_tx_write(out, len);
}

/* Packed encoding: the end of the stream (05-flux-capture.md, 5.6.5):
 * the bits the handler still holds, ESC and padding unless an index
 * pulse left an escape open, then 0x00. False if the host went away or
 * aborted. */
static bool send_packed_end(void)
{
    flux_packed_t p;
    uint8_t       out[FLUX_PACKED_MAX_BYTES];
    size_t        len;

    uint32_t control;

    flux_packed_init(&p, encoding_width, encoding_base);
    p.acc     = flux_fiq_packed_bits(&control);
    p.bits    = control & 0xFFu;
    p.escaped = packed_escape_open;

    /* The capture stopped during a long gap: the bits before it wait in
     * the entry prepared for its interval, which never came. */
    if(control & FLUX_PACKED_GAP)
    {
        uint32_t bits = flux_fiq_state.defer_queue[flux_fiq_state.defer_count & (FLUX_DEFER_QUEUE_LEN - 1u)].bits;

        p.acc  = bits & 0x00FFFFFFu;
        p.bits = bits >> 24;
    }

    len = flux_packed_eos(&p, out);

    return usb_bulk_tx_write(out, len);
}

uint8_t flux_capture_read(const flux_read_args_t *args)
{
    uint8_t *tail        = FLUX_BUF;
    uint8_t  status      = GW_ACK_OKAY;
    bool     capturing   = true;
    uint32_t elapsed     = 0; /* ticks since the start of the read */
    uint32_t index_seen  = 0;
    uint32_t index_at    = 0; /* `elapsed` when the last index pulse was noticed */
    uint32_t mask_at     = 0;
    bool     mask_timing = false;
    uint16_t last_count  = (uint16_t)TC0->TC_CV;
    uint8_t  eos         = 0;
    bool     packed      = encoding_width != 0;

    uint32_t serviced_ms = tick_ms_now() - 1u;

    packed_escape_open = false;
    capture_start(args, packed);

    for(;;)
    {
        uint8_t *head;
        uint32_t available;
        uint16_t count;

        /* Housekeeping once a millisecond: the stream itself goes through
         * usb_bulk_tx_direct(), which services the IN endpoint on its own,
         * and every pass counts at ED rates. */
        if(tick_ms_now() != serviced_ms)
        {
            serviced_ms = tick_ms_now();
            usb_bulk_poll();
            led_status_update();
        }

        if(!usb_is_configured() || usb_abort_pending())
        {
            /* Aborted: no end-of-stream (5.2). */
            capture_stop();
            last_overruns = flux_fiq_state.overruns;

            return GW_ACK_OKAY;
        }

        /* Copy what the capture has produced to the endpoint. */
        head      = flux_fiq_head();
        available = (uint32_t)(head - tail) & (FLUX_BUF_SIZE - 1u);

        for(;;)
        {
            uint32_t chunk = (uint32_t)(FLUX_BUF + FLUX_BUF_SIZE - tail);
            uint32_t sent;

            /* An interval the packed handler left here goes out once the
             * index pulses queued before it have (they are at this same
             * place, or earlier). */
            if(flux_fiq_state.defer_taken != flux_fiq_state.defer_count)
            {
                uint32_t slot     = flux_fiq_state.defer_taken & (FLUX_DEFER_QUEUE_LEN - 1u);
                uint32_t distance = (uint32_t)(flux_fiq_state.defer_queue[slot].position - tail) & (FLUX_BUF_SIZE - 1u);

                if(distance == 0 &&
                   (int32_t)(flux_fiq_state.index_taken - flux_fiq_state.defer_queue[slot].after_indexes) >= 0)
                {
                    if(!send_packed_deferred(slot)) break;

                    flux_fiq_state.defer_taken++;
                    flux_fiq_state.defer_limit = flux_fiq_state.defer_taken + FLUX_DEFER_QUEUE_LEN;

                    continue;
                }

                if(chunk > distance) chunk = distance;
            }

            /* An index pulse recorded at this point of the stream goes
             * out before the bytes that follow it. */
            if(flux_fiq_state.index_taken != flux_fiq_state.index_count)
            {
                uint32_t slot     = flux_fiq_state.index_taken & (FLUX_INDEX_QUEUE_LEN - 1u);
                uint32_t distance = (uint32_t)(flux_fiq_state.index_queue[slot].position - tail) & (FLUX_BUF_SIZE - 1u);

                if(distance == 0)
                {
                    if(!packed)
                    {
                        if(!send_index(flux_fiq_state.index_queue[slot].ticks)) break;
                    }
                    else
                    {
                        /* The interval after the pulse goes with it: wait
                         * for it while the capture runs. */
                        uint32_t after = flux_fiq_state.index_queue[slot].after;

                        if(after == 0 && capturing) break;

                        if(!send_packed_index(slot, after)) break;
                    }

                    flux_fiq_state.index_taken++;

                    continue;
                }

                if(chunk > distance) chunk = distance;
            }

            if(available == 0) break;

            if(chunk > available) chunk = available;

            sent = usb_bulk_tx_direct(tail, chunk);

            if(sent == 0) break;

            tail += sent;
            available -= sent;

            if(tail == FLUX_BUF + FLUX_BUF_SIZE) tail = FLUX_BUF;

            /* Both handlers stop short of the read position, so "tail
             * equals head" always means empty. */
            if(packed)
                flux_fiq_state.tail = tail;
            else if(!flux_fiq_state.ring_full)
                flux_fiq_set_tail(flux_fiq_stop_point(tail, FLUX_BUF, FLUX_BUF_SIZE));

            gw_dispatch_bw_account(sent);
        }

        if(!capturing)
        {
            if(available == 0 && flux_fiq_state.index_taken == flux_fiq_state.index_count &&
               flux_fiq_state.defer_taken == flux_fiq_state.defer_count)
                break;

            continue;
        }

        count = (uint16_t)TC0->TC_CV;
        elapsed += (uint16_t)(count - last_count);
        last_count = count;

#ifdef MAAT_TEST_CAPTURE_GAP_MS
        /* Test builds only: ignore flux for a while, so the stream starts
         * with a long gap that has index pulses in it. A drive can't
         * produce one. Until then the timer only counts. */
        if(TC2->TC_CMR != CAPTURE_MODE && elapsed >= MAAT_TEST_CAPTURE_GAP_MS * 24027u) TC2->TC_CMR = CAPTURE_MODE;
#endif

        if(flux_fiq_state.ring_full)
        {
            /* The handler has already stopped itself (5.4). Everything in
             * the ring is intact and still goes out. */
            status = GW_ACK_FLUX_OVERFLOW;
        }
        else if(flux_fiq_state.index_count - flux_fiq_state.index_taken > FLUX_INDEX_QUEUE_LEN)
        {
            /* The handlers' short index paths don't check the queue for
             * room: an entry was overwritten before it was sent. */
            status = GW_ACK_FLUX_OVERFLOW;
        }
        else if(flux_fiq_state.overruns != 0)
        {
            /* A transition was merged with its neighbour: the read has
             * failed. What was captured still goes out, then EOS. */
            status = GW_ACK_FLUX_OVERFLOW;
        }
        else if(args->ticks != 0 && elapsed >= args->ticks)
            ;
        else if(args->max_index != 0)
        {
            uint32_t index_count = flux_fiq_state.index_count;

            if(index_count != index_seen)
            {
                index_seen = index_count;
                index_at   = elapsed;
            }

            if(index_seen >= args->max_index)
            {
                if(elapsed - index_at < args->linger) goto keep_capturing;
            }
            else if(elapsed - index_at >= NO_INDEX_TICKS)
                status = GW_ACK_NO_INDEX;
            else
                goto keep_capturing;
        }
        else
            goto keep_capturing;

        capture_stop();
        capturing = false;

        continue;

    keep_capturing:
        /* Index debounce: the handler masked the input; open it again
         * when the mask time is over. */
        if(flux_fiq_state.index_masked)
        {
            if(!mask_timing)
            {
                mask_timing = true;
                mask_at     = elapsed;
            }
            else if(elapsed - mask_at >= args->index_mask * TICKS_PER_US)
            {
                mask_timing                 = false;
                flux_fiq_state.index_masked = 0;
                AIC->AIC_ICCR               = 1u << AIC_SRC_IRQ1;
                AIC->AIC_IECR               = 1u << AIC_SRC_IRQ1;
            }
        }
    }

    last_overruns = flux_fiq_state.overruns;

    if(packed)
        (void)send_packed_end();
    else
        (void)usb_bulk_tx_write(&eos, 1);

    return status;
}
