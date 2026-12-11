/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "flux_encode.h"
#include "gw_protocol.h"
#include "test_framework.h"

static void test_interval_single_byte_boundaries(void)
{
    uint8_t out[8];

    CHECK(flux_encode_interval(1, out) == 1);
    CHECK(out[0] == 1);

    CHECK(flux_encode_interval(249, out) == 1);
    CHECK(out[0] == 249);
}

static void test_interval_zero_clamps_to_one(void)
{
    uint8_t out[8];

    CHECK(flux_encode_interval(0, out) == 1);
    CHECK(out[0] == 1);
}

static void test_interval_two_byte_boundaries(void)
{
    uint8_t out[8];

    /* v = 250: first byte 250 + 0/255 = 250, second 1 + 0%255 = 1 */
    CHECK(flux_encode_interval(250, out) == 2);
    CHECK(out[0] == 250);
    CHECK(out[1] == 1);

    /* v = 1524: first byte 250 + (1274)/255 = 250+4=254, second 1+1274%255 = 1+254=255 */
    CHECK(flux_encode_interval(1524, out) == 2);
    CHECK(out[0] == 254);
    CHECK(out[1] == 255);
}

static void test_interval_space_form(void)
{
    uint8_t out[8];
    size_t  len;

    len = flux_encode_interval(1525, out);
    CHECK(len == 7);
    CHECK(out[0] == 0xFF);
    CHECK(out[1] == FLUXOP_SPACE);
    CHECK(out[6] == 249);

    /* Every N28 byte must be odd (so it's never 0x00). */
    CHECK((out[2] & 1u) == 1u);
    CHECK((out[3] & 1u) == 1u);
    CHECK((out[4] & 1u) == 1u);
    CHECK((out[5] & 1u) == 1u);
}

static void test_n28_never_zero_byte(void)
{
    uint32_t n;

    for(n = 0; n <= 0xFFu; n++)
    {
        uint8_t out[4];
        int     i;

        flux_encode_n28(n, out);
        for(i = 0; i < 4; i++)
        {
            CHECK(out[i] != 0x00);
            CHECK((out[i] & 1u) == 1u);
        }
    }

    {
        /* Largest 28-bit value. */
        uint8_t out[4];
        int     i;

        flux_encode_n28(0x0FFFFFFFu, out);
        for(i = 0; i < 4; i++) CHECK(out[i] != 0x00);
    }
}

static void test_index_opcode(void)
{
    uint8_t out[8];
    size_t  len = flux_encode_index(12345, out);

    CHECK(len == 6);
    CHECK(out[0] == 0xFF);
    CHECK(out[1] == FLUXOP_INDEX);
}

static void test_eos(void)
{
    uint8_t out[8] = {0xAA};
    size_t  len    = flux_encode_eos(out);

    CHECK(len == 1);
    CHECK(out[0] == 0x00);
}

int main(void)
{
    test_interval_single_byte_boundaries();
    test_interval_zero_clamps_to_one();
    test_interval_two_byte_boundaries();
    test_interval_space_form();
    test_n28_never_zero_byte();
    test_index_opcode();
    test_eos();

    return maat_test_failures;
}
