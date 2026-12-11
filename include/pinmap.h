/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_PINMAP_H
#define MAAT_PINMAP_H

/* PIO controller A pin assignments, from docs/spec/01-hardware.md, 1.3.
 * Every macro here is a bit number (0-31) within PIOA, not a mask: callers
 * combine them explicitly so the active-low "assert = drive low"
 * convention stays centralised in src/pio/pio_signals.c.
 *
 * PIN_WDATA and PIN_WGATE are intentionally NOT exposed as output pins:
 * they are read here only so pio_init.c can confirm/leave them as inputs
 * with pull-ups. No function in this firmware may call an output-enable
 * primitive with either of these two values (docs/spec/01-hardware.md,
 * 1.3; AGENTS.md hardware rules: PA0 and PA31 MUST NOT be driven).
 */
#define PIN_WDATA_NEVER_OUTPUT  0  /* /WDATE, floppy pin 22 -- input with pull-up, always */
#define PIN_WGATE_NEVER_OUTPUT 31  /* /WGATE, floppy pin 24 -- input with pull-up, always */

/* Outputs to the drive, through IC1A/IC2A/IC2B. */
#define PIN_HD      7  /* _HD, floppy pin 2: density select */
#define PIN_SPARE4 15  /* floppy pin 4, Rev C+ only */
#define PIN_SPARE6 14  /* floppy pin 6, Rev C+ only */
#define PIN_MOT0   23  /* /MOT0, floppy pin 10: motor enable, drive 0 */
#define PIN_DRVS1J 11  /* /DRVS1J, floppy pin 12: drive select 1 (via JP2) */
#define PIN_DRVS0  10  /* /DRVS0, floppy pin 14: drive select 0 */
#define PIN_MOT1J  12  /* /MOT1J, floppy pin 16: motor enable, drive 1 (via JP1) */
#define PIN_DIR    27  /* /DIR, floppy pin 18: step direction */
#define PIN_STEP   28  /* /STEP, floppy pin 20: step pulse */
#define PIN_SIDE1  29  /* /SIDE1, floppy pin 32: head select */

/* Inputs from the drive, through IC3A/IC3B. */
#define PIN_INDEX  30  /* /INDEX, floppy pin 8 (also IRQ1) */
#define PIN_TRK00   9  /* /TRK00, floppy pin 26 */
#define PIN_WRPROT 19  /* WRITE_PROT, floppy pin 28 */
#define PIN_RDATA  26  /* /RDATA, floppy pin 30 (peripheral B: TIOA2, flux capture) */
#define PIN_READY  25  /* READY, floppy pin 34, Rev C+ only */

/* Board-local signals. */
#define PIN_ENABLE_OUT 20 /* output buffer enable, low = enabled */
#define PIN_ENABLE_IN  21 /* input buffer enable, low = enabled */
#define PIN_LED_YELLOW 17 /* LED2, low = on */
#define PIN_LED_GREEN  18 /* LED3, low = on */
#define PIN_TRK00BY    13 /* keep inactive (low) */
#define PIN_DP_PUP     16 /* USB D+ pull-up switch: low = attached, high = detached */
#define PIN_VBUS       24 /* VBUS sense (through divider): high = USB power present */

#endif /* MAAT_PINMAP_H */
