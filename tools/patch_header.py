#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Patches the image_size and crc32 fields of a Ma'at image's header
(docs/spec/02-boot-and-memory.md, 2.6) after the build. Run as a CMake
POST_BUILD step; see /CMakeLists.txt.

Header layout (0x40 bytes, little-endian):
  0x00 branch_to_entry (4)   0x04 magic "MAAT" (4)
  0x08 header_version (2)    0x0A header_size (2)
  0x0C fw_major (1)          0x0D fw_minor (1)   0x0E reserved (2)
  0x10 serial[32]
  0x30 image_size (4)        0x34 crc32 (4)      0x38 reserved[8]
"""
import binascii
import sys

HEADER_SIZE = 0x40
MAGIC = b"MAAT"
IMAGE_SIZE_OFFSET = 0x30
CRC32_OFFSET = 0x34


def main():
    if len(sys.argv) != 2:
        print("usage: patch_header.py <image.bin>", file=sys.stderr)
        return 1

    path = sys.argv[1]
    with open(path, "rb") as f:
        image = bytearray(f.read())

    if len(image) < HEADER_SIZE:
        print(f"warning: {path} is smaller than the Ma'at header (0x40 bytes), not patching", file=sys.stderr)
        return 0

    if image[0x04:0x08] != MAGIC:
        print(f"warning: {path} has no MAAT magic at offset 0x04, not patching", file=sys.stderr)
        return 0

    image[IMAGE_SIZE_OFFSET:IMAGE_SIZE_OFFSET + 4] = len(image).to_bytes(4, "little")
    image[CRC32_OFFSET:CRC32_OFFSET + 4] = (0).to_bytes(4, "little")

    crc = binascii.crc32(image) & 0xFFFFFFFF
    image[CRC32_OFFSET:CRC32_OFFSET + 4] = crc.to_bytes(4, "little")

    with open(path, "wb") as f:
        f.write(image)

    print(f"patched {path}: image_size={len(image)} crc32=0x{crc:08x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
