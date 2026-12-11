/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "reg_udp.h"
#include "ring_buffer.h"
#include "udp_core.h"
#include "usb_bulk.h"
#include "usb_descriptors.h"

#define USB_BULK_RING_SIZE 1024u /* power of two; plenty for stub-response command/ack traffic */

static uint8_t rx_storage[USB_BULK_RING_SIZE];
static uint8_t tx_storage[USB_BULK_RING_SIZE];
static ring_buffer_t rx_ring;
static ring_buffer_t tx_ring;

void usb_bulk_init(void)
{
    ring_buffer_init(&rx_ring, rx_storage, USB_BULK_RING_SIZE);
    ring_buffer_init(&tx_ring, tx_storage, USB_BULK_RING_SIZE);
}

static void poll_rx_bank(uint32_t bank_flag)
{
    uint8_t packet[64];
    uint8_t len;
    uint8_t i;

    if(!udp_ep_flag_set(USB_EP_BULK_OUT, bank_flag))
        return;

    len = udp_ep_read(USB_EP_BULK_OUT, packet);
    udp_ep_clear_flag(USB_EP_BULK_OUT, bank_flag);

    for(i = 0; i < len; i++)
        (void)ring_buffer_push(&rx_ring, packet[i]); /* RX ring is sized far larger than one packet */
}

static void poll_tx(void)
{
    uint8_t packet[64];
    uint8_t len = 0;

    if(udp_ep_flag_set(USB_EP_BULK_IN, UDP_CSR_TXPKTRDY))
        return; /* bank still draining */

    while(len < sizeof(packet) && ring_buffer_pop(&tx_ring, &packet[len]))
        len++;

    if(len > 0)
        udp_ep_write(USB_EP_BULK_IN, packet, len);
}

void usb_bulk_poll(void)
{
    if(!usb_is_configured())
        return;

    poll_rx_bank(UDP_CSR_RX_DATA_BK0);
    poll_rx_bank(UDP_CSR_RX_DATA_BK1);
    poll_tx();
}

bool usb_bulk_rx_pop(uint8_t *out)
{
    return ring_buffer_pop(&rx_ring, out);
}

bool usb_bulk_tx_push(uint8_t byte)
{
    return ring_buffer_push(&tx_ring, byte);
}

uint32_t usb_bulk_rx_available(void)
{
    return ring_buffer_count(&rx_ring);
}

uint32_t usb_bulk_tx_free_space(void)
{
    return ring_buffer_free_space(&tx_ring);
}

bool usb_bulk_tx_is_empty(void)
{
    return ring_buffer_is_empty(&tx_ring) && !udp_ep_flag_set(USB_EP_BULK_IN, UDP_CSR_TXPKTRDY);
}
