/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_LED_STATUS_H
#define MAAT_LED_STATUS_H

/*
 * Green on while USB attached+configured (docs/spec/06-drive-control.md,
 * 6.6). Yellow (motor-on / flux-read-blink) is not driven in this pass:
 * no motor or flux-read state exists yet.
 */
void led_status_update(void);

#endif /* MAAT_LED_STATUS_H */
