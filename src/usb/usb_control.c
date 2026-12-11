/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stddef.h>
#include "mem.h"

#include "reg_udp.h"
#include "udp_core.h"
#include "usb_cdc.h"
#include "usb_cdc_acm.h"
#include "usb_control.h"
#include "usb_descriptors.h"

/*
 * EP0 control transfer state machine. Runs synchronously inside the UDP
 * ISR: control transfers are small (at most a few 64-byte packets) and
 * infrequent, so polling TXPKTRDY/RX_DATA_BK0 within the handler is
 * simple and, unlike flux capture, has no hard latency requirement. If
 * this ever proves too slow in practice, revisit as a proper multi-call
 * state machine driven by repeated EP0 interrupts.
 */

typedef struct __attribute__((packed))
{
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} usb_setup_packet_t;

#define USB_REQ_DIR_MASK  0x80u
#define USB_REQ_TYPE_MASK 0x60u
#define USB_REQ_TYPE_CLASS 0x20u

/* Pending OUT-direction class request (e.g. SET_LINE_CODING), whose data
 * stage arrives as a later EP0 interrupt once RX_DATA_BK0 is set. */
static bool out_pending;
static uint8_t out_request;
static uint16_t out_length;

static void send_zero_length_status(void)
{
    udp_ep_write(USB_EP_CONTROL, NULL, 0);
}

static void send_data(const uint8_t *data, uint16_t len, uint16_t wLength)
{
    uint16_t remaining = (len < wLength) ? len : wLength;
    uint16_t offset = 0;

    do
    {
        uint8_t chunk = (remaining - offset > 64) ? 64 : (uint8_t)(remaining - offset);

        while(udp_ep_flag_set(USB_EP_CONTROL, UDP_CSR_TXPKTRDY))
            ;
        udp_ep_write(USB_EP_CONTROL, data + offset, chunk);
        offset = (uint16_t)(offset + chunk);
    } while(offset < remaining);

    /* A short final packet (chunk < 64) already signals the end of the
     * data stage to the host; nothing else to send if remaining is an
     * exact multiple of 64 and smaller than wLength (Maat's descriptors
     * never are). */
}

static void handle_get_descriptor(const usb_setup_packet_t *setup)
{
    uint8_t desc_type = (uint8_t)(setup->wValue >> 8);
    uint8_t desc_index = (uint8_t)setup->wValue;

    if(desc_type == USB_DESC_TYPE_DEVICE)
    {
        send_data((const uint8_t *)&usb_device_descriptor, sizeof(usb_device_descriptor), setup->wLength);
    }
    else if(desc_type == USB_DESC_TYPE_CONFIGURATION)
    {
        send_data((const uint8_t *)&usb_full_config_descriptor, sizeof(usb_full_config_descriptor), setup->wLength);
    }
    else if(desc_type == USB_DESC_TYPE_STRING)
    {
        uint8_t buf[64];
        uint8_t len = usb_build_string_descriptor(desc_index, buf, sizeof(buf));

        if(len == 0)
        {
            udp_ep_stall(USB_EP_CONTROL);
            return;
        }
        send_data(buf, len, setup->wLength);
    }
    else
    {
        udp_ep_stall(USB_EP_CONTROL);
    }
}

static void handle_standard_request(const usb_setup_packet_t *setup)
{
    switch(setup->bRequest)
    {
    case USB_REQ_GET_DESCRIPTOR:
        handle_get_descriptor(setup);
        break;

    case USB_REQ_SET_ADDRESS:
        send_zero_length_status();
        while(udp_ep_flag_set(USB_EP_CONTROL, UDP_CSR_TXPKTRDY))
            ;
        udp_set_address((uint8_t)setup->wValue);
        break;

    case USB_REQ_SET_CONFIGURATION:
        send_zero_length_status();
        if(setup->wValue != 0)
        {
            udp_ep_enable(USB_EP_BULK_OUT, UDP_CSR_EPTYPE_BULK_OUT);
            udp_ep_enable(USB_EP_BULK_IN, UDP_CSR_EPTYPE_BULK_IN);
            udp_ep_enable(USB_EP_NOTIFY, UDP_CSR_EPTYPE_INT_IN);
            usb_core_notify_configured(true);
        }
        else
        {
            usb_core_notify_configured(false);
        }
        break;

    case USB_REQ_GET_STATUS:
        {
            static const uint8_t status[2] = {0, 0};
            send_data(status, sizeof(status), setup->wLength);
        }
        break;

    default:
        udp_ep_stall(USB_EP_CONTROL);
        break;
    }
}

static void handle_class_request(const usb_setup_packet_t *setup)
{
    if((setup->bmRequestType & USB_REQ_DIR_MASK) != 0)
    {
        /* IN-direction class request (GET_LINE_CODING): answer now. */
        uint8_t data[sizeof(cdc_line_coding_t)];
        uint8_t len = usb_cdc_acm_get_line_coding(data, sizeof(data));

        send_data(data, len, setup->wLength);
        return;
    }

    if(setup->wLength == 0)
    {
        /* No data stage (SET_CONTROL_LINE_STATE, SEND_BREAK). */
        usb_cdc_acm_handle_request(setup->bRequest, setup->wValue, NULL, 0);
        send_zero_length_status();
        return;
    }

    /* OUT-direction with a data stage (SET_LINE_CODING): the payload
     * arrives on a later EP0 interrupt, once RX_DATA_BK0 is set. */
    out_pending = true;
    out_request = setup->bRequest;
    out_length = setup->wLength;
}

static void handle_pending_out_data(void)
{
    uint8_t data[64];
    uint8_t len = udp_ep_read(USB_EP_CONTROL, data);

    udp_ep_clear_flag(USB_EP_CONTROL, UDP_CSR_RX_DATA_BK0);

    usb_cdc_acm_handle_request(out_request, 0, data, (len < out_length) ? len : (uint8_t)out_length);
    out_pending = false;

    send_zero_length_status();
}

void usb_control_handle_ep0(void)
{
    if(udp_ep_flag_set(USB_EP_CONTROL, UDP_CSR_RXSETUP))
    {
        usb_setup_packet_t setup;
        uint8_t raw[8];

        udp_ep_read(USB_EP_CONTROL, raw);
        memcpy(&setup, raw, sizeof(setup));

        udp_ep_clear_flag(USB_EP_CONTROL, UDP_CSR_RXSETUP);

        if((setup.bmRequestType & USB_REQ_TYPE_MASK) == USB_REQ_TYPE_CLASS)
            handle_class_request(&setup);
        else
            handle_standard_request(&setup);

        return;
    }

    if(out_pending && udp_ep_flag_set(USB_EP_CONTROL, UDP_CSR_RX_DATA_BK0))
        handle_pending_out_data();

    if(udp_ep_flag_set(USB_EP_CONTROL, UDP_CSR_TXCOMP))
        udp_ep_clear_flag(USB_EP_CONTROL, UDP_CSR_TXCOMP);

    if(udp_ep_flag_set(USB_EP_CONTROL, UDP_CSR_STALLSENT))
        udp_ep_clear_flag(USB_EP_CONTROL, UDP_CSR_STALLSENT);
}
