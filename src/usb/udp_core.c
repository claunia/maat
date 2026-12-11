/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stddef.h>

#include "aic_init.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "reg_aic.h"
#include "reg_pmc.h"
#include "reg_udp.h"
#include "udp_core.h"
#include "usb_control.h"
#include "usb_descriptors.h"

static bool configured;
static void (*clear_comms_hook)(void);

void usb_attach(void)
{
    pio_assert(PIN_DP_PUP); /* PA16 low = attached */
}

void usb_detach(void)
{
    pio_deassert(PIN_DP_PUP); /* PA16 high = detached */
    configured = false;
}

bool usb_is_configured(void)
{
    return configured;
}

void udp_core_set_clear_comms_hook(void (*hook)(void))
{
    clear_comms_hook = hook;
}

void udp_ep_enable(unsigned ep, uint32_t eptype)
{
    UDP->UDP_CSR[ep] = eptype | UDP_CSR_EPEDS;
}

void udp_ep_reset(unsigned ep)
{
    UDP->UDP_RST_EP = UDP_RST_EP_BIT(ep);
    UDP->UDP_RST_EP = 0;
}

void udp_ep_stall(unsigned ep)
{
    UDP->UDP_CSR[ep] |= UDP_CSR_FORCESTALL;
}

bool udp_ep_flag_set(unsigned ep, uint32_t flag)
{
    return (UDP->UDP_CSR[ep] & flag) != 0u;
}

void udp_ep_clear_flag(unsigned ep, uint32_t flag)
{
    UDP->UDP_CSR[ep] &= ~flag;
    while(UDP->UDP_CSR[ep] & flag)
        ;
}

void udp_set_address(uint8_t addr)
{
    UDP->UDP_FADDR = UDP_FADDR_FEN | addr;
    UDP->UDP_GLB_STAT = (addr != 0) ? UDP_GLB_STAT_FADDEN : 0;
}

void udp_ep_write(unsigned ep, const uint8_t *data, uint8_t len)
{
    uint8_t i;

    for(i = 0; i < len; i++)
        UDP->UDP_FDR[ep] = data[i];

    UDP->UDP_CSR[ep] |= UDP_CSR_TXPKTRDY;
}

uint8_t udp_ep_read(unsigned ep, uint8_t *buf)
{
    uint8_t len = (uint8_t)((UDP->UDP_CSR[ep] >> UDP_CSR_RXBYTECNT_SHIFT) & 0x7FFu);
    uint8_t i;

    for(i = 0; i < len; i++)
        buf[i] = (uint8_t)UDP->UDP_FDR[ep];

    return len;
}

static void handle_bus_reset(void)
{
    UDP->UDP_ICR = UDP_ISR_ENDBUSRES;

    UDP->UDP_FADDR = UDP_FADDR_FEN;
    UDP->UDP_GLB_STAT = 0;
    configured = false;

    udp_ep_reset(USB_EP_CONTROL);
    udp_ep_enable(USB_EP_CONTROL, UDP_CSR_EPTYPE_CTRL);

    UDP->UDP_IER = UDP_INT_EP0;
}

static void udp_isr(void)
{
    uint32_t isr = UDP->UDP_ISR & UDP->UDP_IMR;

    if(isr & UDP_ISR_ENDBUSRES)
    {
        handle_bus_reset();
        return;
    }

    if(isr & UDP_INT_EP0)
        usb_control_handle_ep0();

    if(isr & UDP_ISR_RXSUSP)
    {
        UDP->UDP_ICR = UDP_ISR_RXSUSP;
        /* docs/spec/03-usb.md, 3.5: SHOULD turn off motors/deselect on
         * suspend; drive control isn't implemented yet in this pass. */
    }
}

void usb_core_notify_configured(bool is_configured)
{
    configured = is_configured;
}

void usb_core_clear_comms(void)
{
    if(clear_comms_hook != NULL)
        clear_comms_hook();
}

void udp_core_init(void)
{
    PMC->PMC_PCER = 1u << PID_UDP;

    UDP->UDP_IDR = 0xFFFFFFFFu;
    UDP->UDP_ICR = 0xFFFFFFFFu;

    aic_configure_irq(AIC_SRC_UDP, 6, udp_isr);

    UDP->UDP_IER = UDP_ISR_ENDBUSRES;
}
