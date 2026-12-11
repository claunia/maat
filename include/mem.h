/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_MEM_H
#define MAAT_MEM_H

#include <stddef.h>

/*
 * Freestanding replacements for <string.h>'s memcpy/memset/memmove.
 * AGENTS.md: "no vendor libraries or RTOS; only freestanding C and the
 * toolchain's libgcc" -- a full C library (newlib) is exactly the kind
 * of vendor dependency that rules out, so Ma'at provides its own instead
 * of requiring arm-none-eabi-newlib to be installed. The compiler can
 * still emit calls to these names itself (struct assignment, array
 * initialisation) even under -ffreestanding, so they must exist with
 * the standard signatures regardless of whether any driver calls them
 * directly.
 */

void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int value, size_t n);
void *memmove(void *dst, const void *src, size_t n);

#endif /* MAAT_MEM_H */
