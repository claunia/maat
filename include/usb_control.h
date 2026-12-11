/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_CONTROL_H
#define MAAT_USB_CONTROL_H

/* EP0 control-transfer state machine, called from udp_core.c's ISR for
 * every EP0 interrupt. It never waits: each call handles the events that
 * are pending and returns. CDC class requests go to usb_cdc_acm.c. */
void usb_control_handle_ep0(void);

/* Back to idle, on bus reset. */
void usb_control_reset(void);

#endif /* MAAT_USB_CONTROL_H */
