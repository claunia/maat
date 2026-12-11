/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_UDP_CORE_H
#define MAAT_UDP_CORE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Low-level AT91SAM7S256 UDP (USB device port) driver: endpoint
 * enable/reset, FIFO access, bus-reset/suspend handling, and the IRQ
 * entry point. Higher layers (usb_control.c, usb_cdc_acm.c, usb_bulk.c)
 * use the helpers here for every UDP_CSR change.
 */

void udp_core_init(void);

/* Attach/detach via PA16 (01-hardware.md): low = attached. */
void usb_attach(void);
void usb_detach(void);

bool usb_is_configured(void);
bool usb_is_suspended(void);

/* Counts bus resets and configuration changes. usb_bulk.c compares it
 * with the value it last saw to know its endpoints were reset. */
uint32_t usb_config_epoch(void);

/* Abort request for the protocol layer: raised by BAUD_CLEAR_COMMS and
 * by a bus reset (docs/spec/03-usb.md, 3.2 and 3.5), from interrupt
 * context. The main loop acknowledges it once it has returned to idle. */
bool usb_abort_pending(void);
void usb_abort_ack(void);
void usb_core_clear_comms(void);

/* Called by usb_control.c. */
void udp_set_address(uint8_t addr);
void udp_set_configured(bool is_configured);

/*
 * UDP_CSR access. Several CSR bits are cleared by writing 0 and left
 * alone by writing 1, so a plain read-modify-write could clear a flag
 * that was set in between: these helpers write 1 to all of them except
 * the ones meant to change. A change takes a few clock cycles to cross
 * into the USB clock domain; the helpers wait for it, with a bound.
 */
void udp_csr_set(unsigned ep, uint32_t bits);
void udp_csr_clear(unsigned ep, uint32_t bits);

static inline uint32_t udp_csr(unsigned ep);

/* Copies len bytes into ep's FIFO without sending them. */
void udp_ep_fill(unsigned ep, const uint8_t *data, uint32_t len);

/* udp_ep_fill() followed by TXPKTRDY. */
void udp_ep_write(unsigned ep, const uint8_t *data, uint32_t len);

/* Reads len bytes from ep's FIFO. The caller takes len from
 * udp_csr_rx_count() and clears the RX flag afterwards. */
void udp_ep_read(unsigned ep, uint8_t *buf, uint32_t len);

/* Resets an endpoint's FIFO and data toggle. */
void udp_ep_reset(unsigned ep);

#include "reg_udp.h"

static inline uint32_t udp_csr(unsigned ep) { return UDP->UDP_CSR[ep]; }

static inline uint32_t udp_csr_rx_count(uint32_t csr) { return (csr >> UDP_CSR_RXBYTECNT_SHIFT) & 0x7FFu; }

#endif /* MAAT_UDP_CORE_H */
