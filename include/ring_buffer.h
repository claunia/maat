/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_RING_BUFFER_H
#define MAAT_RING_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Generic single-producer/single-consumer byte ring buffer.
 *
 * Capacity MUST be a power of two: indices are masked, not modulo'd.
 * Safe for one producer and one consumer running in different interrupt
 * contexts (e.g. a FIQ handler producing, the main loop consuming)
 * WITHOUT additional locking, provided:
 *   - only the producer ever calls ring_buffer_push() / advances head;
 *   - only the consumer ever calls ring_buffer_pop() / advances tail;
 *   - head and tail are each written by exactly one side.
 * This holds on ARM7TDMI because plain aligned 32-bit loads/stores are
 * the unit of work here and no read-modify-write is shared between
 * producer and consumer.
 *
 * This header is hardware-independent and is exercised directly by
 * tests/test_ring_buffer.c with the native compiler. */

typedef struct
{
    uint8_t          *data;
    uint32_t          capacity; /* power of two */
    uint32_t          mask;     /* capacity - 1 */
    volatile uint32_t head;     /* next write index, producer-owned */
    volatile uint32_t tail;     /* next read index, consumer-owned */
} ring_buffer_t;

static inline void ring_buffer_init(ring_buffer_t *rb, uint8_t *buf, uint32_t capacity)
{
    rb->data     = buf;
    rb->capacity = capacity;
    rb->mask     = capacity - 1u;
    rb->head     = 0;
    rb->tail     = 0;
}

static inline uint32_t ring_buffer_count(const ring_buffer_t *rb) { return (rb->head - rb->tail) & rb->mask; }

static inline bool ring_buffer_is_empty(const ring_buffer_t *rb) { return rb->head == rb->tail; }

static inline bool ring_buffer_is_full(const ring_buffer_t *rb) { return ring_buffer_count(rb) == rb->mask; }

static inline uint32_t ring_buffer_free_space(const ring_buffer_t *rb) { return rb->mask - ring_buffer_count(rb); }

/* Returns false (and does nothing) if the buffer is full. */
static inline bool ring_buffer_push(ring_buffer_t *rb, uint8_t byte)
{
    if(ring_buffer_is_full(rb)) return false;

    rb->data[rb->head & rb->mask] = byte;
    rb->head                      = rb->head + 1u;
    return true;
}

/* Returns false (and leaves *out untouched) if the buffer is empty. */
static inline bool ring_buffer_pop(ring_buffer_t *rb, uint8_t *out)
{
    if(ring_buffer_is_empty(rb)) return false;

    *out     = rb->data[rb->tail & rb->mask];
    rb->tail = rb->tail + 1u;
    return true;
}

#endif /* MAAT_RING_BUFFER_H */
