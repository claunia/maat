/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <string.h>

#include "flux_encode.h"
#include "gw_protocol.h"
#include "test_framework.h"

/*
 * A host-only mirror decoder, modelling the behaviour Greaseweazle's
 * usb.py (_decode_flux) applies to the stream docs/spec/05-flux-capture.md,
 * 5.3 describes, used only to round-trip this test and catch cursor-
 * tracking bugs that per-call encoder unit tests (test_flux_encode.c)
 * would miss -- in particular, that SPACE chunks accumulate into a
 * pending interval without completing it, and that an index pulse
 * emitted at a transition boundary (pending == 0) reports the right
 * absolute tick position. Indices emitted mid-gap (pending != 0) are a
 * documented edge case (05-flux-capture.md, 5.3) this test does not
 * exercise, since the spec's exact mid-gap cursor semantics are tied to
 * the official host decoder's behaviour, which clean-room rules forbid
 * reading (AGENTS.md).
 */

#define MAX_EVENTS 32

typedef struct
{
    uint32_t intervals[MAX_EVENTS];
    uint32_t num_intervals;
    uint32_t index_positions[MAX_EVENTS];
    uint32_t num_indices;
} decoded_stream_t;

static uint32_t decode_n28(const uint8_t *p)
{
    return ((uint32_t)(p[0] >> 1) & 0x7Fu) | (((uint32_t)(p[1] >> 1) & 0x7Fu) << 7) |
           (((uint32_t)(p[2] >> 1) & 0x7Fu) << 14) | (((uint32_t)(p[3] >> 1) & 0x7Fu) << 21);
}

static void decode_stream(const uint8_t *buf, size_t len, decoded_stream_t *out)
{
    uint32_t pending = 0;
    uint32_t cursor  = 0;
    size_t   i       = 0;

    out->num_intervals = 0;
    out->num_indices   = 0;

    while(i < len)
    {
        uint8_t b = buf[i];

        if(b == 0x00) break; /* end of stream */

        if(b == 0xFF)
        {
            uint8_t  opcode = buf[i + 1];
            uint32_t n      = decode_n28(&buf[i + 2]);

            if(opcode == FLUXOP_SPACE)
            {
                /* N28 carries (v - 249); the trailing literal 249 byte
                 * (a normal 1-byte interval value) supplies the rest, so
                 * only add n here -- adding n+249 would double-count the
                 * 249 the literal byte is about to add itself. */
                pending += n;
                i += 6; /* 0xFF, opcode, 4 N28 bytes -- the trailing literal 249 byte follows separately */
            }
            else /* FLUXOP_INDEX */
            {
                out->index_positions[out->num_indices++] = cursor + n;
                i += 6;
            }
            continue;
        }

        if(b <= 249u)
        {
            pending += b;
            i += 1;
        }
        else
        {
            uint32_t v = 250u + 255u * (uint32_t)(b - 250u) + (uint32_t)(buf[i + 1] - 1u);
            pending += v;
            i += 2;
        }

        out->intervals[out->num_intervals++] = pending;
        cursor += pending;
        pending = 0;
    }
}

static void test_simple_intervals_roundtrip(void)
{
    const uint32_t   values[] = {1, 24, 249, 250, 1524, 1525, 3000, 100000};
    uint8_t          stream[256];
    size_t           len = 0;
    size_t           i;
    decoded_stream_t decoded;

    for(i = 0; i < sizeof(values) / sizeof(values[0]); i++) len += flux_encode_interval(values[i], &stream[len]);
    len += flux_encode_eos(&stream[len]);

    decode_stream(stream, len, &decoded);

    CHECK(decoded.num_intervals == sizeof(values) / sizeof(values[0]));
    for(i = 0; i < decoded.num_intervals && i < sizeof(values) / sizeof(values[0]); i++)
        CHECK(decoded.intervals[i] == values[i]);
}

static void test_index_at_transition_boundary(void)
{
    uint8_t          stream[256];
    size_t           len = 0;
    decoded_stream_t decoded;

    /* Two transitions, then an index (pending == 0, i.e. right at a
     * transition boundary), then one more transition. */
    len += flux_encode_interval(100, &stream[len]);
    len += flux_encode_interval(200, &stream[len]);
    len += flux_encode_index(50, &stream[len]);
    len += flux_encode_interval(300, &stream[len]);
    len += flux_encode_eos(&stream[len]);

    decode_stream(stream, len, &decoded);

    CHECK(decoded.num_intervals == 3);
    CHECK(decoded.intervals[0] == 100);
    CHECK(decoded.intervals[1] == 200);
    CHECK(decoded.intervals[2] == 300);

    CHECK(decoded.num_indices == 1);
    CHECK(decoded.index_positions[0] == 100u + 200u + 50u);
}

static void test_eos_terminates_stream(void)
{
    uint8_t          stream[16];
    size_t           len = 0;
    decoded_stream_t decoded;

    len += flux_encode_interval(10, &stream[len]);
    len += flux_encode_eos(&stream[len]);
    /* Anything after EOS must be ignored by the decoder. */
    stream[len++] = 42;

    decode_stream(stream, len, &decoded);

    CHECK(decoded.num_intervals == 1);
    CHECK(decoded.intervals[0] == 10);
}

int main(void)
{
    test_simple_intervals_roundtrip();
    test_index_at_transition_boundary();
    test_eos_terminates_stream();

    return maat_test_failures;
}
