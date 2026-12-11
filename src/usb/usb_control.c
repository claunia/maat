/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>
#include <stddef.h>

#include "mem.h"
#include "reg_udp.h"
#include "udp_core.h"
#include "usb_cdc.h"
#include "usb_cdc_acm.h"
#include "usb_control.h"
#include "usb_descriptors.h"

/*
 * EP0 control transfers. The AT91SAM7S UDP's endpoint 0 holds 8 bytes, so
 * every data stage is cut into 8-byte packets, one per TXCOMP interrupt.
 */

#define EP0_PACKET_SIZE USB_EP0_MAX_PACKET

#define USB_REQ_DIR_IN 0x80u
#define USB_REQ_TYPE_MASK 0x60u
#define USB_REQ_TYPE_STANDARD 0x00u
#define USB_REQ_TYPE_CLASS 0x20u
#define USB_REQ_RECIPIENT_MASK 0x1Fu
#define USB_REQ_RECIPIENT_EP 0x02u

typedef struct __attribute__((packed))
{
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} usb_setup_packet_t;

typedef enum
{
    EP0_IDLE,
    EP0_DATA_IN,    /* sending the data stage */
    EP0_DATA_OUT,   /* receiving the data stage */
    EP0_STATUS_IN,  /* zero-length status packet on its way */
    EP0_STATUS_OUT, /* waiting for the host's zero-length status packet */
} ep0_state_t;

static ep0_state_t        state;
static usb_setup_packet_t setup;

static const uint8_t *in_ptr;
static uint16_t       in_left;
static bool           in_zlp;  /* a zero-length packet must end the data stage */
static bool           in_last; /* the packet on its way is the last one */

static uint8_t out_data[EP0_PACKET_SIZE];
static uint8_t out_len;

static bool    address_pending;
static uint8_t pending_address;
static uint8_t configuration;

/* Data-stage source for answers that are built on the fly. It must
 * outlive the interrupt that starts the transfer. */
static uint8_t scratch[USB_STRING_DESC_MAX];

void usb_control_reset(void)
{
    state           = EP0_IDLE;
    address_pending = false;
    configuration   = 0;
}

static void stall(void)
{
    udp_csr_set(USB_EP_CONTROL, UDP_CSR_FORCESTALL);
    state = EP0_IDLE;
}

static void send_status(void)
{
    udp_ep_write(USB_EP_CONTROL, NULL, 0);
    state = EP0_STATUS_IN;
}

static void in_send(void)
{
    uint8_t chunk = in_left > EP0_PACKET_SIZE ? EP0_PACKET_SIZE : (uint8_t)in_left;

    udp_ep_write(USB_EP_CONTROL, in_ptr, chunk);
    in_ptr += chunk;
    in_left -= chunk;

    if(chunk < EP0_PACKET_SIZE)
        in_last = true;
    else if(in_left == 0)
    {
        /* A full last packet: the host only knows the data ended if it
         * got everything it asked for, or a zero-length packet. */
        if(in_zlp)
            in_zlp = false;
        else
            in_last = true;
    }
}

static void start_in(const uint8_t *data, uint16_t len)
{
    in_ptr  = data;
    in_left = len < setup.wLength ? len : setup.wLength;
    in_zlp  = len < setup.wLength && (len % EP0_PACKET_SIZE) == 0;
    in_last = false;
    state   = EP0_DATA_IN;
    in_send();
}

static void handle_get_descriptor(void)
{
    uint8_t type  = (uint8_t)(setup.wValue >> 8);
    uint8_t index = (uint8_t)setup.wValue;
    uint8_t len;

    switch(type)
    {
    case USB_DESC_TYPE_DEVICE:
        start_in((const uint8_t *)&usb_device_descriptor, sizeof(usb_device_descriptor));
        break;

    case USB_DESC_TYPE_CONFIGURATION:
        start_in((const uint8_t *)&usb_full_config_descriptor, sizeof(usb_full_config_descriptor));
        break;

    case USB_DESC_TYPE_STRING:
        len = usb_build_string_descriptor(index, scratch, sizeof(scratch));

        if(len == 0)
            stall();
        else
            start_in(scratch, len);
        break;

    default:
        /* Including the device qualifier: Ma'at is full-speed only. */
        stall();
        break;
    }
}

static void handle_standard_request(void)
{
    switch(setup.bRequest)
    {
    case USB_REQ_GET_STATUS:
        scratch[0] = 0; /* bus-powered, no remote wake-up; endpoints never halted */
        scratch[1] = 0;
        start_in(scratch, 2);
        break;

    case USB_REQ_CLEAR_FEATURE:
        /* ENDPOINT_HALT is the only feature a host clears here. Ma'at
         * never halts a data endpoint, but the request also means
         * "restart with DATA0", which the endpoint reset does. */
        if((setup.bmRequestType & USB_REQ_RECIPIENT_MASK) == USB_REQ_RECIPIENT_EP)
        {
            unsigned ep = setup.wIndex & 0x0Fu;

            if(ep == USB_EP_BULK_OUT || ep == USB_EP_BULK_IN || ep == USB_EP_NOTIFY) udp_ep_reset(ep);
        }

        send_status();
        break;

    case USB_REQ_SET_ADDRESS:
        /* The new address only applies after the status stage. */
        pending_address = (uint8_t)(setup.wValue & 0x7Fu);
        address_pending = true;
        send_status();
        break;

    case USB_REQ_GET_DESCRIPTOR:
        handle_get_descriptor();
        break;

    case USB_REQ_GET_CONFIGURATION:
        scratch[0] = configuration;
        start_in(scratch, 1);
        break;

    case USB_REQ_SET_CONFIGURATION:
        if(setup.wValue > 1)
        {
            stall();
            break;
        }

        configuration = (uint8_t)setup.wValue;
        udp_set_configured(configuration != 0);
        send_status();
        break;

    case USB_REQ_GET_INTERFACE:
        scratch[0] = 0;
        start_in(scratch, 1);
        break;

    case USB_REQ_SET_INTERFACE:
        if(setup.wValue != 0)
            stall();
        else
            send_status();
        break;

    default:
        stall();
        break;
    }
}

static void handle_class_request(void)
{
    if(setup.bmRequestType & USB_REQ_DIR_IN)
    {
        if(setup.bRequest != CDC_REQ_GET_LINE_CODING)
        {
            stall();

            return;
        }

        start_in(scratch, usb_cdc_acm_get_line_coding(scratch, sizeof(scratch)));

        return;
    }

    if(setup.wLength == 0)
    {
        /* SET_CONTROL_LINE_STATE, SEND_BREAK. */
        usb_cdc_acm_handle_request(setup.bRequest, setup.wValue, NULL, 0);
        send_status();

        return;
    }

    if(setup.wLength > sizeof(out_data))
    {
        stall();

        return;
    }

    /* SET_LINE_CODING: its 7 bytes arrive in the next OUT packet. */
    out_len = 0;
    state   = EP0_DATA_OUT;
}

static void handle_setup(void)
{
    uint8_t raw[sizeof(setup)];

    udp_ep_read(USB_EP_CONTROL, raw, sizeof(raw));
    memcpy(&setup, raw, sizeof(setup));

    /* A new SETUP ends whatever transfer was in progress. */
    state           = EP0_IDLE;
    address_pending = false;

    /* The direction of the data stage must be set before RXSETUP is
     * cleared (datasheet, UDP_CSR DIR). */
    if(setup.bmRequestType & USB_REQ_DIR_IN)
        udp_csr_set(USB_EP_CONTROL, UDP_CSR_DIR);
    else
        udp_csr_clear(USB_EP_CONTROL, UDP_CSR_DIR);

    udp_csr_clear(USB_EP_CONTROL, UDP_CSR_RXSETUP | UDP_CSR_FORCESTALL);

    switch(setup.bmRequestType & USB_REQ_TYPE_MASK)
    {
    case USB_REQ_TYPE_STANDARD:
        handle_standard_request();
        break;
    case USB_REQ_TYPE_CLASS:
        handle_class_request();
        break;
    default:
        stall();
        break;
    }
}

static void handle_out_packet(uint32_t csr)
{
    uint32_t count = udp_csr_rx_count(csr);

    if(state != EP0_DATA_OUT)
    {
        /* The host's status packet for an IN transfer. */
        udp_csr_clear(USB_EP_CONTROL, UDP_CSR_RX_DATA_BK0);
        state = EP0_IDLE;

        return;
    }

    if(count > sizeof(out_data) - out_len) count = sizeof(out_data) - out_len;

    udp_ep_read(USB_EP_CONTROL, out_data + out_len, count);
    out_len += (uint8_t)count;
    udp_csr_clear(USB_EP_CONTROL, UDP_CSR_RX_DATA_BK0);

    if(out_len >= setup.wLength || count < EP0_PACKET_SIZE)
    {
        usb_cdc_acm_handle_request(setup.bRequest, setup.wValue, out_data, out_len);
        send_status();
    }
}

static void handle_in_complete(void)
{
    udp_csr_clear(USB_EP_CONTROL, UDP_CSR_TXCOMP);

    if(state == EP0_DATA_IN)
    {
        if(in_last)
            state = EP0_STATUS_OUT;
        else
            in_send();
    }
    else if(state == EP0_STATUS_IN)
    {
        if(address_pending)
        {
            udp_set_address(pending_address);
            address_pending = false;
        }

        state = EP0_IDLE;
    }
}

void usb_control_handle_ep0(void)
{
    uint32_t csr = udp_csr(USB_EP_CONTROL);

    if(csr & UDP_CSR_STALLSENT) udp_csr_clear(USB_EP_CONTROL, UDP_CSR_STALLSENT | UDP_CSR_FORCESTALL);

    if(csr & UDP_CSR_TXCOMP) handle_in_complete();

    if((csr & UDP_CSR_RX_DATA_BK0) && !(csr & UDP_CSR_RXSETUP)) handle_out_packet(csr);

    /* Last: a SETUP packet overrides everything before it. */
    if(csr & UDP_CSR_RXSETUP) handle_setup();
}
