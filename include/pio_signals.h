/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_PIO_SIGNALS_H
#define MAAT_PIO_SIGNALS_H

#include <stdbool.h>

/*
 * Thin PIO helpers used by every driver that touches a pin, so no file
 * outside src/pio/ writes PIO registers directly.
 *
 * pio_assert()/pio_deassert() just mean "drive low"/"drive high": they do
 * NOT know whether low or high is the "active" state of a given net.
 * Callers must know that from docs/spec/01-hardware.md's signal table
 * (most floppy-cable signals are active-low; a few board-local ones,
 * e.g. PIN_DP_PUP, are not).
 */

void pio_assert(unsigned pin);   /* drive the pin low */
void pio_deassert(unsigned pin); /* drive the pin high */
bool pio_get(unsigned pin);      /* true = pin reads high */

void pio_init(void);

#endif /* MAAT_PIO_SIGNALS_H */
