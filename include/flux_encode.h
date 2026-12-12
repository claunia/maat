/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLUX_ENCODE_H
#define MAAT_FLUX_ENCODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Flux stream byte encoding (docs/spec/05-flux-capture.md, 5.3), matching
 * Greaseweazle's host decoder (usb.py, _decode_flux). Pure functions, no
 * hardware dependency: exercised directly by tests/test_flux_encode.c
 * and tests/test_flux_decode_roundtrip.c with the native compiler.
 *
 * The capture interrupt (src/flux/flux_fiq.S) encodes flux intervals
 * itself, in assembly; this file is the reference model for that code,
 * and the firmware uses flux_encode_n28() for index pulses, which the
 * read loop writes into the stream.
 *
 * Every function writes to out and returns the number of bytes written.
 * out must have room for the worst case: 7 bytes (flux_encode_interval,
 * SPACE form) or 6 bytes (flux_encode_index).
 */

/* v = ticks since the previous transition (or since the start of the
 * read, for the first one). v == 0 is clamped to 1: a hardware capture
 * can't measure a zero-tick interval, but if one is ever seen, the spec
 * requires encoding it as 1 rather than producing an invalid stream. */
size_t flux_encode_interval(uint32_t v, uint8_t *out);

/* t = ticks from the sample cursor (end of the last emitted flux
 * interval) to the index edge. Does not move the cursor. */
size_t flux_encode_index(uint32_t t, uint8_t *out);

/* The 28-bit N28 form: four bytes, each of the form 1 | (partial), so
 * every byte is odd and can never be 0x00 (required so it's
 * distinguishable from the end-of-stream byte). */
size_t flux_encode_n28(uint32_t n, uint8_t *out);

/* The single end-of-stream byte, 0x00. */
size_t flux_encode_eos(uint8_t *out);

/*
 * Packed flux encoding, a Ma'at extension (docs/spec/05-flux-capture.md,
 * 5.6). Codes of `width` bits, packed least significant bit first: code c
 * is an interval of base + c ticks, and the all-ones code (ESC) switches
 * to the byte form above for one item, after zero padding to the next
 * byte boundary. Index pulses and the end of the stream always go through
 * an escape.
 *
 * The capture interrupt packs in assembly; this is the reference model,
 * and the firmware uses it to finish a packed stream (the accumulator the
 * interrupt leaves, then ESC, padding, index pulses and 0x00).
 *
 * Every function writes whole bytes only to out and returns how many:
 * at most FLUX_PACKED_MAX_BYTES.
 */

#define FLUX_PACKED_WIDTH_MIN 4u
#define FLUX_PACKED_WIDTH_MAX 6u
#define FLUX_PACKED_BASE_MAX 1023u

/* Two bytes for a code and its padding, then the 7-byte SPACE form. */
#define FLUX_PACKED_MAX_BYTES 9u

typedef struct
{
    uint32_t acc;     /* bits not yet sent, the earliest in bit 0 */
    uint32_t bits;    /* how many: 0-7 between calls */
    uint32_t width;   /* code width w */
    uint32_t base;    /* interval of code 0, in ticks */
    bool     escaped; /* an ESC is open: the next item is in byte form */
} flux_packed_t;

void flux_packed_init(flux_packed_t *p, uint32_t width, uint32_t base);

/* A flux interval: a code if it is in range and no escape is open,
 * otherwise in byte form (after ESC and padding, unless one is open).
 * Closes any open escape. */
size_t flux_packed_interval(flux_packed_t *p, uint32_t v, uint8_t *out);

/* Opens an escape if none is open: ESC, then padding. Index pulses and
 * SPACE opcodes may follow in byte form; the next interval closes it. */
size_t flux_packed_escape(flux_packed_t *p, uint8_t *out);

/* An index pulse t ticks after the sample cursor, inside an escape. */
size_t flux_packed_index(flux_packed_t *p, uint32_t t, uint8_t *out);

/* The end of the stream: ESC and padding unless an escape is open, then
 * 0x00. */
size_t flux_packed_eos(flux_packed_t *p, uint8_t *out);

#endif /* MAAT_FLUX_ENCODE_H */
