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
    if(v == 0)
        v = 1;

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
