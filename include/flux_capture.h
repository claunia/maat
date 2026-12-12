/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLUX_CAPTURE_H
#define MAAT_FLUX_CAPTURE_H

#include <stdint.h>

/* Flux capture and streaming (docs/spec/05-flux-capture.md). */

typedef struct
{
    uint32_t ticks;      /* stop after this many sample ticks; 0 = no limit */
    uint16_t max_index;  /* stop after this many index pulses; 0 = no limit */
    uint32_t linger;     /* ticks to keep reading after the last index pulse */
    uint16_t index_mask; /* us during which further index edges are ignored; 0 = off */
} flux_read_args_t;

void flux_capture_init(void);

/* Captures and streams flux on bulk IN until a stop condition, then
 * sends the end-of-stream byte. Returns the status GET_FLUX_STATUS
 * reports. If the host aborts, no end-of-stream is sent. */
uint8_t flux_capture_read(const flux_read_args_t *args);

/* Captures the interrupt came too late for during the last read: two
 * transitions were then reported as one interval of their summed
 * length. Such a read stops and ends with ACK_FLUX_OVERFLOW; this count
 * tells it apart from a full buffer, where it is 0. */
uint32_t flux_capture_overruns(void);

/* The stream encoding of the next READ_FLUX (04-protocol.md, 4.8):
 * width 0 is Greaseweazle's, 4-6 the packed encoding with that code width
 * and base. flux_capture_set_encoding() doesn't check its arguments. */
void flux_capture_set_encoding(uint32_t width, uint32_t base);
void flux_capture_get_encoding(uint32_t *width, uint32_t *base);

/* Back to Greaseweazle's encoding: start-up, USB reset, RESET and
 * BAUD_CLEAR_COMMS (4.8.2). */
void flux_capture_reset_encoding(void);

/* Byte accounting for the bandwidth statistics (gw_dispatch.c). */
void gw_dispatch_bw_account(uint32_t bytes);

#endif /* MAAT_FLUX_CAPTURE_H */
