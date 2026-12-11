/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stddef.h>

#include "image_header.h"
#include "usb_descriptors.h"

/*
 * Identity (docs/spec/03-usb.md, 3.3; docs/spec/open-questions.md, #1/#3).
 * Isolated here so adopting the maintainer's final VID/PID/strings is a
 * one-block change.
 *
 * VID/PID: the vendor ID is the maintainer's choice (0xFEFA). The product
 * ID is still the interim 0x0001. Never 03EB:6124 (Atmel SAM-BA) nor
 * 1209:4D69 (Greaseweazle's own), per the hardware rules.
 */
#define MAAT_USB_VID 0xFEFAu
#define MAAT_USB_PID 0x0001u

static const char usb_string_manufacturer[] = "Aaru";
static const char usb_string_product[]      = "Ma'at (gw-compat)";

const usb_device_descriptor_t usb_device_descriptor = {
    .bLength            = sizeof(usb_device_descriptor_t),
    .bDescriptorType    = USB_DESC_TYPE_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = USB_CLASS_CDC,
    .bDeviceSubClass    = 0,
    .bDeviceProtocol    = 0,
    .bMaxPacketSize0    = USB_EP0_MAX_PACKET,
    .idVendor           = MAAT_USB_VID,
    .idProduct          = MAAT_USB_PID,
    .bcdDevice          = (uint16_t)((MAAT_FW_VERSION_MAJOR << 8) | MAAT_FW_VERSION_MINOR),
    .iManufacturer      = USB_STRING_IDX_MANUFACTURER,
    .iProduct           = USB_STRING_IDX_PRODUCT,
    .iSerialNumber      = USB_STRING_IDX_SERIAL,
    .bNumConfigurations = 1,
};

const usb_full_config_descriptor_t usb_full_config_descriptor = {
    .config =
        {
            .bLength             = sizeof(usb_config_descriptor_t),
            .bDescriptorType     = USB_DESC_TYPE_CONFIGURATION,
            .wTotalLength        = sizeof(usb_full_config_descriptor_t),
            .bNumInterfaces      = 2,
            .bConfigurationValue = 1,
            .iConfiguration      = 0,
            .bmAttributes        = USB_CONFIG_ATTR_BUS_POWERED,
            .bMaxPower           = USB_CONFIG_MAX_POWER_MA(100),
        },
    .comm_itf =
        {
            .bLength            = sizeof(usb_interface_descriptor_t),
            .bDescriptorType    = USB_DESC_TYPE_INTERFACE,
            .bInterfaceNumber   = 0,
            .bAlternateSetting  = 0,
            .bNumEndpoints      = 1,
            .bInterfaceClass    = USB_CLASS_CDC,
            .bInterfaceSubClass = USB_SUBCLASS_CDC_ACM,
            .bInterfaceProtocol = 0, /* no class-specific protocol (not AT commands) */
            .iInterface         = 0,
        },
    .cdc_header =
        {
            .bFunctionLength    = sizeof(cdc_header_descriptor_t),
            .bDescriptorType    = CDC_DESC_TYPE_CS_INTERFACE,
            .bDescriptorSubtype = CDC_DESC_SUBTYPE_HEADER,
            .bcdCDC             = 0x0110,
        },
    .cdc_call_mgmt =
        {
            .bFunctionLength    = sizeof(cdc_call_mgmt_descriptor_t),
            .bDescriptorType    = CDC_DESC_TYPE_CS_INTERFACE,
            .bDescriptorSubtype = CDC_DESC_SUBTYPE_CALL_MGMT,
            .bmCapabilities     = 0x00,
            .bDataInterface     = 1,
        },
    .cdc_acm =
        {
            .bFunctionLength    = sizeof(cdc_acm_descriptor_t),
            .bDescriptorType    = CDC_DESC_TYPE_CS_INTERFACE,
            .bDescriptorSubtype = CDC_DESC_SUBTYPE_ACM,
            .bmCapabilities     = 0x06, /* Set/Get Line Coding + Set Control Line State; Send Break */
        },
    .cdc_union =
        {
            .bFunctionLength    = sizeof(cdc_union_descriptor_t),
            .bDescriptorType    = CDC_DESC_TYPE_CS_INTERFACE,
            .bDescriptorSubtype = CDC_DESC_SUBTYPE_UNION,
            .bMasterInterface   = 0,
            .bSlaveInterface0   = 1,
        },
    .notify_ep =
        {
            .bLength          = sizeof(usb_endpoint_descriptor_t),
            .bDescriptorType  = USB_DESC_TYPE_ENDPOINT,
            .bEndpointAddress = USB_EP_NOTIFY | USB_EP_DIR_IN,
            .bmAttributes     = USB_EP_TYPE_INTERRUPT,
            .wMaxPacketSize   = 8,
            .bInterval        = 16,
        },
    .data_itf =
        {
            .bLength            = sizeof(usb_interface_descriptor_t),
            .bDescriptorType    = USB_DESC_TYPE_INTERFACE,
            .bInterfaceNumber   = 1,
            .bAlternateSetting  = 0,
            .bNumEndpoints      = 2,
            .bInterfaceClass    = USB_CLASS_CDC_DATA,
            .bInterfaceSubClass = 0,
            .bInterfaceProtocol = 0,
            .iInterface         = 0,
        },
    .bulk_out_ep =
        {
            .bLength          = sizeof(usb_endpoint_descriptor_t),
            .bDescriptorType  = USB_DESC_TYPE_ENDPOINT,
            .bEndpointAddress = USB_EP_BULK_OUT | USB_EP_DIR_OUT,
            .bmAttributes     = USB_EP_TYPE_BULK,
            .wMaxPacketSize   = 64,
            .bInterval        = 0,
        },
    .bulk_in_ep =
        {
            .bLength          = sizeof(usb_endpoint_descriptor_t),
            .bDescriptorType  = USB_DESC_TYPE_ENDPOINT,
            .bEndpointAddress = USB_EP_BULK_IN | USB_EP_DIR_IN,
            .bmAttributes     = USB_EP_TYPE_BULK,
            .wMaxPacketSize   = 64,
            .bInterval        = 0,
        },
};

static uint8_t ascii_to_utf16le_string_descriptor(const char *ascii, uint8_t *out, uint8_t out_capacity)
{
    uint8_t len = 0;
    uint8_t i;

    /* The serial number field isn't NUL-terminated when it is full. */
    while(len < 31 && ascii[len] != '\0') len++;

    if((uint8_t)(2 + 2 * len) > out_capacity) return 0;

    out[0] = (uint8_t)(2 + 2 * len);
    out[1] = USB_DESC_TYPE_STRING;
    for(i = 0; i < len; i++)
    {
        out[2 + 2 * i]     = (uint8_t)ascii[i];
        out[2 + 2 * i + 1] = 0;
    }

    return out[0];
}

uint8_t usb_build_string_descriptor(uint8_t index, uint8_t *out, uint8_t out_capacity)
{
    if(index == USB_STRING_IDX_LANG)
    {
        if(out_capacity < 4) return 0;
        out[0] = 4;
        out[1] = USB_DESC_TYPE_STRING;
        out[2] = 0x09; /* English (United States), low byte */
        out[3] = 0x04;
        return 4;
    }

    if(index == USB_STRING_IDX_MANUFACTURER)
        return ascii_to_utf16le_string_descriptor(usb_string_manufacturer, out, out_capacity);

    if(index == USB_STRING_IDX_PRODUCT)
        return ascii_to_utf16le_string_descriptor(usb_string_product, out, out_capacity);

    if(index == USB_STRING_IDX_SERIAL)
    {
        const maat_image_header_t *hdr = image_header_get();

        if(hdr->serial[0] == '\0') return ascii_to_utf16le_string_descriptor("0", out, out_capacity);

        return ascii_to_utf16le_string_descriptor(hdr->serial, out, out_capacity);
    }

    return 0;
}
