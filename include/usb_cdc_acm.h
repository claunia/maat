/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_CDC_ACM_H
#define MAAT_USB_CDC_ACM_H

#include <stdint.h>

/*
 * SET_LINE_CODING / GET_LINE_CODING / SET_CONTROL_LINE_STATE / SEND_BREAK
 * and the Greaseweazle control channel tunnelled through the baud-rate
 * field of SET_LINE_CODING (docs/spec/03-usb.md, 3.2).
 */

/* Called by usb_control.c for class requests with no OUT data stage
 * (SET_CONTROL_LINE_STATE, SEND_BREAK) and, after the data stage lands,
 * for SET_LINE_CODING (data/len give the 7-byte payload). */
void usb_cdc_acm_handle_request(uint8_t request, uint16_t value, const uint8_t *data, uint8_t len);

/* Fills out with the current GET_LINE_CODING payload; returns its
 * length (7). */
uint8_t usb_cdc_acm_get_line_coding(uint8_t *out, uint8_t out_capacity);

#endif /* MAAT_USB_CDC_ACM_H */
