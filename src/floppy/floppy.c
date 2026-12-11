/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "floppy.h"
#include "delay.h"
#include "floppy_bus.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "reg_pio.h"

/* Fixed timings (06-drive-control.md, 6.3). */
#define STEP_PULSE_US 4u
#define DIR_SETUP_US 12u
#define HEAD_SETTLE_US 1000u
#define RECALIBRATE_STEPS 260u
#define MAX_CYLINDER 255

typedef struct
{
    bool    cyl_known;
    uint8_t cyl;
    bool    motor;
} unit_state_t;

static const gw_delay_t default_delays = {
    .select_delay = GW_DELAY_DEFAULT_SELECT_DELAY,
    .step_delay   = GW_DELAY_DEFAULT_STEP_DELAY,
    .seek_settle  = GW_DELAY_DEFAULT_SEEK_SETTLE,
    .motor_delay  = GW_DELAY_DEFAULT_MOTOR_DELAY,
    .watchdog     = GW_DELAY_DEFAULT_WATCHDOG,
    .pre_write    = GW_DELAY_DEFAULT_PRE_WRITE,
    .post_write   = GW_DELAY_DEFAULT_POST_WRITE,
    .index_mask   = GW_DELAY_DEFAULT_INDEX_MASK,
};

static gw_delay_t   delays;
static uint8_t      bus      = GW_BUS_NONE;
static int          selected = -1;
static unit_state_t units[FLOPPY_MAX_UNITS];

gw_delay_t *floppy_delays(void) { return &delays; }

void floppy_emergency_off(void)
{
    PIOA->PIO_SODR =
        floppy_bus_select_motor_mask() | (1u << PIN_DIR) | (1u << PIN_STEP) | (1u << PIN_SIDE1) | (1u << PIN_HD);
}

void floppy_all_off(void)
{
    unsigned i;

    PIOA->PIO_SODR = floppy_bus_select_motor_mask();
    selected       = -1;

    for(i = 0; i < FLOPPY_MAX_UNITS; i++) units[i].motor = false;
}

void floppy_reset(void)
{
    unsigned i;

    floppy_emergency_off();
    pio_deassert(PIN_SPARE4);
    pio_deassert(PIN_SPARE6);

    delays   = default_delays;
    bus      = GW_BUS_NONE;
    selected = -1;

    for(i = 0; i < FLOPPY_MAX_UNITS; i++)
    {
        units[i].cyl_known = false;
        units[i].motor     = false;
    }
}

void floppy_init(void) { floppy_reset(); }

uint8_t floppy_set_bus(uint8_t new_bus)
{
    unsigned i;

    if(new_bus != GW_BUS_NONE && new_bus != GW_BUS_IBMPC && new_bus != GW_BUS_SHUGART) return GW_ACK_BAD_COMMAND;

    if(new_bus == bus) return GW_ACK_OKAY;

    /* The same lines mean something else on the other bus: nothing may
     * stay asserted across the change, and a unit number no longer
     * names the same drive. */
    floppy_all_off();

    for(i = 0; i < FLOPPY_MAX_UNITS; i++) units[i].cyl_known = false;

    bus = new_bus;

    return GW_ACK_OKAY;
}

uint8_t floppy_check_selected(void)
{
    if(bus == GW_BUS_NONE) return GW_ACK_NO_BUS;
    if(selected < 0) return GW_ACK_NO_UNIT;

    return GW_ACK_OKAY;
}

uint8_t floppy_select(uint8_t unit)
{
    floppy_unit_pins_t pins, other;
    unsigned           i;

    if(bus == GW_BUS_NONE) return GW_ACK_NO_BUS;
    if(!floppy_bus_unit_pins(bus, unit, &pins)) return GW_ACK_BAD_UNIT;

    for(i = 0; i < FLOPPY_MAX_UNITS; i++)
        if(i != unit && floppy_bus_unit_pins(bus, (uint8_t)i, &other)) pio_deassert(other.select_pin);

    pio_assert(pins.select_pin);
    selected = unit;
    delay_us(delays.select_delay);

    return GW_ACK_OKAY;
}

void floppy_deselect(void)
{
    floppy_unit_pins_t pins;
    unsigned           i;

    for(i = 0; i < FLOPPY_MAX_UNITS; i++)
        if(floppy_bus_unit_pins(bus, (uint8_t)i, &pins)) pio_deassert(pins.select_pin);

    selected = -1;
}

uint8_t floppy_motor(uint8_t unit, bool on)
{
    floppy_unit_pins_t pins;
    bool               was_on;
    unsigned           i;

    if(bus == GW_BUS_NONE) return GW_ACK_NO_BUS;
    if(!floppy_bus_unit_pins(bus, unit, &pins)) return GW_ACK_BAD_UNIT;

    was_on = units[unit].motor;

    if(floppy_bus_shared_motor(bus))
        for(i = 0; i < FLOPPY_MAX_UNITS; i++) units[i].motor = on;
    else
        units[unit].motor = on;

    if(on)
        pio_assert(pins.motor_pin);
    else
        pio_deassert(pins.motor_pin);

    /* Spin-up time, only when the motor wasn't running already. */
    if(on && !was_on) delay_ms(delays.motor_delay);

    return GW_ACK_OKAY;
}

uint8_t floppy_head(uint8_t head)
{
    uint8_t ack = floppy_check_selected();

    if(ack != GW_ACK_OKAY) return ack;
    if(head > 1) return GW_ACK_BAD_COMMAND;

    if(head)
        pio_assert(PIN_SIDE1);
    else
        pio_deassert(PIN_SIDE1);

    delay_us(HEAD_SETTLE_US);

    return GW_ACK_OKAY;
}

static bool at_track0(void) { return !pio_get(PIN_TRK00); /* active low */ }

/* One step pulse in the direction already set, then the step delay.
 * False if the host aborted. */
static bool step_once(void)
{
    pio_assert(PIN_STEP);
    delay_us(STEP_PULSE_US);
    pio_deassert(PIN_STEP);

    return delay_us(delays.step_delay);
}

static void set_direction(bool inward)
{
    if(inward)
        pio_assert(PIN_DIR); /* /DIR low: towards the spindle, higher cylinders */
    else
        pio_deassert(PIN_DIR);

    delay_us(DIR_SETUP_US);
}

/* Steps outward until the drive reports track 0. */
static uint8_t recalibrate(unit_state_t *unit)
{
    unsigned steps;

    unit->cyl_known = false;
    set_direction(false);

    for(steps = 0; steps < RECALIBRATE_STEPS && !at_track0(); steps++)
        if(!step_once()) return GW_ACK_OKAY; /* aborted: no answer is sent */

    if(!at_track0()) return GW_ACK_NO_TRK0;

    unit->cyl       = 0;
    unit->cyl_known = true;
    delay_ms(delays.seek_settle);

    return GW_ACK_OKAY;
}

uint8_t floppy_seek(int32_t cylinder)
{
    uint8_t       ack = floppy_check_selected();
    unit_state_t *unit;
    uint8_t       ack_recal;

    if(ack != GW_ACK_OKAY) return ack;
    if(cylinder < 0 || cylinder > MAX_CYLINDER) return GW_ACK_BAD_CYLINDER;

    unit = &units[selected];

    if(!unit->cyl_known && (ack_recal = recalibrate(unit)) != GW_ACK_OKAY) return ack_recal;
    if(!unit->cyl_known) return GW_ACK_OKAY; /* aborted */

    if(unit->cyl != cylinder)
    {
        bool inward = cylinder > unit->cyl;

        set_direction(inward);

        while(unit->cyl != cylinder)
        {
            if(!step_once())
            {
                /* Aborted mid-seek: the count can't be trusted. */
                unit->cyl_known = false;

                return GW_ACK_OKAY;
            }

            unit->cyl = (uint8_t)(inward ? unit->cyl + 1 : unit->cyl - 1);
        }

        delay_ms(delays.seek_settle);
    }

    /* Cylinder 0 always ends with /TRK00 asserted (6.4). */
    if(cylinder == 0 && !at_track0()) return recalibrate(unit);

    return GW_ACK_OKAY;
}

uint8_t floppy_noclick_step(void)
{
    uint8_t ack = floppy_seek(0);

    if(ack != GW_ACK_OKAY || !units[selected].cyl_known) return ack;

    /* Outward from track 0: the drive doesn't move, but the pulse
     * clears its disk-change latch. */
    set_direction(false);
    step_once();

    return GW_ACK_OKAY;
}

bool floppy_drive_info(int unit, gw_drive_info_t *info)
{
    if(unit < 0) unit = selected;
    if(unit < 0 || unit >= (int)FLOPPY_MAX_UNITS) return false;

    info->flags =
        (units[unit].cyl_known ? GW_DRIVE_FLAG_CYL_KNOWN : 0u) | (units[unit].motor ? GW_DRIVE_FLAG_MOTOR_ON : 0u);
    info->cyl = units[unit].cyl_known ? units[unit].cyl : 0;

    return true;
}

bool floppy_any_motor_on(void)
{
    unsigned i;

    for(i = 0; i < FLOPPY_MAX_UNITS; i++)
        if(units[i].motor) return true;

    return false;
}
