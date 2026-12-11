/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "pio_signals.h"
#include "reg_pio.h"

void pio_assert(unsigned pin)
{
    PIOA->PIO_CODR = 1u << pin;
}

void pio_deassert(unsigned pin)
{
    PIOA->PIO_SODR = 1u << pin;
}

bool pio_get(unsigned pin)
{
    return (PIOA->PIO_PDSR & (1u << pin)) != 0u;
}
