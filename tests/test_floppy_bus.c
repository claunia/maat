/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "floppy_bus.h"
#include "gw_protocol.h"
#include "pinmap.h"
#include "test_framework.h"

/* Bus mappings of docs/spec/06-drive-control.md, 6.1, and the hardware
 * rule that the write lines can never be reached through them. */

#define WRITE_LINES ((1u << PIN_WDATA_NEVER_OUTPUT) | (1u << PIN_WGATE_NEVER_OUTPUT))

static void test_ibmpc(void)
{
    floppy_unit_pins_t pins;

    CHECK(floppy_bus_unit_pins(GW_BUS_IBMPC, 0, &pins));
    CHECK(pins.select_pin == 10 && pins.motor_pin == 23);
    CHECK(floppy_bus_unit_pins(GW_BUS_IBMPC, 1, &pins));
    CHECK(pins.select_pin == 11 && pins.motor_pin == 12);
    CHECK(!floppy_bus_unit_pins(GW_BUS_IBMPC, 2, &pins));
    CHECK(!floppy_bus_shared_motor(GW_BUS_IBMPC));
}

static void test_shugart(void)
{
    floppy_unit_pins_t pins;

    CHECK(floppy_bus_unit_pins(GW_BUS_SHUGART, 0, &pins));
    CHECK(pins.select_pin == 23 && pins.motor_pin == 12);
    CHECK(floppy_bus_unit_pins(GW_BUS_SHUGART, 1, &pins));
    CHECK(pins.select_pin == 11 && pins.motor_pin == 12);
    CHECK(floppy_bus_unit_pins(GW_BUS_SHUGART, 2, &pins));
    CHECK(pins.select_pin == 10 && pins.motor_pin == 12);
    CHECK(!floppy_bus_unit_pins(GW_BUS_SHUGART, 3, &pins));
    CHECK(floppy_bus_shared_motor(GW_BUS_SHUGART));
}

static void test_no_bus(void)
{
    floppy_unit_pins_t pins;

    CHECK(!floppy_bus_unit_pins(GW_BUS_NONE, 0, &pins));
    CHECK(!floppy_bus_unit_pins(3, 0, &pins));
}

static void test_write_lines_unreachable(void)
{
    floppy_unit_pins_t pins;

    CHECK((floppy_bus_select_motor_mask() & WRITE_LINES) == 0);

    for(uint8_t bus = 0; bus < 4; bus++)
        for(uint8_t unit = 0; unit < 8; unit++)
            if(floppy_bus_unit_pins(bus, unit, &pins))
            {
                CHECK(((1u << pins.select_pin) & WRITE_LINES) == 0);
                CHECK(((1u << pins.motor_pin) & WRITE_LINES) == 0);
                CHECK(((1u << pins.select_pin) & ~floppy_bus_select_motor_mask()) == 0);
                CHECK(((1u << pins.motor_pin) & ~floppy_bus_select_motor_mask()) == 0);
            }
}

int main(void)
{
    test_ibmpc();
    test_shugart();
    test_no_bus();
    test_write_lines_unreachable();

    return maat_test_failures;
}
