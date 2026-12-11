/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "floppy_bus.h"
#include "gw_protocol.h"
#include "pinmap.h"

/* Cable pins 10, 12, 14 and 16 under their PIO names. */
#define PIN_CABLE_10 PIN_MOT0
#define PIN_CABLE_12 PIN_DRVS1J
#define PIN_CABLE_14 PIN_DRVS0
#define PIN_CABLE_16 PIN_MOT1J

bool floppy_bus_unit_pins(uint8_t bus, uint8_t unit, floppy_unit_pins_t *pins)
{
    /* PC cable: unit 0 is pins 14/10, unit 1 is pins 12/16. */
    static const floppy_unit_pins_t ibmpc[] = {
        {PIN_CABLE_14, PIN_CABLE_10},
        {PIN_CABLE_12, PIN_CABLE_16},
    };

    /* Straight cable: DS0-DS2 on pins 10, 12, 14; one motor line, pin 16. */
    static const floppy_unit_pins_t shugart[] = {
        {PIN_CABLE_10, PIN_CABLE_16},
        {PIN_CABLE_12, PIN_CABLE_16},
        {PIN_CABLE_14, PIN_CABLE_16},
    };

    if(bus == GW_BUS_IBMPC && unit < sizeof(ibmpc) / sizeof(ibmpc[0]))
        *pins = ibmpc[unit];
    else if(bus == GW_BUS_SHUGART && unit < sizeof(shugart) / sizeof(shugart[0]))
        *pins = shugart[unit];
    else
        return false;

    return true;
}

bool floppy_bus_shared_motor(uint8_t bus) { return bus == GW_BUS_SHUGART; }

uint32_t floppy_bus_select_motor_mask(void)
{ return (1u << PIN_CABLE_10) | (1u << PIN_CABLE_12) | (1u << PIN_CABLE_14) | (1u << PIN_CABLE_16); }
