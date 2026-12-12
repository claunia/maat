/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_BULK_H
#define MAAT_USB_BULK_H

#include <stdbool.h>
#include <stdint.h>

/*
 * EP1 (bulk OUT) and EP2 (bulk IN), serviced by polling from the main
 * loop and from every wait in the firmware. Both endpoints are
 * dual-banked: bulk IN keeps both banks loaded whenever there is enough
 * to send, which the flux stream needs (docs/spec/03-usb.md, 3.1).
 */

void usb_bulk_init(void);

/* From the UDP interrupt, when bulk IN reports a packet sent (TXCOMP):
 * releases the bank loaded behind it. */
void usb_bulk_in_irq(void);

/* Moves received packets into the RX buffer and queued bytes into the
 * IN endpoint. Also the firmware's liveness check-in (tc_tick.h). */
void usb_bulk_poll(void);

/* Drops everything buffered in both directions (BAUD_CLEAR_COMMS, bus
 * reset). Packets already handed to the endpoint still go out. */
void usb_bulk_flush(void);

bool     usb_bulk_rx_pop(uint8_t *out);
uint32_t usb_bulk_rx_available(void);

/* Takes one packet straight from the endpoint into `packet` (64 bytes),
 * without the RX buffer: SINK_BYTES' path. Returns its length, or -1
 * when there is none or the RX buffer still holds earlier bytes, which
 * must be popped first. */
int usb_bulk_rx_direct(uint8_t *packet);

/* Queues one byte; false if the TX buffer is full. */
bool     usb_bulk_tx_push(uint8_t byte);
uint32_t usb_bulk_tx_free_space(void);

/* Queues len bytes, polling the endpoints while the TX buffer is full.
 * Gives up and returns false if the host goes away or asks for an abort
 * (usb_abort_pending()). */
bool usb_bulk_tx_write(const uint8_t *data, uint32_t len);

/* Sends up to one packet straight from the caller's memory, without the
 * TX buffer: the flux stream's path. Returns the number of bytes taken:
 * 0 when no endpoint bank is free yet, or while queued bytes are still
 * waiting to go out first. A short packet is only taken when both banks
 * are empty, so the stream goes out in full packets when it is busy. */
uint32_t usb_bulk_tx_direct(const uint8_t *data, uint32_t len);

/* True when nothing is queued and nothing is waiting in the endpoint. */
bool usb_bulk_tx_is_empty(void);

#endif /* MAAT_USB_BULK_H */
