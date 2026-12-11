/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_TOOLS_USB_UTIL_H
#define MAAT_TOOLS_USB_UTIL_H

/* Small libusb helpers shared by the Ma'at host tools. Both SAM-BA and
 * Ma'at are CDC-ACM devices: one communications interface and one data
 * interface with a bulk OUT and a bulk IN endpoint. The tools talk to
 * the bulk endpoints directly, so they need no serial-port node. */

#include <libusb.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define USB_ID_SAMBA_VID 0x03EBu
#define USB_ID_SAMBA_PID 0x6124u
#define USB_BCD_SAMBA 0x0110u /* boot ROM; 0x0100 is the official firmware */
#define USB_ID_MAAT_VID 0xFEFAu
#define USB_ID_MAAT_PID 0x0001u

typedef struct
{
    libusb_device_handle *handle;
    uint16_t              bcd_device;
    uint8_t               ep_out;
    uint8_t               ep_in;
    int                   iface_comm; /* -1 if none */
    int                   iface_data;
} usb_cdc_t;

/* Finds the interface carrying one bulk OUT and one bulk IN endpoint. */
static inline bool usb_cdc_find_endpoints(libusb_device *dev, usb_cdc_t *cdc)
{
    struct libusb_config_descriptor *cfg;

    if(libusb_get_active_config_descriptor(dev, &cfg) != 0 && libusb_get_config_descriptor(dev, 0, &cfg) != 0)
        return false;

    cdc->iface_comm = -1;
    cdc->iface_data = -1;

    for(int i = 0; i < cfg->bNumInterfaces; i++)
    {
        const struct libusb_interface_descriptor *alt = &cfg->interface[i].altsetting[0];
        uint8_t                                   in = 0, out = 0;

        for(int e = 0; e < alt->bNumEndpoints; e++)
        {
            const struct libusb_endpoint_descriptor *ep = &alt->endpoint[e];

            if((ep->bmAttributes & 3) != LIBUSB_TRANSFER_TYPE_BULK) continue;

            if(ep->bEndpointAddress & 0x80)
                in = ep->bEndpointAddress;
            else
                out = ep->bEndpointAddress;
        }

        if(in && out && cdc->iface_data < 0)
        {
            cdc->iface_data = alt->bInterfaceNumber;
            cdc->ep_in      = in;
            cdc->ep_out     = out;
        }
        else if(alt->bInterfaceClass == 0x02 && cdc->iface_comm < 0)
            cdc->iface_comm = alt->bInterfaceNumber;
    }

    libusb_free_config_descriptor(cfg);

    return cdc->iface_data >= 0;
}

/* Tells whether a device with the given IDs is on the bus, without
 * opening it (so it works before the user has access rights). */
static inline bool usb_present(libusb_context *ctx, uint16_t vid, uint16_t pid)
{
    libusb_device **list;
    ssize_t         count = libusb_get_device_list(ctx, &list);
    bool            found = false;

    for(ssize_t i = 0; i < count && !found; i++)
    {
        struct libusb_device_descriptor desc;

        found = libusb_get_device_descriptor(list[i], &desc) == 0 && desc.idVendor == vid && desc.idProduct == pid;
    }

    libusb_free_device_list(list, 1);

    return found;
}

/* Opens the first device with the given IDs. Returns 0, or a negative
 * libusb error (LIBUSB_ERROR_NO_DEVICE if nothing matches). */
static inline int usb_cdc_open(libusb_context *ctx, uint16_t vid, uint16_t pid, usb_cdc_t *cdc)
{
    libusb_device **list;
    ssize_t         count = libusb_get_device_list(ctx, &list);
    int             ret   = LIBUSB_ERROR_NO_DEVICE;

    memset(cdc, 0, sizeof(*cdc));

    for(ssize_t i = 0; i < count; i++)
    {
        struct libusb_device_descriptor desc;

        if(libusb_get_device_descriptor(list[i], &desc) != 0) continue;
        if(desc.idVendor != vid || desc.idProduct != pid) continue;

        cdc->bcd_device = desc.bcdDevice;
        ret             = libusb_open(list[i], &cdc->handle);

        if(ret == 0 && !usb_cdc_find_endpoints(list[i], cdc))
        {
            libusb_close(cdc->handle);
            cdc->handle = NULL;
            ret         = LIBUSB_ERROR_NOT_FOUND;
        }

        break;
    }

    libusb_free_device_list(list, 1);

    return ret;
}

/* Takes the interfaces away from the kernel's cdc_acm driver (it gets
 * them back when the handle closes). */
static inline int usb_cdc_claim(usb_cdc_t *cdc)
{
    int ret;

    libusb_set_auto_detach_kernel_driver(cdc->handle, 1);

    if(cdc->iface_comm >= 0 && (ret = libusb_claim_interface(cdc->handle, cdc->iface_comm)) != 0) return ret;

    return libusb_claim_interface(cdc->handle, cdc->iface_data);
}

static inline void usb_cdc_close(usb_cdc_t *cdc)
{
    if(!cdc->handle) return;

    libusb_release_interface(cdc->handle, cdc->iface_data);
    if(cdc->iface_comm >= 0) libusb_release_interface(cdc->handle, cdc->iface_comm);
    libusb_close(cdc->handle);
    cdc->handle = NULL;
}

/* Writes all of data. Returns 0 or a negative libusb error. */
static inline int usb_cdc_write(usb_cdc_t *cdc, const uint8_t *data, int len, unsigned timeout_ms)
{
    while(len > 0)
    {
        int done = 0;
        int ret  = libusb_bulk_transfer(cdc->handle, cdc->ep_out, (uint8_t *)data, len, &done, timeout_ms);

        if(ret != 0) return ret;

        data += done;
        len -= done;
    }

    return 0;
}

/* Reads exactly len bytes. Returns 0 or a negative libusb error. A
 * 64-byte scratch packet keeps libusb from reporting overflow when the
 * device sends more than was asked for; the surplus is kept in `spill`
 * for the next call. */
typedef struct
{
    uint8_t data[4096];
    int     head;
    int     count;
} usb_spill_t;

static inline int usb_cdc_read(usb_cdc_t *cdc, usb_spill_t *spill, uint8_t *out, int len, unsigned timeout_ms)
{
    while(len > 0)
    {
        if(spill->count == 0)
        {
            int done = 0;
            int ret =
                libusb_bulk_transfer(cdc->handle, cdc->ep_in, spill->data, sizeof(spill->data), &done, timeout_ms);

            if(ret != 0) return ret;

            spill->head  = 0;
            spill->count = done;

            continue;
        }

        int take = spill->count < len ? spill->count : len;

        memcpy(out, spill->data + spill->head, take);
        spill->head += take;
        spill->count -= take;
        out += take;
        len -= take;
    }

    return 0;
}

#endif /* MAAT_TOOLS_USB_UTIL_H */
