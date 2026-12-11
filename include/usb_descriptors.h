/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_DESCRIPTORS_H
#define MAAT_USB_DESCRIPTORS_H

#include <stdint.h>

#include "usb_cdc.h"

/* Endpoint assignment (AT91SAM7S256 UDP has exactly 4 endpoints, 0-3). */
#define USB_EP_CONTROL   0
#define USB_EP_BULK_OUT  1 /* dual-banked, data interface */
#define USB_EP_BULK_IN   2 /* dual-banked, data interface */
#define USB_EP_NOTIFY    3 /* interrupt IN, comm interface */

/* The AT91SAM7S UDP's endpoint 0 FIFO holds 8 bytes (datasheet, UDP
 * endpoint description table). */
#define USB_EP0_MAX_PACKET 8u
#define USB_BULK_MAX_PACKET 64u

/* Longest string descriptor: the 31-character serial number. */
#define USB_STRING_DESC_MAX (2u + 2u * 31u)

#define USB_STRING_IDX_LANG         0
#define USB_STRING_IDX_MANUFACTURER 1
#define USB_STRING_IDX_PRODUCT      2
#define USB_STRING_IDX_SERIAL       3

extern const usb_device_descriptor_t usb_device_descriptor;

typedef struct __attribute__((packed))
{
    usb_config_descriptor_t    config;
    usb_interface_descriptor_t comm_itf;
    cdc_header_descriptor_t    cdc_header;
    cdc_call_mgmt_descriptor_t cdc_call_mgmt;
    cdc_acm_descriptor_t       cdc_acm;
    cdc_union_descriptor_t     cdc_union;
    usb_endpoint_descriptor_t  notify_ep;
    usb_interface_descriptor_t data_itf;
    usb_endpoint_descriptor_t  bulk_out_ep;
    usb_endpoint_descriptor_t  bulk_in_ep;
} usb_full_config_descriptor_t;

extern const usb_full_config_descriptor_t usb_full_config_descriptor;

/* Builds a USB string descriptor (UTF-16LE) for the given index into
 * `out` (caller-provided buffer of USB_STRING_DESC_MAX bytes). Returns the
 * descriptor length (bLength), or 0 if the index doesn't exist. Index 0
 * is the language-ID descriptor; index USB_STRING_IDX_SERIAL is built
 * from the image header's serial field (image_header_get()), not a
 * static string. */
uint8_t usb_build_string_descriptor(uint8_t index, uint8_t *out, uint8_t out_capacity);

#endif /* MAAT_USB_DESCRIPTORS_H */
