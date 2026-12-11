/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdint.h>

#include "pinmap.h"
#include "pio_signals.h"
#include "reg_aic.h"
#include "reg_pio.h"
#include "reg_pmc.h"

/*
 * PIO configuration only -- the detach-then-wait-then-attach sequencing
 * around this (docs/spec/02-boot-and-memory.md, 2.3) lives in main.c, so
 * the boot sequence reads as one function body matching the spec's
 * numbered steps 1:1. This function still has to drive PA16 (DP_PUP)
 * high as its very first act, though, since main.c calls it before
 * anything else can rely on PIOA being clocked at all.
 *
 * Every other output's deasserted level is set via SODR before the pin
 * becomes a driver (PIO_OER), per 01-hardware.md 1.5, to avoid a glitch.
 * PA0 and PA31 (the write lines) are never passed to an output-enable
 * call anywhere in this file -- see include/pinmap.h.
 */

/* Outputs whose deasserted (inactive) level is HIGH. */
static const unsigned char deassert_high_outputs[] = {
    PIN_HD, PIN_SPARE4, PIN_SPARE6, PIN_MOT0, PIN_DRVS1J, PIN_DRVS0, PIN_MOT1J,
    PIN_DIR, PIN_STEP, PIN_SIDE1, PIN_LED_YELLOW, PIN_LED_GREEN,
};

/* Inputs with a pull-up (drive-side signals, plus the write lines which
 * stay inputs forever). */
static const unsigned char pulled_up_inputs[] = {
    PIN_WDATA_NEVER_OUTPUT, PIN_WGATE_NEVER_OUTPUT,
    PIN_INDEX, PIN_TRK00, PIN_WRPROT, PIN_RDATA, PIN_READY,
};

void pio_init(void)
{
    uint32_t i;
    uint32_t mask;

    PMC->PMC_PCER = 1u << PID_PIOA;

    /* Step 3 (02-boot-and-memory.md, 2.3): detach from USB immediately. */
    PIOA->PIO_SODR = 1u << PIN_DP_PUP;
    PIOA->PIO_OER = 1u << PIN_DP_PUP;
    PIOA->PIO_PER = 1u << PIN_DP_PUP;

    /* Deasserted levels for every other output, before enabling any of
     * them as a driver. */
    mask = 0;
    for(i = 0; i < sizeof(deassert_high_outputs); i++)
        mask |= 1u << deassert_high_outputs[i];
    PIOA->PIO_SODR = mask;

    /* PA13 (TRK00BY): not needed by Maat, kept inactive LOW (the only
     * output pin whose inactive level is low, not high -- 01-hardware.md
     * 1.3). */
    PIOA->PIO_CODR = 1u << PIN_TRK00BY;

    /* ENABLE_OUT / ENABLE_IN: low = enabled, so their deasserted
     * (disabled) level is high -- set now, enabled explicitly below. */
    PIOA->PIO_SODR = (1u << PIN_ENABLE_OUT) | (1u << PIN_ENABLE_IN);

    /* Now switch all of the above to outputs. */
    PIOA->PIO_OER = mask | (1u << PIN_TRK00BY) | (1u << PIN_ENABLE_OUT) | (1u << PIN_ENABLE_IN);
    PIOA->PIO_PER = mask | (1u << PIN_TRK00BY) | (1u << PIN_ENABLE_OUT) | (1u << PIN_ENABLE_IN);

    /* Inputs: enable pull-ups. PA0/PA31 are included here and nowhere in
     * an output-enable call above. */
    mask = 0;
    for(i = 0; i < sizeof(pulled_up_inputs); i++)
        mask |= 1u << pulled_up_inputs[i];
    PIOA->PIO_PPUER = mask;
    PIOA->PIO_PER = mask;

    /* VBUS sense: plain input, no pull-up (it's already a resistor
     * divider on the board). */
    PIOA->PIO_PER = 1u << PIN_VBUS;

    /* Finally, enable the floppy-side output and input buffers. */
    PIOA->PIO_CODR = (1u << PIN_ENABLE_OUT) | (1u << PIN_ENABLE_IN);
}
