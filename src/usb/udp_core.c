/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stddef.h>

#include "aic_init.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "reg_aic.h"
#include "reg_pmc.h"
#include "reg_udp.h"
#include "udp_core.h"
#include "usb_bulk.h"
#include "usb_control.h"
#include "usb_descriptors.h"

/* CSR flags that a write of 1 leaves unchanged and a write of 0 clears. */
#define CSR_NO_EFFECT_ONES                                                                                             \
    (UDP_CSR_RX_DATA_BK0 | UDP_CSR_RX_DATA_BK1 | UDP_CSR_STALLSENT | UDP_CSR_RXSETUP | UDP_CSR_TXCOMP)

/* A CSR change is visible after about three USB clock periods. The
 * bound only matters if the peripheral never reports it. */
#define CSR_SYNC_TRIES 64u

static volatile bool     configured;
static volatile bool     suspended;
static volatile uint32_t config_epoch;
static volatile uint32_t abort_raised;
static volatile uint32_t abort_seen;

void usb_attach(void) { pio_assert(PIN_DP_PUP); /* PA16 low = attached */ }

void usb_detach(void)
{
    pio_deassert(PIN_DP_PUP); /* PA16 high = detached */
    configured = false;
    suspended  = false;
    config_epoch++;
    abort_raised++;
}

bool usb_is_configured(void) { return configured; }

bool usb_is_suspended(void) { return suspended; }

uint32_t usb_config_epoch(void) { return config_epoch; }

bool usb_abort_pending(void) { return abort_raised != abort_seen; }

void usb_abort_ack(void) { abort_seen = abort_raised; }

void usb_core_clear_comms(void) { abort_raised++; }

void udp_csr_set(unsigned ep, uint32_t bits)
{
    uint32_t tries;

    UDP->UDP_CSR[ep] = UDP->UDP_CSR[ep] | CSR_NO_EFFECT_ONES | bits;

    for(tries = 0; tries < CSR_SYNC_TRIES && (UDP->UDP_CSR[ep] & bits) != bits; tries++);
}

void udp_csr_clear(unsigned ep, uint32_t bits)
{
    uint32_t tries;

    UDP->UDP_CSR[ep] = (UDP->UDP_CSR[ep] | CSR_NO_EFFECT_ONES) & ~bits;

    for(tries = 0; tries < CSR_SYNC_TRIES && (UDP->UDP_CSR[ep] & bits) != 0u; tries++);
}

/* The flux stream goes through here, 64 bytes at a time: bytes up to a
 * word boundary, then whole words (one load for four FIFO writes), then
 * the rest. The FIFO takes the low byte of each write. */
typedef uint32_t __attribute__((may_alias)) aliased_word_t;

void udp_ep_fill(unsigned ep, const uint8_t *data, uint32_t len)
{
    volatile uint32_t *fdr = &UDP->UDP_FDR[ep];

    for(; len > 0 && ((uintptr_t)data & 3u) != 0; len--) *fdr = *data++;

    for(; len >= 4; len -= 4, data += 4)
    {
        uint32_t word = *(const aliased_word_t *)(const void *)data;

        *fdr = word & 0xFFu;
        *fdr = (word >> 8) & 0xFFu;
        *fdr = (word >> 16) & 0xFFu;
        *fdr = word >> 24;
    }

    while(len--) *fdr = *data++;
}

void udp_ep_write(unsigned ep, const uint8_t *data, uint32_t len)
{
    udp_ep_fill(ep, data, len);
    udp_csr_set(ep, UDP_CSR_TXPKTRDY);
}

void udp_ep_read(unsigned ep, uint8_t *buf, uint32_t len)
{
    while(len--) *buf++ = (uint8_t)UDP->UDP_FDR[ep];
}

void udp_ep_reset(unsigned ep)
{
    UDP->UDP_RST_EP |= UDP_RST_EP_BIT(ep);
    UDP->UDP_RST_EP &= ~UDP_RST_EP_BIT(ep);
}

void udp_set_address(uint8_t addr)
{
    UDP->UDP_FADDR    = UDP_FADDR_FEN | addr;
    UDP->UDP_GLB_STAT = (addr != 0) ? UDP_GLB_STAT_FADDEN : 0;
}

void udp_set_configured(bool is_configured)
{
    udp_ep_reset(USB_EP_BULK_OUT);
    udp_ep_reset(USB_EP_BULK_IN);
    udp_ep_reset(USB_EP_NOTIFY);

    if(is_configured)
    {
        UDP->UDP_CSR[USB_EP_BULK_OUT] = UDP_CSR_EPEDS | UDP_CSR_EPTYPE_BULK_OUT;
        UDP->UDP_CSR[USB_EP_BULK_IN]  = UDP_CSR_EPEDS | UDP_CSR_EPTYPE_BULK_IN;
        UDP->UDP_CSR[USB_EP_NOTIFY]   = UDP_CSR_EPEDS | UDP_CSR_EPTYPE_INT_IN;
        UDP->UDP_GLB_STAT             = UDP_GLB_STAT_CONFG;
        UDP->UDP_IER                  = 1u << USB_EP_BULK_IN; /* TXCOMP: usb_bulk_in_irq() */
    }
    else
    {
        UDP->UDP_CSR[USB_EP_BULK_OUT] = 0;
        UDP->UDP_CSR[USB_EP_BULK_IN]  = 0;
        UDP->UDP_CSR[USB_EP_NOTIFY]   = 0;
        UDP->UDP_GLB_STAT             = UDP_GLB_STAT_FADDEN;
        UDP->UDP_IDR                  = 1u << USB_EP_BULK_IN;
    }

    configured = is_configured;
    config_epoch++;
}

static void handle_bus_reset(void)
{
    UDP->UDP_ICR = 0xFFFFFFFFu;

    UDP->UDP_RST_EP = 0xFu;
    UDP->UDP_RST_EP = 0;

    UDP->UDP_FADDR    = UDP_FADDR_FEN;
    UDP->UDP_GLB_STAT = 0;

    UDP->UDP_CSR[USB_EP_CONTROL]  = UDP_CSR_EPEDS | UDP_CSR_EPTYPE_CTRL;
    UDP->UDP_CSR[USB_EP_BULK_OUT] = 0;
    UDP->UDP_CSR[USB_EP_BULK_IN]  = 0;
    UDP->UDP_CSR[USB_EP_NOTIFY]   = 0;

    usb_control_reset();

    configured = false;
    suspended  = false;
    config_epoch++;

    /* docs/spec/03-usb.md, 3.5: a bus reset returns the protocol to idle
     * and stops a flux read, like BAUD_CLEAR_COMMS. */
    abort_raised++;

    UDP->UDP_IDR = 0xFFFFFFFFu;
    UDP->UDP_IER = UDP_INT_EP0 | UDP_ISR_RXSUSP;
}

static void udp_isr(void)
{
    uint32_t isr = UDP->UDP_ISR;

    /* End of bus reset can't be masked; the rest only counts if enabled. */
    isr &= UDP->UDP_IMR | UDP_ISR_ENDBUSRES;

    if(isr & UDP_ISR_ENDBUSRES)
    {
        handle_bus_reset();

        return;
    }

    if(isr & UDP_ISR_RXSUSP)
    {
        /* The main loop turns the drive off (03-usb.md, 3.5). */
        suspended    = true;
        UDP->UDP_IDR = UDP_ISR_RXSUSP;
        UDP->UDP_IER = UDP_ISR_RXRSM | UDP_ISR_WAKEUP;
        UDP->UDP_ICR = UDP_ISR_RXSUSP;
    }
    else if(isr & (UDP_ISR_RXRSM | UDP_ISR_WAKEUP))
    {
        suspended    = false;
        UDP->UDP_IDR = UDP_ISR_RXRSM | UDP_ISR_WAKEUP;
        UDP->UDP_IER = UDP_ISR_RXSUSP;
        UDP->UDP_ICR = UDP_ISR_RXRSM | UDP_ISR_WAKEUP | UDP_ISR_RXSUSP;
    }

    if(isr & UDP_INT_EP0) usb_control_handle_ep0();

    if(isr & (1u << USB_EP_BULK_IN)) usb_bulk_in_irq();
}

void udp_core_init(void)
{
    /* The UDP needs its 48 MHz clock (UDPCK) and its peripheral clock. */
    PMC->PMC_SCER = PMC_SCER_UDP;
    PMC->PMC_PCER = 1u << PID_UDP;

    UDP->UDP_IDR  = 0xFFFFFFFFu;
    UDP->UDP_ICR  = 0xFFFFFFFFu;
    UDP->UDP_TXVC = 0; /* transceiver enabled */

    usb_control_reset();

    aic_configure_irq(AIC_SRC_UDP, 6, udp_isr);
}
