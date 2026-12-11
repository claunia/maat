/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdint.h>

#include "mem.h"

void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;

    for(i = 0; i < n; i++)
        d[i] = s[i];

    return dst;
}

void *memset(void *dst, int value, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    size_t i;

    for(i = 0; i < n; i++)
        d[i] = (uint8_t)value;

    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;

    if(d == s || n == 0)
        return dst;

    if(d < s)
    {
        for(i = 0; i < n; i++)
            d[i] = s[i];
    }
    else
    {
        for(i = n; i > 0; i--)
            d[i - 1] = s[i - 1];
    }

    return dst;
}
