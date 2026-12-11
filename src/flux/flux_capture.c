/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "flux_capture.h"
#include "gw_protocol.h"
#include "usb_bulk.h"

void flux_capture_init(void) {}

uint8_t flux_capture_read(const flux_read_args_t *args)
{
    uint8_t eos = 0;

    (void)args;
    (void)usb_bulk_tx_write(&eos, 1);

    return GW_ACK_OKAY;
}
