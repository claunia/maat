/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "usb_bulk.h"
#include "cpu.h"
#include "reg_udp.h"
#include "ring_buffer.h"
#include "tc_tick.h"
#include "udp_core.h"
#include "usb_descriptors.h"

#define USB_BULK_RING_SIZE 1024u /* power of two */

static uint8_t       rx_storage[USB_BULK_RING_SIZE];
static uint8_t       tx_storage[USB_BULK_RING_SIZE];
static ring_buffer_t rx_ring;
static ring_buffer_t tx_ring;

static uint32_t         seen_epoch;   /* usb_config_epoch() the endpoint state below belongs to */
static uint32_t         rx_next_bank; /* bank the next OUT packet is expected in */
static volatile uint8_t tx_banks;     /* IN banks holding a packet: 0, 1 or 2; the IRQ changes it */
static bool             tx_need_zlp;  /* the last packet was full: a short one must follow */

void usb_bulk_init(void)
{
    ring_buffer_init(&rx_ring, rx_storage, USB_BULK_RING_SIZE);
    ring_buffer_init(&tx_ring, tx_storage, USB_BULK_RING_SIZE);
    rx_next_bank = UDP_CSR_RX_DATA_BK0;
}

/* Takes one received packet out of the endpoint, if there is one.
 * Returns its length (which can be 0) or -1. */
static int rx_take_packet(uint8_t *packet)
{
    uint32_t csr   = udp_csr(USB_EP_BULK_OUT);
    uint32_t banks = csr & (UDP_CSR_RX_DATA_BK0 | UDP_CSR_RX_DATA_BK1);
    uint32_t bank, len;

    if(banks == 0) return -1;

    /* With both banks full, the FIFO shows the older packet first; the
     * banks alternate, so it is the one expected next. */
    bank = (banks == (UDP_CSR_RX_DATA_BK0 | UDP_CSR_RX_DATA_BK1)) ? rx_next_bank : banks;
    len  = udp_csr_rx_count(csr);

    if(len > USB_BULK_MAX_PACKET) len = USB_BULK_MAX_PACKET;

    udp_ep_read(USB_EP_BULK_OUT, packet, len);
    udp_csr_clear(USB_EP_BULK_OUT, bank);
    rx_next_bank = (bank == UDP_CSR_RX_DATA_BK0) ? UDP_CSR_RX_DATA_BK1 : UDP_CSR_RX_DATA_BK0;

    return (int)len;
}

static void poll_rx(void)
{
    uint8_t packet[USB_BULK_MAX_PACKET];
    int     len, i;

    /* Until a packet is taken the host is NAKed, which is the flow
     * control: only take one when all of it fits. */
    if(ring_buffer_free_space(&rx_ring) < USB_BULK_MAX_PACKET) return;

    len = rx_take_packet(packet);

    for(i = 0; i < len; i++) (void)ring_buffer_push(&rx_ring, packet[i]);
}

int usb_bulk_rx_direct(uint8_t *packet)
{
    if(!usb_is_configured() || seen_epoch != usb_config_epoch() || !ring_buffer_is_empty(&rx_ring)) return -1;

    return rx_take_packet(packet);
}

/* Moves up to one packet from the TX buffer into the IN FIFO. */
static uint32_t tx_load(void)
{
    uint8_t  packet[USB_BULK_MAX_PACKET];
    uint32_t len = 0;

    while(len < sizeof(packet) && ring_buffer_pop(&tx_ring, &packet[len])) len++;

    udp_ep_fill(USB_EP_BULK_IN, packet, len);
    tx_need_zlp = len == sizeof(packet);

    return len;
}

/*
 * Dual-bank transmission (datasheet, "Data IN transaction, ping-pong"):
 * a packet is written to the FIFO and released with TXPKTRDY; the next
 * one can be written right away into the other bank, but may only be
 * released when TXCOMP reports the first one sent -- TXPKTRDY first,
 * then TXCOMP is cleared.
 *
 * The release has to be quick: the host asks for the next packet right
 * after the first, and a NAK costs it the slot. So TXCOMP also raises the
 * UDP interrupt (usb_bulk_in_irq), and the code below that looks at
 * tx_banks runs with IRQ masked.
 */
static void tx_service_complete(void)
{
    if(!(udp_csr(USB_EP_BULK_IN) & UDP_CSR_TXCOMP)) return;

    if(tx_banks == 2) udp_csr_set(USB_EP_BULK_IN, UDP_CSR_TXPKTRDY);

    udp_csr_clear(USB_EP_BULK_IN, UDP_CSR_TXCOMP);

    if(tx_banks > 0) tx_banks--;
}

void usb_bulk_in_irq(void) { tx_service_complete(); }

static void poll_tx_masked(void)
{
    tx_service_complete();

    if(tx_banks == 0 && (!ring_buffer_is_empty(&tx_ring) || tx_need_zlp))
    {
        tx_load();
        udp_csr_set(USB_EP_BULK_IN, UDP_CSR_TXPKTRDY);
        tx_banks = 1;
    }

    /* The second bank is only worth filling with a whole packet. */
    if(tx_banks == 1 && ring_buffer_count(&tx_ring) >= USB_BULK_MAX_PACKET)
    {
        tx_load();
        tx_banks = 2;
    }
}

static void poll_tx(void)
{
    uint32_t cpsr = cpu_irq_save();

    poll_tx_masked();
    cpu_irq_restore(cpsr);
}

uint32_t usb_bulk_tx_direct(const uint8_t *data, uint32_t len)
{
    uint32_t cpsr;

    if(!usb_is_configured() || seen_epoch != usb_config_epoch()) return 0;

    if(!ring_buffer_is_empty(&tx_ring))
    {
        poll_tx();

        return 0;
    }

    if(len > USB_BULK_MAX_PACKET) len = USB_BULK_MAX_PACKET;

    cpsr = cpu_irq_save();
    tx_service_complete();

    if(tx_banks == 0 && len > 0)
    {
        udp_ep_fill(USB_EP_BULK_IN, data, len);
        udp_csr_set(USB_EP_BULK_IN, UDP_CSR_TXPKTRDY);
        tx_banks = 1;
    }
    else if(tx_banks == 1 && len == USB_BULK_MAX_PACKET)
    {
        udp_ep_fill(USB_EP_BULK_IN, data, len);
        tx_banks = 2;
    }
    else
        len = 0;

    cpu_irq_restore(cpsr);

    if(len != 0) tx_need_zlp = len == USB_BULK_MAX_PACKET;

    return len;
}

void usb_bulk_poll(void)
{
    deadman_kick();

    if(seen_epoch != usb_config_epoch())
    {
        /* The endpoints were reset under us. */
        uint32_t cpsr = cpu_irq_save();

        seen_epoch   = usb_config_epoch();
        rx_next_bank = UDP_CSR_RX_DATA_BK0;
        tx_banks     = 0;
        tx_need_zlp  = false;
        cpu_irq_restore(cpsr);
    }

    if(!usb_is_configured()) return;

    poll_rx();
    poll_tx();
}

void usb_bulk_flush(void)
{
    rx_ring.tail = rx_ring.head;
    tx_ring.head = tx_ring.tail;
    tx_need_zlp  = false;
}

bool usb_bulk_rx_pop(uint8_t *out) { return ring_buffer_pop(&rx_ring, out); }

uint32_t usb_bulk_rx_available(void) { return ring_buffer_count(&rx_ring); }

bool usb_bulk_tx_push(uint8_t byte) { return ring_buffer_push(&tx_ring, byte); }

uint32_t usb_bulk_tx_free_space(void) { return ring_buffer_free_space(&tx_ring); }

bool usb_bulk_tx_write(const uint8_t *data, uint32_t len)
{
    while(len > 0)
    {
        if(ring_buffer_push(&tx_ring, *data))
        {
            data++;
            len--;

            continue;
        }

        if(!usb_is_configured() || usb_abort_pending()) return false;

        usb_bulk_poll();
    }

    return true;
}

bool usb_bulk_tx_is_empty(void) { return ring_buffer_is_empty(&tx_ring) && tx_banks == 0 && !tx_need_zlp; }
