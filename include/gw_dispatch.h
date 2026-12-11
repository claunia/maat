/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_GW_DISPATCH_H
#define MAAT_GW_DISPATCH_H

#include <stdbool.h>
#include <stdint.h>

#include "gw_framing.h"

/*
 * Executes one parsed Greaseweazle command and sends its answer on bulk
 * IN. Commands that take time (seek, motor spin-up, flux read, bandwidth
 * tests) run to completion inside this call; they keep USB serviced and
 * stop early, without an answer, when the host aborts (usb_abort_pending()).
 */
void gw_dispatch_process(const gw_frame_t *frame);

/* Answers a frame the parser rejected. */
void gw_dispatch_reject(uint8_t cmd);

/* Call from the main loop between commands: runs the drive watchdog
 * (docs/spec/06-drive-control.md, 6.5). */
void gw_dispatch_idle(void);

/* True while READ_FLUX is streaming, for the activity LED. */
bool gw_dispatch_reading(void);

#endif /* MAAT_GW_DISPATCH_H */
