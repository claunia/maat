/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLUX_ENCODE_H
#define MAAT_FLUX_ENCODE_H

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

#endif /* MAAT_FLUX_ENCODE_H */
