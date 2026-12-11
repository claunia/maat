/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>

#include "floppy.h"
#include "gw_dispatch.h"
#include "led_status.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "tc_tick.h"
#include "udp_core.h"

#define BLINK_HALF_PERIOD_SHIFT 7 /* 128 ms on, 128 ms off */

static void led(unsigned pin, bool on)
{
    if(on)
        pio_assert(pin); /* low = on */
    else
        pio_deassert(pin);
}

/* docs/spec/06-drive-control.md, 6.6. */
void led_status_update(void)
{
    bool blink_phase = (tick_ms_now() >> BLINK_HALF_PERIOD_SHIFT) & 1u;

    led(PIN_LED_GREEN, usb_is_configured());
    led(PIN_LED_YELLOW, gw_dispatch_reading() ? blink_phase : floppy_any_motor_on());
}
