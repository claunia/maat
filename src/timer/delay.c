/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "delay.h"
#include "reg_pmc.h"
#include "reg_tc.h"
#include "udp_core.h"
#include "usb_bulk.h"

/* 24.027428 ticks per microsecond: 24 + 1/36.5. */
#define TICKS_PER_US_WHOLE 24u
#define TICKS_PER_US_FRACTION 36u
#define TICKS_PER_MS 24027u

void delay_init(void)
{
    PMC->PMC_PCER = 1u << PID_TC0;

    /* Capture mode with no trigger and no load: a plain 16-bit counter.
     * Capture mode keeps TIOA0 an input. TIOA0 is PA0, the write-data
     * line, which Ma'at never hands to a peripheral anyway. */
    TC0->TC_CCR = TC_CCR_CLKDIS;
    TC0->TC_IDR = 0xFFFFFFFFu;
    TC0->TC_CMR = TC_CMR_TCCLKS_MCK2;
    TC0->TC_CCR = TC_CCR_CLKEN | TC_CCR_SWTRG;
}

/* Waits for `ticks` sample-clock periods. The 16-bit counter wraps every
 * 2.73 ms, so the elapsed time is summed from differences; that works as
 * long as the loop comes round more often than that, which a poll of the
 * bulk endpoints easily allows. */
static bool wait_ticks(uint32_t ticks, bool poll)
{
    uint16_t last = (uint16_t)TC0->TC_CV;

    for(;;)
    {
        uint16_t now     = (uint16_t)TC0->TC_CV;
        uint16_t elapsed = (uint16_t)(now - last);

        if(elapsed >= ticks) return true;

        ticks -= elapsed;
        last = now;

        if(poll)
        {
            usb_bulk_poll();

            if(usb_abort_pending()) return false;
        }
    }
}

bool delay_us(uint32_t us)
{ return wait_ticks(us * TICKS_PER_US_WHOLE + us / TICKS_PER_US_FRACTION, us >= DELAY_POLL_THRESHOLD_US); }

bool delay_ms(uint32_t ms) { return ms == 0 || wait_ticks(ms * TICKS_PER_MS, true); }
