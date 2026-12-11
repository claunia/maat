/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "image_header.h"

/* Linked at the very start of the image (ld/maat.ld, .header section);
 * this is the one place that address is named, so nothing else in the
 * firmware contains a magic address for it. */
extern const maat_image_header_t __header_start__;

const maat_image_header_t *image_header_get(void)
{
    return &__header_start__;
}
