/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "flux_encode.h"
#include "gw_protocol.h"

size_t flux_encode_n28(uint32_t n, uint8_t *out)
{
    out[0] = (uint8_t)(1u | (n << 1));
    out[1] = (uint8_t)(1u | (n >> 6));
    out[2] = (uint8_t)(1u | (n >> 13));
    out[3] = (uint8_t)(1u | (n >> 20));
    return 4;
}

size_t flux_encode_interval(uint32_t v, uint8_t *out)
{
    if(v == 0) v = 1;

    if(v <= 249u)
    {
        out[0] = (uint8_t)v;
        return 1;
    }

    if(v <= 1524u)
    {
        out[0] = (uint8_t)(250u + (v - 250u) / 255u);
        out[1] = (uint8_t)(1u + (v - 250u) % 255u);
        return 2;
    }

    out[0] = 0xFF;
    out[1] = FLUXOP_SPACE;
    flux_encode_n28(v - 249u, &out[2]);
    out[6] = 249;
    return 7;
}

size_t flux_encode_index(uint32_t t, uint8_t *out)
{
    out[0] = 0xFF;
    out[1] = FLUXOP_INDEX;
    flux_encode_n28(t, &out[2]);
    return 6;
}

size_t flux_encode_eos(uint8_t *out)
{
    out[0] = 0x00;
    return 1;
}


void flux_packed_init(flux_packed_t *p, uint32_t width, uint32_t base)
{
    p->acc     = 0;
    p->bits    = 0;
    p->width   = width;
    p->base    = base;
    p->escaped = false;
}

/* Appends one code and sends every byte it completes. */
static size_t packed_put(flux_packed_t *p, uint32_t code, uint8_t *out)
{
    size_t len = 0;

    p->acc |= code << p->bits;
    p->bits += p->width;

    while(p->bits >= 8)
    {
        out[len++] = (uint8_t)p->acc;
        p->acc >>= 8;
        p->bits -= 8;
    }

    return len;
}

size_t flux_packed_escape(flux_packed_t *p, uint8_t *out)
{
    size_t len;

    if(p->escaped) return 0;

    len = packed_put(p, (1u << p->width) - 1u, out);

    /* Padding: the rest of the byte is zero. */
    if(p->bits != 0) out[len++] = (uint8_t)p->acc;

    p->acc     = 0;
    p->bits    = 0;
    p->escaped = true;

    return len;
}

size_t flux_packed_interval(flux_packed_t *p, uint32_t v, uint8_t *out)
{
    size_t len;

    if(!p->escaped && v >= p->base && v - p->base < (1u << p->width) - 1u) return packed_put(p, v - p->base, out);

    len = flux_packed_escape(p, out);
    len += flux_encode_interval(v, out + len);
    p->escaped = false;

    return len;
}

size_t flux_packed_index(flux_packed_t *p, uint32_t t, uint8_t *out)
{
    size_t len = flux_packed_escape(p, out);

    return len + flux_encode_index(t, out + len);
}

size_t flux_packed_eos(flux_packed_t *p, uint8_t *out)
{
    size_t len = flux_packed_escape(p, out);

    return len + flux_encode_eos(out + len);
}
