/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_USB_CDC_H
#define MAAT_USB_CDC_H

#include <stdint.h>

/* Generic USB / CDC-ACM descriptor types and class-request constants.
 * Nothing in this header is AT91-specific; it is a plain transcription of
 * the USB 2.0 and CDC 1.1 specifications (public, non-proprietary) and is
 * the one header in include/ that is also exercised by host-side tests
 * (tests/test_usb_descriptors.c). */

/* ---- Standard requests Maat must handle (03-usb.md, 3.2) ---- */

#define USB_REQ_GET_STATUS        0x00u
#define USB_REQ_CLEAR_FEATURE     0x01u
#define USB_REQ_SET_ADDRESS       0x05u
#define USB_REQ_GET_DESCRIPTOR    0x06u
#define USB_REQ_GET_CONFIGURATION 0x08u
#define USB_REQ_SET_CONFIGURATION 0x09u
#define USB_REQ_GET_INTERFACE     0x0Au
#define USB_REQ_SET_INTERFACE     0x0Bu

/* ---- CDC class requests (03-usb.md, 3.2) ---- */

#define CDC_REQ_SET_LINE_CODING        0x20u
#define CDC_REQ_GET_LINE_CODING        0x21u
#define CDC_REQ_SET_CONTROL_LINE_STATE 0x22u
#define CDC_REQ_SEND_BREAK             0x23u

#define USB_DESC_TYPE_DEVICE        0x01u
#define USB_DESC_TYPE_CONFIGURATION 0x02u
#define USB_DESC_TYPE_STRING        0x03u
#define USB_DESC_TYPE_INTERFACE     0x04u
#define USB_DESC_TYPE_ENDPOINT      0x05u

#define CDC_DESC_TYPE_CS_INTERFACE  0x24u
#define CDC_DESC_SUBTYPE_HEADER        0x00u
#define CDC_DESC_SUBTYPE_CALL_MGMT     0x01u
#define CDC_DESC_SUBTYPE_ACM            0x02u
#define CDC_DESC_SUBTYPE_UNION          0x06u

#define USB_CLASS_CDC            0x02u
#define USB_SUBCLASS_CDC_ACM     0x02u
#define USB_PROTOCOL_CDC_AT      0x01u
#define USB_CLASS_CDC_DATA       0x0Au

#define USB_EP_DIR_IN  0x80u
#define USB_EP_DIR_OUT 0x00u

#define USB_EP_TYPE_INTERRUPT 0x03u
#define USB_EP_TYPE_BULK      0x02u

typedef struct __attribute__((packed))
{
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t bcdUSB;
    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;
    uint8_t  bMaxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  iManufacturer;
    uint8_t  iProduct;
    uint8_t  iSerialNumber;
    uint8_t  bNumConfigurations;
} usb_device_descriptor_t;

_Static_assert(sizeof(usb_device_descriptor_t) == 18, "usb_device_descriptor_t must be 18 bytes");

typedef struct __attribute__((packed))
{
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t wTotalLength;
    uint8_t  bNumInterfaces;
    uint8_t  bConfigurationValue;
    uint8_t  iConfiguration;
    uint8_t  bmAttributes;
    uint8_t  bMaxPower;
} usb_config_descriptor_t;

_Static_assert(sizeof(usb_config_descriptor_t) == 9, "usb_config_descriptor_t must be 9 bytes");

#define USB_CONFIG_ATTR_BUS_POWERED 0x80u /* bit 7 reserved=1, self-powered=0, remote wakeup=0 */
#define USB_CONFIG_MAX_POWER_MA(ma) ((uint8_t)((ma) / 2))

typedef struct __attribute__((packed))
{
    uint8_t bLength;
    uint8_t bDescriptorType;
    uint8_t bInterfaceNumber;
    uint8_t bAlternateSetting;
    uint8_t bNumEndpoints;
    uint8_t bInterfaceClass;
    uint8_t bInterfaceSubClass;
    uint8_t bInterfaceProtocol;
    uint8_t iInterface;
} usb_interface_descriptor_t;

_Static_assert(sizeof(usb_interface_descriptor_t) == 9, "usb_interface_descriptor_t must be 9 bytes");

typedef struct __attribute__((packed))
{
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint8_t  bEndpointAddress;
    uint8_t  bmAttributes;
    uint16_t wMaxPacketSize;
    uint8_t  bInterval;
} usb_endpoint_descriptor_t;

_Static_assert(sizeof(usb_endpoint_descriptor_t) == 7, "usb_endpoint_descriptor_t must be 7 bytes");

/* CDC functional descriptors (header, call management, ACM, union). */

typedef struct __attribute__((packed))
{
    uint8_t  bFunctionLength;
    uint8_t  bDescriptorType;
    uint8_t  bDescriptorSubtype;
    uint16_t bcdCDC;
} cdc_header_descriptor_t;

typedef struct __attribute__((packed))
{
    uint8_t bFunctionLength;
    uint8_t bDescriptorType;
    uint8_t bDescriptorSubtype;
    uint8_t bmCapabilities;
    uint8_t bDataInterface;
} cdc_call_mgmt_descriptor_t;

typedef struct __attribute__((packed))
{
    uint8_t bFunctionLength;
    uint8_t bDescriptorType;
    uint8_t bDescriptorSubtype;
    uint8_t bmCapabilities;
} cdc_acm_descriptor_t;

typedef struct __attribute__((packed))
{
    uint8_t bFunctionLength;
    uint8_t bDescriptorType;
    uint8_t bDescriptorSubtype;
    uint8_t bMasterInterface;
    uint8_t bSlaveInterface0;
} cdc_union_descriptor_t;

/* SET_LINE_CODING / GET_LINE_CODING payload (CDC 1.1, 6.2.13). */
typedef struct __attribute__((packed))
{
    uint32_t dwDTERate;
    uint8_t  bCharFormat;
    uint8_t  bParityType;
    uint8_t  bDataBits;
} cdc_line_coding_t;

_Static_assert(sizeof(cdc_line_coding_t) == 7, "cdc_line_coding_t must be 7 bytes");

#endif /* MAAT_USB_CDC_H */
