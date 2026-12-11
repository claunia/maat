/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_BULK_H
#define MAAT_USB_BULK_H

#include <stdbool.h>
#include <stdint.h>

/*
 * EP1 (bulk OUT) / EP2 (bulk IN) servicing, polled from the main loop
 * (docs/spec/03-usb.md: dual-banked EP1/EP2). This pass polls rather than
 * interrupt-drives bulk, which is simple and adequate until the
 * flux-capture milestone needs to keep both banks busy for throughput.
 */

void usb_bulk_init(void);

/* Drains any ready OUT packets into the RX ring buffer, and sends from
 * the TX ring buffer if a bank is free. Call every main loop iteration. */
void usb_bulk_poll(void);

bool usb_bulk_rx_pop(uint8_t *out);
bool usb_bulk_tx_push(uint8_t byte);
uint32_t usb_bulk_rx_available(void);
uint32_t usb_bulk_tx_free_space(void);
bool usb_bulk_tx_is_empty(void);

#endif /* MAAT_USB_BULK_H */
