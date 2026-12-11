/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_DELAY_H
#define MAAT_DELAY_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Delays measured with a free-running timer (TC0 on the sample clock,
 * MCK / 2), as docs/spec/06-drive-control.md, 6.3 asks: no calibrated
 * busy loops, and USB stays serviced during the long ones.
 *
 * A delay of DELAY_POLL_THRESHOLD_US or more polls the bulk endpoints
 * while it waits and ends early, returning false, when the host asks
 * for an abort (BAUD_CLEAR_COMMS, bus reset). Shorter delays never poll,
 * are exact to a few timer ticks, and always return true.
 */

#define DELAY_POLL_THRESHOLD_US 500u

void delay_init(void);
bool delay_us(uint32_t us);
bool delay_ms(uint32_t ms);

#endif /* MAAT_DELAY_H */
