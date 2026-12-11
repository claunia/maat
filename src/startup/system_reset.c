/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdint.h>

#include "cpu.h"
#include "floppy.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "reg_rstc.h"
#include "system_reset.h"

/* Crude busy-wait: at this point the board is seconds away from a
 * processor reset, so a cycle-counted loop (not the millisecond tick,
 * which may not even be running if this is called from a fault handler)
 * is good enough for "at least 20 ms". Calibrated for MCK = 48.0549 MHz
 * after clock_init() has run; if it hasn't (an early fault), this waits
 * longer than 20 ms against the slower reset-default clock, which is
 * harmless. */
static void busy_wait_at_least_20ms(void)
{
    volatile uint32_t i;
    for(i = 0; i < 1000000u; i++)
        ;
}

void boot_to_samba(void)
{
    /* May be called from the main loop, an interrupt or a fault. */
    cpu_interrupts_disable();

    /* Drives deselected, motors off, then the output buffers disabled. */
    floppy_emergency_off();
    pio_deassert(PIN_ENABLE_OUT);

    pio_deassert(PIN_DP_PUP); /* PA16 high = detached */

    busy_wait_at_least_20ms();

    RSTC->RSTC_CR = RSTC_KEY | RSTC_CR_PROCRST | RSTC_CR_PERRST;

    for(;;)
        ; /* unreachable: the reset takes effect before this is seen again */
}
