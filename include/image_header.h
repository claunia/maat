/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_IMAGE_HEADER_H
#define MAAT_IMAGE_HEADER_H

#include <stdint.h>

/* The 0x40-byte image header, docs/spec/02-boot-and-memory.md, 2.6. All
 * fields are little-endian; the AT91SAM7S256 is natively little-endian so
 * no byte-swapping is needed on-target. tools/patch_header.py writes the
 * image_size and crc32 fields after the build; Ma'at itself only reads
 * fw_major/fw_minor and serial. */

typedef struct __attribute__((packed))
{
    uint32_t branch_to_entry; /* 0x00 ARM branch instruction, emitted by src/startup/startup.S */
    uint8_t  magic[4];        /* 0x04 "MAAT" */
    uint16_t header_version;  /* 0x08 */
    uint16_t header_size;     /* 0x0A */
    uint8_t  fw_major;        /* 0x0C */
    uint8_t  fw_minor;        /* 0x0D */
    uint16_t reserved0;       /* 0x0E */
    char     serial[32];      /* 0x10 ASCII, NUL-padded; all zeros = unset */
    uint32_t image_size;      /* 0x30 filled at build time */
    uint32_t crc32;           /* 0x34 IEEE 802.3 CRC-32, image_size and crc32 fields zeroed; filled at build time */
    uint8_t  reserved1[8];    /* 0x38 */
} maat_image_header_t;

_Static_assert(sizeof(maat_image_header_t) == 0x40, "maat_image_header_t must be exactly 0x40 bytes");

#define MAAT_HEADER_MAGIC "MAAT"
#define MAAT_HEADER_VERSION 1u

#define MAAT_FW_VERSION_MAJOR 1u
#define MAAT_FW_VERSION_MINOR 0u

/* On-target (src/startup/image_header.c), this is linked at the very
 * start of the image (ld/maat.ld, .header section) and read through this
 * accessor rather than a raw address, so no other file contains the
 * magic address. Host-side tests that link code depending on this
 * (tests/test_usb_descriptors.c) provide their own stub definition. */
const maat_image_header_t *image_header_get(void);

#endif /* MAAT_IMAGE_HEADER_H */
