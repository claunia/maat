/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLOPPY_BUS_H
#define MAAT_FLOPPY_BUS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Which PIO line selects which drive, and which one runs its motor, for
 * each bus type (docs/spec/06-drive-control.md, 6.1). Pure data, tested
 * on the host (tests/test_floppy_bus.c).
 */

#define FLOPPY_MAX_UNITS 3u

typedef struct
{
    uint8_t select_pin; /* PIOA bit number */
    uint8_t motor_pin;  /* PIOA bit number */
} floppy_unit_pins_t;

/* False if the bus type has no such unit. */
bool floppy_bus_unit_pins(uint8_t bus, uint8_t unit, floppy_unit_pins_t *pins);

/* True if all units of the bus share one motor line. */
bool floppy_bus_shared_motor(uint8_t bus);

/* PIOA mask of every line that can select a drive or run a motor on any
 * bus type. Driving all of them high turns everything off. */
uint32_t floppy_bus_select_motor_mask(void);

#endif /* MAAT_FLOPPY_BUS_H */
