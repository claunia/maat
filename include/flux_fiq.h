/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLUX_FIQ_H
#define MAAT_FLUX_FIQ_H

/*
 * Interface between the capture interrupt (src/flux/flux_fiq.S) and the
 * read loop (src/flux/flux_capture.c). The offsets are those of
 * flux_fiq_state_t, for the assembly side; flux_capture.c checks them.
 */

#define FLUX_STATE_SAVE_R0 0 /* r0, r1, lr: saved together (stm/ldm) by the slow paths */
#define FLUX_STATE_SAVE_R1 4
#define FLUX_STATE_SAVE_LR 8
#define FLUX_STATE_INDEX_COUNT 12  /* index pulses recorded */
#define FLUX_STATE_OVERRUNS 16     /* captures the handler came too late for */
#define FLUX_STATE_RING_FULL 20    /* non-zero: the ring filled up, capture stopped */
#define FLUX_STATE_INDEX_MASK 24   /* non-zero: mask the index input after each pulse */
#define FLUX_STATE_INDEX_MASKED 28 /* non-zero: the handler masked the index input */
#define FLUX_STATE_SAVE_SR 32
#define FLUX_STATE_INDEX_TAKEN 36  /* index pulses the read loop has put in the stream */
#define FLUX_STATE_INDEX_QUEUE 40  /* index pulses waiting for the read loop, 16 bytes each */
#define FLUX_STATE_OFFSET 168      /* packed encoding: ticks to add to the next interval */
#define FLUX_STATE_TAIL 172        /* packed encoding: the read loop's position in the buffer */
#define FLUX_STATE_RACE_COUNT 180  /* standard encoding: count of a transition an index pulse took */
#define FLUX_STATE_AFTER_INDEX 176 /* packed encoding: where the interval after the last index pulse goes */
#define FLUX_STATE_DEFER_COUNT 184 /* packed encoding: intervals left to the read loop */
#define FLUX_STATE_DEFER_TAKEN 188 /* packed encoding: those the read loop has put in the stream */
#define FLUX_STATE_DEFER_RAW 192   /* packed encoding: scratch for the short deferral path */
#define FLUX_STATE_DEFER_LIMIT 196 /* packed encoding: defer_taken + FLUX_DEFER_QUEUE_LEN, kept by the read loop */
#define FLUX_STATE_DEFER_QUEUE 200 /* packed encoding: the intervals themselves, 16 bytes each */

/* Index pulses the handler can record ahead of the read loop. The loop
 * takes them within microseconds; this only has to cover hard-sectored
 * disks, which give a few tens of pulses per revolution. */
#define FLUX_INDEX_QUEUE_LEN 8 /* power of two */

/* Packed encoding: intervals the handler leaves to the read loop (those it
 * can't write as a code or a one-byte escape). Damaged or unformatted
 * areas give many in a row; the loop takes them within microseconds. */
#define FLUX_DEFER_QUEUE_LEN 64 /* power of two */

/* ring_full: the defer queue was full; the interval that found it so is
 * not in the stream. */
#define FLUX_RING_FULL_DEFER 2

/* Standard encoding: the handler stops this many bytes before the read
 * loop's position, and completes the item it is writing (at most 32
 * SPACE opcodes and an interval: 199 bytes). */
#define FLUX_STOP_SLACK 256

/* Longest cursor advance in one FLUXOP_SPACE; far below the 28-bit limit. */
#define FLUX_SPACE_CHUNK 0x08000000

/* Packed encoding (docs/spec/05-flux-capture.md, 5.6): the handler's
 * control register, r11. Bits 0-7 count the bits waiting in r10, 8-10
 * hold the code width, 15-24 the base; bit 11 and bits 29-31 are flags
 * (flux_fiq.S). */
#define FLUX_PACKED_CONTROL(width, base) (((uint32_t)(base) << 15) | ((uint32_t)(width) << 8))
#define FLUX_PACKED_GAP (1u << 28)      /* a long gap: the next defer_queue entry is prepared, not yet counted */
#define FLUX_PACKED_DEBOUNCE (1u << 11) /* index_mask is set */

/* index_queue[].after: another index pulse came before the next
 * transition, and goes in the same escape. */
#define FLUX_AFTER_ANOTHER_INDEX 0xFFFFFFFFu

#ifndef __ASSEMBLER__

#include <stdint.h>

typedef struct
{
    uint32_t          save_r0;
    uint32_t          save_r1;
    uint32_t          save_lr;
    volatile uint32_t index_count;
    volatile uint32_t overruns;
    volatile uint32_t ring_full;
    volatile uint32_t index_mask;
    volatile uint32_t index_masked;
    uint32_t          save_sr;
    volatile uint32_t index_taken;

    /* One index pulse: where it goes in the stream, and its time in
     * ticks after the sample cursor at that point. The packed handlers
     * also leave the bits that were waiting (the earliest in bit 0) and
     * their count (bits 24-31), and the next capture its interval (`after`,
     * 0 until then; FLUX_AFTER_ANOTHER_INDEX if another pulse came first): the read loop writes the bits, ESC and
     * padding, the opcode and that interval in byte form, and the stream goes on from `position`. */
    struct
    {
        uint8_t *volatile position;
        volatile uint32_t ticks;
        volatile uint32_t bits;
        volatile uint32_t after;
    } index_queue[FLUX_INDEX_QUEUE_LEN];

    /* Packed encoding only. */
    volatile int32_t offset;
    uint8_t *volatile tail;
    volatile uint32_t *after_index; /* the last pulse's `after` */

    /* Standard encoding only. */
    uint32_t race_count;

    /* Packed encoding only: an interval the handler left to the read
     * loop, where it goes in the stream and the bits that were waiting
     * (as in index_queue). The read loop writes the bits, ESC and padding,
     * then the interval in byte form, after any index pulse queued before
     * it at the same place. */
    volatile uint32_t defer_count;
    volatile uint32_t defer_taken;
    uint32_t          defer_raw;
    volatile uint32_t defer_limit;
    struct
    {
        uint8_t *volatile position;
        volatile uint32_t bits;
        volatile uint32_t value;
        volatile uint32_t after_indexes; /* index_count when it was queued */
    } defer_queue[FLUX_DEFER_QUEUE_LEN];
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
 * to the buffer, the earliest in bit 0, and the control register: its
 * bottom byte is how many there are; FLUX_PACKED_GAP is one of its flags. */
uint32_t flux_fiq_packed_bits(uint32_t *control);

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
