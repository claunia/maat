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

#endif /* MAAT_TC_TICK_H */
