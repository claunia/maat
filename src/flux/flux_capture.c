/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>
#include <stddef.h>

#include "cpu.h"
#include "delay.h"
#include "flux_capture.h"
#include "flux_fiq.h"
#include "gw_protocol.h"
#include "led_status.h"
#include "memory_map.h"
#include "pinmap.h"
#include "reg_aic.h"
#include "reg_pio.h"
#include "reg_pmc.h"
#include "reg_tc.h"
#include "udp_core.h"
#include "usb_bulk.h"
#include "usb_descriptors.h"

/*
 * READ_FLUX (docs/spec/05-flux-capture.md).
 *
 * Capture hardware: /RDATA is TIOA2. Timer/counter 2 counts the sample
 * clock without ever being reset; a falling edge copies the count to
 * register A and raises the FIQ (src/flux/flux_fiq.S), which writes the
 * encoded stream to the flux buffer. The rising edge loads register B:
 * the timer only reloads A once B has been loaded.
 *
 * /INDEX is IRQ1, edge-triggered and forced to the same FIQ, where it is
 * timestamped with the running count.
 *
 * This file starts and stops the capture, copies the buffer to bulk IN
 * and applies the stop conditions. Their timing comes from the delay
 * timer (TC0, same clock), read once per loop: they are accurate to one
 * pass of the loop, a few tens of microseconds. The stream itself is
 * accurate to one tick, because the hardware takes the timestamps.
 *
 * Measurements (AT91SAM7S256 at MCK = 48.05 MHz, firmware built -Os, a
 * Gotek serving a 720 KiB MFM image at 233 000 transitions per second):
 *
 * - CPU time per flux transition: 0.73 us (35 MCK cycles), from interrupt
 *   entry to return. Method: a read loop that only counts its passes
 *   made 139 650 per second with no flux and 115 887 with flux; the
 *   difference is the time the interrupt took.
 * - That leaves 83 % of the CPU for the read loop at DD rates and about
 *   73 % at HD rates (375 000 transitions per second; calculated).
 * - Bulk IN through this path carries 870 kB/s (SOURCE_BYTES, through
 *   three hubs), against about 233 kB/s needed for DD and 375 kB/s for HD.
 * - Shortest interval: the handler reads a capture about 0.35 us after
 *   its edge when it isn't delayed. The worst delay is the longest
 *   instruction it can interrupt plus the few instructions that mask the
 *   FIQ in flux_fiq.S, about 0.4 us more. Transitions 0.8 us apart or
 *   more are therefore always captured separately; closer ones can be
 *   merged into one interval, which the overrun counter reports. No
 *   overrun was seen in any DD or HD read.
 * - HD (a 500 kbit/s MFM image, up to 485 000 transitions per second):
 *   the stream went out at up to 485 kB/s with no overrun and no buffer
 *   overflow.
 * - Accuracy: every interval read from the Gotek fixtures DSKA0080 (DD)
 *   and DSKA0085 (HD) equals the image's, over 12 revolutions each; no
 *   interval is more than 1 tick away from a whole number of bit cells
 *   at HD.
 */

_Static_assert(offsetof(flux_fiq_state_t, index_count) == FLUX_STATE_INDEX_COUNT, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, overruns) == FLUX_STATE_OVERRUNS, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, ring_full) == FLUX_STATE_RING_FULL, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_mask) == FLUX_STATE_INDEX_MASK, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, index_masked) == FLUX_STATE_INDEX_MASKED, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, save_r0) == FLUX_STATE_SAVE_R0, "flux_fiq.h offsets");
_Static_assert(offsetof(flux_fiq_state_t, save_r1) == FLUX_STATE_SAVE_R1, "flux_fiq.h offsets");

#define FLUX_BUF ((uint8_t *)FLUX_BUF_START)

#define NO_INDEX_TICKS 48054857u /* 2.0 s (5.2) */
#define TICKS_PER_US 24u

#define CAPTURE_MODE (TC_CMR_TCCLKS_MCK2 | TC_CMR_LDRA_FALLING | TC_CMR_LDRB_RISING)
#define CAPTURE_SOURCES ((1u << AIC_SRC_TC2) | (1u << AIC_SRC_IRQ1))

flux_fiq_state_t flux_fiq_state;

static uint32_t last_overruns;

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

static void capture_start(const flux_read_args_t *args)
{
    flux_fiq_state.index_count  = 0;
    flux_fiq_state.overruns     = 0;
    flux_fiq_state.ring_full    = 0;
    flux_fiq_state.index_mask   = args->index_mask;
    flux_fiq_state.index_masked = 0;

    flux_fiq_setup(FLUX_BUF);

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

#ifdef MAAT_TEST_CAPTURE_GAP_MS
    /* Test builds only: ignore flux for a while, so the stream starts
     * with a long gap that has index pulses in it. A drive emulator
     * can't produce one. */
    delay_ms(MAAT_TEST_CAPTURE_GAP_MS);
    TC2->TC_CMR = CAPTURE_MODE;
#endif
}

static void capture_stop(void)
{
    cpu_fiq_disable();
    AIC->AIC_IDCR = CAPTURE_SOURCES;
    TC2->TC_IDR   = 0xFFFFFFFFu;
    TC2->TC_CCR   = TC_CCR_CLKDIS;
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

    capture_start(args);

    for(;;)
    {
        uint8_t *head;
        uint32_t available;
        uint16_t count;

        usb_bulk_poll();
        led_status_update();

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

        if(available == 0 && flux_fiq_state.ring_full) available = FLUX_BUF_SIZE;

        while(available > 0)
        {
            uint32_t chunk = (uint32_t)(FLUX_BUF + FLUX_BUF_SIZE - tail);
            uint32_t sent;

            if(chunk > available) chunk = available;

            sent = usb_bulk_tx_direct(tail, chunk);

            if(sent == 0) break;

            tail += sent;
            available -= sent;

            if(tail == FLUX_BUF + FLUX_BUF_SIZE) tail = FLUX_BUF;

            /* Once the ring is full nothing more is written, and "tail
             * equals head" must keep meaning full until it is empty. */
            if(!flux_fiq_state.ring_full) flux_fiq_set_tail(tail);

            gw_dispatch_bw_account(sent);
        }

        if(!capturing)
        {
            if(available == 0) break;

            continue;
        }

        count = (uint16_t)TC0->TC_CV;
        elapsed += (uint16_t)(count - last_count);
        last_count = count;

        if(flux_fiq_state.ring_full)
        {
            /* The handler has already stopped itself (5.4). Everything in
             * the ring is intact and still goes out. */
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

    (void)usb_bulk_tx_write(&eos, 1);

    return status;
}
