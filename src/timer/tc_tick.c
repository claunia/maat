/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "tc_tick.h"
#include "aic_init.h"
#include "reg_aic.h"
#include "reg_pmc.h"
#include "reg_tc.h"
#include "system_reset.h"

/* TC1 on MCK / 32 = 1 501 714 Hz. In this waveform mode the counter
 * restarts when it reaches RC, so RC = 1502 gives a period of 1.00019 ms
 * (0.02 % long). Flux capture uses TC2 and doesn't depend on this. */
#define TC_TICK_RC 1502u

static volatile uint32_t ms_counter;

#ifdef MAAT_DEADMAN_MS
static volatile uint32_t deadman_last;
#endif

static void tc_tick_irq(void)
{
    (void)TC1->TC_SR; /* clears CPCS */
    ms_counter++;

#ifdef MAAT_DEADMAN_MS
    /* The main loop stopped checking in: give the board back to SAM-BA
     * so a new image can be uploaded without pressing RESET. */
    if(ms_counter - deadman_last > MAAT_DEADMAN_MS) boot_to_samba();
#endif
}

void tc_tick_init(void)
{
    PMC->PMC_PCER = 1u << PID_TC1;

    TC1->TC_CCR = TC_CCR_CLKDIS;
    TC1->TC_IDR = 0xFFFFFFFFu;
    (void)TC1->TC_SR;
    TC1->TC_CMR = TC_CMR_TCCLKS_MCK32 | TC_CMR_WAVE | TC_CMR_WAVSEL_UP_RC;
    TC1->TC_RC  = TC_TICK_RC;
    TC1->TC_IER = TC_SR_CPCS;

    aic_configure_irq(AIC_SRC_TC1, 4, tc_tick_irq);

    TC1->TC_CCR = TC_CCR_CLKEN | TC_CCR_SWTRG;
}

uint32_t tick_ms_now(void) { return ms_counter; }

bool tick_ms_elapsed(uint32_t deadline_ms) { return (int32_t)(tick_ms_now() - deadline_ms) >= 0; }

void deadman_kick(void)
{
#ifdef MAAT_DEADMAN_MS
    deadman_last = ms_counter;
#endif
}
