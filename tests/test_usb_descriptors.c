/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <ctype.h>
#include <stdbool.h>
#include <string.h>

#include "image_header.h"
#include "test_framework.h"
#include "usb_descriptors.h"

/* Host-side stub: usb_descriptors.c reads the serial number through this
 * accessor; on target it is linked at the image's .header section
 * (src/startup/image_header.c), but these tests only exercise the
 * descriptor *layout*, not the serial string's content. */
const maat_image_header_t *image_header_get(void)
{
    static const maat_image_header_t stub;
    return &stub;
}

static int contains_ci(const char *haystack, const char *needle)
{
    size_t hl = strlen(haystack);
    size_t nl = strlen(needle);
    size_t i;

    if(nl > hl)
        return 0;

    for(i = 0; i + nl <= hl; i++)
    {
        size_t j;
        for(j = 0; j < nl; j++)
            if(tolower((unsigned char)haystack[i + j]) != tolower((unsigned char)needle[j]))
                break;
        if(j == nl)
            return 1;
    }
    return 0;
}

static char *utf16le_descriptor_to_ascii(const uint8_t *desc, char *out, size_t out_capacity)
{
    uint8_t len = desc[0];
    uint8_t num_chars = (uint8_t)((len - 2) / 2);
    uint8_t i;

    for(i = 0; i < num_chars && i + 1 < out_capacity; i++)
        out[i] = (char)desc[2 + 2 * i];
    out[i < out_capacity ? i : out_capacity - 1] = '\0';

    return out;
}

static void test_config_descriptor_total_length_matches_struct(void)
{
    CHECK(usb_full_config_descriptor.config.wTotalLength == sizeof(usb_full_config_descriptor_t));
    CHECK(usb_full_config_descriptor.config.bNumInterfaces == 2);
}

static void test_identity_not_sam_ba_or_greaseweazle(void)
{
    /* 03EB:6124 is Atmel SAM-BA; 1209:4D69 is Greaseweazle's own
     * (01-hardware.md / AGENTS.md hardware rules). */
    bool is_samba = usb_device_descriptor.idVendor == 0x03EBu && usb_device_descriptor.idProduct == 0x6124u;
    bool is_greaseweazle = usb_device_descriptor.idVendor == 0x1209u && usb_device_descriptor.idProduct == 0x4D69u;

    CHECK(!is_samba);
    CHECK(!is_greaseweazle);
    CHECK(usb_device_descriptor.bNumConfigurations == 1);
}

static void test_product_string_contains_gw_compat(void)
{
    uint8_t buf[64];
    char ascii[64];
    uint8_t len = usb_build_string_descriptor(USB_STRING_IDX_PRODUCT, buf, sizeof(buf));

    CHECK(len > 0);
    utf16le_descriptor_to_ascii(buf, ascii, sizeof(ascii));
    CHECK(contains_ci(ascii, "gw-compat"));
}

static void test_no_string_mentions_official_firmware(void)
{
    uint8_t indices[] = {USB_STRING_IDX_MANUFACTURER, USB_STRING_IDX_PRODUCT, USB_STRING_IDX_SERIAL};
    size_t i;

    for(i = 0; i < sizeof(indices); i++)
    {
        uint8_t buf[64];
        char ascii[64];
        uint8_t len = usb_build_string_descriptor(indices[i], buf, sizeof(buf));

        CHECK(len > 0);
        utf16le_descriptor_to_ascii(buf, ascii, sizeof(ascii));
        CHECK(!contains_ci(ascii, "kryoflux"));
        CHECK(!contains_ci(ascii, "softpres"));
    }
}

static void test_lang_id_descriptor(void)
{
    uint8_t buf[8];
    uint8_t len = usb_build_string_descriptor(USB_STRING_IDX_LANG, buf, sizeof(buf));

    CHECK(len == 4);
    CHECK(buf[1] == USB_DESC_TYPE_STRING);
}

int main(void)
{
    test_config_descriptor_total_length_matches_struct();
    test_identity_not_sam_ba_or_greaseweazle();
    test_product_string_contains_gw_compat();
    test_no_string_mentions_official_firmware();
    test_lang_id_descriptor();

    return maat_test_failures;
}
