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
#define FLUX_STATE_OFFSET 100     /* packed encoding: ticks to add to the next interval */
#define FLUX_STATE_TAIL 104       /* packed encoding: the read loop's position in the buffer */
#define FLUX_STATE_SAVE_LR 108

/* Index pulses the handler can record ahead of the read loop. The loop
 * takes them within microseconds; this only has to cover hard-sectored
 * disks, which give a few tens of pulses per revolution. */
#define FLUX_INDEX_QUEUE_LEN 8 /* power of two */

/* Standard encoding: the handler stops this many bytes before the read
 * loop's position, and completes the item it is writing (at most 32
 * SPACE opcodes and an interval: 199 bytes). */
#define FLUX_STOP_SLACK 256

/* Longest cursor advance in one FLUXOP_SPACE; far below the 28-bit limit. */
#define FLUX_SPACE_CHUNK 0x08000000

/* Packed encoding (docs/spec/05-flux-capture.md, 5.6): the handler's
 * control register, r11. Bits 0-7 count the bits waiting in r10, 8-14
 * hold the code width, 15-24 the base; bit 31 sends the next capture down
 * the slow path. */
#define FLUX_PACKED_CONTROL(width, base) (((uint32_t)(base) << 15) | ((uint32_t)(width) << 8))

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

    /* Packed encoding only. */
    volatile int32_t offset;
    uint8_t *volatile tail;
    uint32_t save_lr;
} flux_fiq_state_t;

extern flux_fiq_state_t flux_fiq_state;

/* Loads the handler's registers: an empty ring starting at `start`, and
 * a sample cursor at timer count 0. Call with the capture interrupts
 * disabled. */
void flux_fiq_setup(uint8_t *start);

/* The same for the packed encoding: `control` from FLUX_PACKED_CONTROL.
 * Use one of the _fiq_packed_N handlers, for code width N. */
void flux_fiq_setup_packed(uint8_t *start, uint32_t control);

void _fiq_handler(void);
void _fiq_packed_4(void);
void _fiq_packed_5(void);
void _fiq_packed_6(void);

/* Packed encoding, with the capture stopped: the bits not yet written
 * to the buffer, the earliest in bit 0, and how many there are. */
uint32_t flux_fiq_packed_bits(uint32_t *count);

/* The handler's write pointer. */
uint8_t *flux_fiq_head(void);

/* Tells the handler how far the read loop has got: it stops capturing
 * FLUX_STOP_SLACK bytes before this point. Standard encoding only: the
 * packed handlers read flux_fiq_state.tail. */
void flux_fiq_set_tail(uint8_t *tail);

/* The stop point flux_fiq_set_tail() gives the standard handler. */
static inline uint8_t *flux_fiq_stop_point(uint8_t *tail, uint8_t *buffer, uint32_t size)
{ return buffer + ((uint32_t)(tail - buffer - FLUX_STOP_SLACK) & (size - 1u)); }

#endif /* __ASSEMBLER__ */

#endif /* MAAT_FLUX_FIQ_H */
