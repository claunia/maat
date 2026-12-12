/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <string.h>

#include "flux_encode.h"
#include "gw_protocol.h"
#include "test_framework.h"

/*
 * The packed flux encoding (docs/spec/05-flux-capture.md, 5.6): the
 * reference encoder in src/flux/flux_encode.c against the spec's worked
 * example (5.6.8) and a decoder written from the spec's pseudocode
 * (5.6.7), over random streams of every width.
 */

#define MAX_EVENTS 4096

typedef struct
{
    uint32_t kind[MAX_EVENTS]; /* 'F' flux interval, 'I' index pulse */
    uint32_t value[MAX_EVENTS];
    uint32_t count;
} events_t;

static void event_add(events_t *e, uint32_t kind, uint32_t value)
{
    e->kind[e->count]  = kind;
    e->value[e->count] = value;
    e->count++;
}

static uint32_t decode_n28(const uint8_t *p)
{
    return ((uint32_t)(p[0] >> 1) & 0x7Fu) | (((uint32_t)(p[1] >> 1) & 0x7Fu) << 7) |
           (((uint32_t)(p[2] >> 1) & 0x7Fu) << 14) | (((uint32_t)(p[3] >> 1) & 0x7Fu) << 21);
}

/* Returns 0 at the end of stream, -1 on a protocol error (non-zero
 * padding, or the stream running out). Intervals are reported as sent:
 * SPACE ticks add to the interval that follows them. */
static int decode_packed(const uint8_t *buf, size_t len, uint32_t w, uint32_t base, events_t *out)
{
    const uint32_t esc = (1u << w) - 1u;
    uint32_t       acc = 0;
    uint32_t       n   = 0;
    size_t         i   = 0;
    uint32_t       c;

    out->count = 0;

    for(;;)
    {
        while(n < w)
        {
            if(i >= len) return -1;

            acc |= (uint32_t)buf[i++] << n;
            n += 8;
        }

        c = acc & esc;
        acc >>= w;
        n -= w;

        if(c != esc)
        {
            event_add(out, 'F', base + c);

            continue;
        }

        if(acc != 0) return -1; /* padding must be zero */

        acc = 0;
        n   = 0;

        for(uint32_t pending = 0;;)
        {
            uint8_t b;

            if(i >= len) return -1;

            b = buf[i++];

            if(b == 0x00) return 0;

            if(b == 0xFF)
            {
                uint8_t op;

                if(i + 5 > len) return -1;

                op = buf[i];

                if(op == FLUXOP_INDEX)
                    event_add(out, 'I', decode_n28(&buf[i + 1]));
                else if(op == FLUXOP_SPACE)
                    pending += decode_n28(&buf[i + 1]);
                else
                    return -1;

                i += 5;

                continue;
            }

            if(b < 250)
                event_add(out, 'F', pending + b);
            else
            {
                if(i >= len) return -1;

                event_add(out, 'F', pending + 250u + (uint32_t)(b - 250u) * 255u + buf[i++] - 1u);
            }

            break;
        }
    }
}

static void test_worked_example(void)
{
    static const uint8_t expected[] = {0x04, 0xF2, 0x0F, 0xFF, 0x01, 0x15, 0x01, 0x01, 0x01, 0x1E, 0x1F, 0x11,
                                       0x1F, 0xFF, 0x02, 0xAF, 0x1B, 0x01, 0x01, 0xF9, 0xE5, 0x03, 0x00};
    uint8_t              out[64];
    size_t               len = 0;
    flux_packed_t        p;

    flux_packed_init(&p, 5, 20);
    len += flux_packed_interval(&p, 24, out + len);
    len += flux_packed_interval(&p, 36, out + len);
    len += flux_packed_interval(&p, 48, out + len);
    len += flux_packed_index(&p, 10, out + len);
    len += flux_packed_interval(&p, 30, out + len);
    len += flux_packed_interval(&p, 17, out + len);
    len += flux_packed_interval(&p, 2000, out + len);
    len += flux_packed_interval(&p, 25, out + len);
    len += flux_packed_eos(&p, out + len);

    CHECK(len == sizeof(expected));
    CHECK(memcmp(out, expected, sizeof(expected)) == 0);
}

static void test_escape_on_byte_boundary_has_no_padding(void)
{
    uint8_t       out[16];
    size_t        len = 0;
    flux_packed_t p;

    /* w = 4: two codes fill a byte, so code + ESC ends on a boundary. */
    flux_packed_init(&p, 4, 10);
    len += flux_packed_interval(&p, 13, out + len);
    len += flux_packed_eos(&p, out + len);

    CHECK(len == 2);
    CHECK(out[0] == 0xF3);
    CHECK(out[1] == 0x00);
}

static void test_several_index_pulses_share_one_escape(void)
{
    uint8_t       out[64];
    size_t        len = 0;
    flux_packed_t p;
    events_t      e;

    flux_packed_init(&p, 5, 20);
    len += flux_packed_interval(&p, 24, out + len);
    len += flux_packed_index(&p, 3, out + len);
    len += flux_packed_index(&p, 7, out + len);
    len += flux_packed_interval(&p, 24, out + len);
    len += flux_packed_eos(&p, out + len);

    /* code, ESC + padding (2 bytes), two INDEX (12), 24 in byte form,
     * ESC + padding, 0x00. */
    CHECK(len == 2 + 12 + 1 + 1 + 1);
    CHECK(decode_packed(out, len, 5, 20, &e) == 0);
    CHECK(e.count == 4);
    CHECK(e.kind[1] == 'I' && e.value[1] == 3);
    CHECK(e.kind[2] == 'I' && e.value[2] == 7);
    CHECK(e.kind[3] == 'F' && e.value[3] == 24);
}

static void test_nonzero_padding_is_rejected(void)
{
    /* w = 5, ESC in bits 0-4, then a stray bit in the padding. */
    static const uint8_t bad[] = {0x3F, 0x00};
    events_t             e;

    CHECK(decode_packed(bad, sizeof(bad), 5, 20, &e) == -1);
}

static uint32_t rng_state = 0x12345678u;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;

    return rng_state;
}

static uint32_t random_interval(uint32_t base, uint32_t w)
{
    uint32_t r = rng() % 100;

    if(r < 80) return base + rng() % ((1u << w) - 1u);   /* in range */
    if(r < 85) return base + (1u << w) - 1u + rng() % 4; /* just above */
    if(r < 88) return base > 3 ? base - 1 - rng() % 3 : 1;
    if(r < 92) return 1 + rng() % 249;
    if(r < 94) return 1524 + rng() % 2;
    if(r < 96) return 250 + rng() % 1275;
    if(r < 98) return 1525 + rng() % 100000;

    return 0x08000000u + rng() % 1000000u; /* longer than one SPACE */
}

static void test_random_round_trips(void)
{
    static uint8_t  stream[MAX_EVENTS * FLUX_PACKED_MAX_BYTES + 16];
    static events_t sent, got;

    for(int round = 0; round < 3000; round++)
    {
        uint32_t      w    = FLUX_PACKED_WIDTH_MIN + (uint32_t)round % 3u;
        uint32_t      base = 1 + rng() % FLUX_PACKED_BASE_MAX;
        uint32_t      n    = 1 + rng() % 600;
        size_t        len  = 0;
        flux_packed_t p;
        int           ok;

        flux_packed_init(&p, w, base);
        sent.count = 0;

        for(uint32_t k = 0; k < n; k++)
        {
            if(rng() % 50 == 0)
            {
                uint32_t pulses = 1 + rng() % 3;

                for(uint32_t q = 0; q < pulses; q++)
                {
                    uint32_t t = rng() % 5000;

                    event_add(&sent, 'I', t);
                    len += flux_packed_index(&p, t, stream + len);
                }
            }

            uint32_t v = random_interval(base, w);

            event_add(&sent, 'F', v);
            len += flux_packed_interval(&p, v, stream + len);
        }

        if(rng() % 4 == 0)
        {
            event_add(&sent, 'I', 42);
            len += flux_packed_index(&p, 42, stream + len);
        }

        len += flux_packed_eos(&p, stream + len);

        ok = decode_packed(stream, len, w, base, &got) == 0 && got.count == sent.count &&
             memcmp(got.kind, sent.kind, sent.count * sizeof(sent.kind[0])) == 0 &&
             memcmp(got.value, sent.value, sent.count * sizeof(sent.value[0])) == 0;
        CHECK(ok);

        if(!ok)
        {
            fprintf(stderr, "round %d: w=%u base=%u\n", round, w, base);

            return;
        }
    }
}

int main(void)
{
    test_worked_example();
    test_escape_on_byte_boundary_has_no_padding();
    test_several_index_pulses_share_one_escape();
    test_nonzero_padding_is_rejected();
    test_random_round_trips();

    return maat_test_failures;
}
