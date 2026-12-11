/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLUX_FIQ_H
#define MAAT_FLUX_FIQ_H

/*
 * Interface between the capture interrupt (src/flux/flux_fiq.S) and the
 * read loop (src/flux/flux_capture.c). The offsets are those of
 * flux_fiq_state_t, for the assembly side; flux_capture.c checks them.
 */

#define FLUX_STATE_INDEX_COUNT 0   /* index pulses recorded */
#define FLUX_STATE_OVERRUNS 4      /* captures the handler came too late for */
#define FLUX_STATE_RING_FULL 8     /* non-zero: the ring filled up, capture stopped */
#define FLUX_STATE_INDEX_MASK 12   /* non-zero: mask the index input after each pulse */
#define FLUX_STATE_INDEX_MASKED 16 /* non-zero: the handler masked the index input */
#define FLUX_STATE_SAVE_R0 20
#define FLUX_STATE_SAVE_R1 24
#define FLUX_STATE_SAVE_SR 28
#define FLUX_STATE_INDEX_TAKEN 32 /* index pulses the read loop has put in the stream */
#define FLUX_STATE_INDEX_QUEUE 36 /* index pulses waiting for the read loop */

/* Index pulses the handler can record ahead of the read loop. The loop
 * takes them within microseconds; this only has to cover hard-sectored
 * disks, which give a few tens of pulses per revolution. */
#define FLUX_INDEX_QUEUE_LEN 8 /* power of two */

/* Longest cursor advance in one FLUXOP_SPACE; far below the 28-bit limit. */
#define FLUX_SPACE_CHUNK 0x08000000

#ifndef __ASSEMBLER__

#include <stdint.h>

typedef struct
{
    volatile uint32_t index_count;
    volatile uint32_t overruns;
    volatile uint32_t ring_full;
    volatile uint32_t index_mask;
    volatile uint32_t index_masked;
    uint32_t          save_r0;
    uint32_t          save_r1;
    uint32_t          save_sr;
    volatile uint32_t index_taken;

    /* One index pulse: where it goes in the stream, and its time in
     * ticks after the sample cursor at that point. */
    struct
    {
        uint8_t *volatile position;
        volatile uint32_t ticks;
    } index_queue[FLUX_INDEX_QUEUE_LEN];
} flux_fiq_state_t;

extern flux_fiq_state_t flux_fiq_state;

/* Loads the handler's registers: an empty ring starting at `start`, and
 * a sample cursor at timer count 0. Call with the capture interrupts
 * disabled. */
void flux_fiq_setup(uint8_t *start);

/* The handler's write pointer. */
uint8_t *flux_fiq_head(void);

/* Tells the handler how far the read loop has got: it stops capturing
 * rather than write past this point. */
void flux_fiq_set_tail(uint8_t *tail);

#endif /* __ASSEMBLER__ */

#endif /* MAAT_FLUX_FIQ_H */
