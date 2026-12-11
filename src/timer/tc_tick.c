/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "aic_init.h"
#include "reg_aic.h"
#include "reg_pmc.h"
#include "reg_tc.h"
#include "tc_tick.h"

/* MCK / 1024 ~= 46 927.4 Hz (01-hardware.md, 1.2's "slow tick sources"
 * row) -- coarse on purpose: this channel is not latency-critical, unlike
 * the future flux-capture channel (TC2), so it is deliberately kept off
 * TC0/TC2. RC=47 gives ~1.0017 ms per tick, close enough for
 * select/motor/seek-settle delays (06-drive-control.md, 6.3), which are
 * all specified to single-digit-millisecond-or-coarser precision. */
#define TC_TICK_RC 47u

static volatile uint32_t ms_counter;

static void tc_tick_irq(void)
{
    (void)TC1->TC_SR; /* clears CPCS */
    ms_counter++;
}

void tc_tick_init(void)
{
    PMC->PMC_PCER = 1u << PID_TC1;

    TC1->TC_CCR = TC_CCR_CLKDIS;
    TC1->TC_CMR = TC_CMR_TCCLKS_MCK1024 | TC_CMR_WAVE | TC_CMR_WAVSEL_UP_RC;
    TC1->TC_RC = TC_TICK_RC;
    TC1->TC_IER = TC_SR_CPCS;

    aic_configure_irq(AIC_SRC_TC1, 4, tc_tick_irq);

    TC1->TC_CCR = TC_CCR_CLKEN | TC_CCR_SWTRG;
}

uint32_t tick_ms_now(void)
{
    return ms_counter;
}

bool tick_ms_elapsed(uint32_t deadline_ms)
{
    return (int32_t)(tick_ms_now() - deadline_ms) >= 0;
}
