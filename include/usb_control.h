/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_CONTROL_H
#define MAAT_USB_CONTROL_H

/* EP0 standard-request state machine, called from udp_core.c's ISR when
 * an EP0 interrupt (RXSETUP or a data-stage event) is pending. Dispatches
 * CDC class requests to usb_cdc_acm.c. */
void usb_control_handle_ep0(void);

#endif /* MAAT_USB_CONTROL_H */
