/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "led_status.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "udp_core.h"

void led_status_update(void)
{
    if(usb_is_configured())
        pio_assert(PIN_LED_GREEN); /* low = on */
    else
        pio_deassert(PIN_LED_GREEN);
}
