/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_UDP_CORE_H
#define MAAT_UDP_CORE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Low-level AT91SAM7S256 UDP (USB device port) driver: endpoint
 * enable/reset, FIFO push/pop, bus-reset/suspend handling, and the IRQ
 * entry point. Higher layers (usb_control.c, usb_cdc_acm.c, usb_bulk.c)
 * never touch UDP_* registers directly.
 */

void udp_core_init(void);

/* Attach/detach via PA16 (01-hardware.md): low = attached. These are the
 * only functions in the firmware that drive PIN_DP_PUP. */
void usb_attach(void);
void usb_detach(void);

bool usb_is_configured(void);

/* Raw endpoint helpers, used by usb_control.c and usb_bulk.c. */
void udp_ep_enable(unsigned ep, uint32_t eptype);
void udp_ep_reset(unsigned ep);
void udp_ep_stall(unsigned ep);

/* Writes up to len bytes (len <= 64) to ep's FIFO and sets TXPKTRDY.
 * Caller must have confirmed the bank is free (TXPKTRDY clear). */
void udp_ep_write(unsigned ep, const uint8_t *data, uint8_t len);

/* Reads a received packet from ep's FIFO into buf (capacity >= 64).
 * Returns the packet length. Caller must have confirmed RX_DATA_BK0/BK1
 * is set, and must clear it afterwards. */
uint8_t udp_ep_read(unsigned ep, uint8_t *buf);

/* Called by usb_cdc_acm.c when the host sends BAUD_CLEAR_COMMS, so the
 * GW protocol layer (gw_dispatch.c) can reset its own idle state. Set via
 * udp_core_set_clear_comms_hook() to avoid usb/ depending on gw/. */
void udp_core_set_clear_comms_hook(void (*hook)(void));
void usb_core_clear_comms(void);

/* Called by usb_control.c on SET_CONFIGURATION. */
void usb_core_notify_configured(bool is_configured);

/* UDP_CSR flag bits need read-modify-write-then-confirm to clear (the
 * datasheet notes the clear takes effect one MCK cycle later): these two
 * helpers are the only way any driver touches a CSR flag bit. */
bool udp_ep_flag_set(unsigned ep, uint32_t flag);
void udp_ep_clear_flag(unsigned ep, uint32_t flag);

void udp_set_address(uint8_t addr);

#endif /* MAAT_UDP_CORE_H */
