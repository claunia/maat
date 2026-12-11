/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_TC_TICK_H
#define MAAT_TC_TICK_H

#include <stdbool.h>
#include <stdint.h>

/* Free-running millisecond tick (TC1), used for non-blocking delays
 * instead of busy loops, so USB handling stays responsive during long
 * drive-control waits (docs/spec/06-drive-control.md, 6.3). */
void tc_tick_init(void);

uint32_t tick_ms_now(void);

/* True once tick_ms_now() has reached or passed deadline_ms. Handles the
 * expected 32-bit wraparound (about 49.7 days) by comparing the
 * difference as signed. */
bool tick_ms_elapsed(uint32_t deadline_ms);

/* Liveness check-in. When the firmware is built with MAAT_DEADMAN_MS, the
 * tick interrupt returns the board to SAM-BA if nothing has called this
 * for that many milliseconds (docs/spec/02-boot-and-memory.md, 2.5 allows
 * such a watchdog). Every wait in the firmware goes through
 * usb_bulk_poll(), which calls it. Without the option it does nothing. */
void deadman_kick(void);

#endif /* MAAT_TC_TICK_H */
