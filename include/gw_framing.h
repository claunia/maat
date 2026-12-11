/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_GW_FRAMING_H
#define MAAT_GW_FRAMING_H

#include <stdint.h>

/*
 * Greaseweazle command/response framing (docs/spec/04-protocol.md, 4.1):
 *   host -> device: cmd(u8), len(u8, total length including these 2
 *                    bytes), args...
 *   device -> host: cmd(u8, echoed), ack(u8), then command-specific data.
 *
 * Pure functions, no hardware dependency: exercised directly by
 * tests/test_gw_framing.c with the native compiler.
 */

#define GW_FRAME_MAX_ARGS 62u /* 64-byte USB packet minus cmd/len */

typedef struct
{
    uint8_t cmd;
    uint8_t len;
    uint8_t args[GW_FRAME_MAX_ARGS];
} gw_frame_t;

typedef enum
{
    GW_PARSE_INCOMPLETE,  /* not enough bytes yet; call again once more have arrived */
    GW_PARSE_OK,          /* a full, well-formed frame; cmd is 0..GW_MAX_CMD */
    GW_PARSE_BAD_COMMAND, /* cmd > GW_MAX_CMD, or len < 2 (malformed) */
} gw_parse_result_t;

/*
 * Attempts to parse one frame from buf[0..available). On INCOMPLETE,
 * *consumed is 0 (and the caller should feed more bytes before
 * retrying). On OK or BAD_COMMAND, *consumed is how many bytes made up
 * this frame (so the caller can drop them from its input buffer) -- the
 * exception is a malformed length (len < 2), which cannot be used to
 * determine a frame boundary: *consumed is 1, so the caller resyncs one
 * byte at a time (04-protocol.md relies on BAUD_CLEAR_COMMS for the host
 * to force a resync; this is Maat's side of not locking up for a
 * len-less-than-2 byte that was never reset through that channel).
 */
gw_parse_result_t gw_framing_parse(const uint8_t *buf, uint32_t available, gw_frame_t *out, uint32_t *consumed);

/* Builds a device->host response frame into out (capacity >= 2 +
 * data_len). Returns the total length written. */
uint32_t gw_framing_build_response(uint8_t cmd, uint8_t ack, const uint8_t *data, uint8_t data_len, uint8_t *out);

#endif /* MAAT_GW_FRAMING_H */
