/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "ring_buffer.h"
#include "test_framework.h"

#define CAPACITY 8u /* power of two */

static void test_empty_initially(void)
{
    uint8_t       storage[CAPACITY];
    ring_buffer_t rb;
    uint8_t       out;

    ring_buffer_init(&rb, storage, CAPACITY);

    CHECK(ring_buffer_is_empty(&rb));
    CHECK(!ring_buffer_is_full(&rb));
    CHECK(ring_buffer_count(&rb) == 0);
    CHECK(!ring_buffer_pop(&rb, &out));
}

static void test_push_pop_order(void)
{
    uint8_t       storage[CAPACITY];
    ring_buffer_t rb;
    uint8_t       out;

    ring_buffer_init(&rb, storage, CAPACITY);

    CHECK(ring_buffer_push(&rb, 1));
    CHECK(ring_buffer_push(&rb, 2));
    CHECK(ring_buffer_push(&rb, 3));
    CHECK(ring_buffer_count(&rb) == 3);

    CHECK(ring_buffer_pop(&rb, &out) && out == 1);
    CHECK(ring_buffer_pop(&rb, &out) && out == 2);
    CHECK(ring_buffer_count(&rb) == 1);
    CHECK(ring_buffer_pop(&rb, &out) && out == 3);
    CHECK(ring_buffer_is_empty(&rb));
}

static void test_fills_to_capacity_minus_one(void)
{
    uint8_t       storage[CAPACITY];
    ring_buffer_t rb;
    uint32_t      i;

    ring_buffer_init(&rb, storage, CAPACITY);

    /* One slot is always reserved to distinguish full from empty. */
    for(i = 0; i < CAPACITY - 1u; i++) CHECK(ring_buffer_push(&rb, (uint8_t)i));

    CHECK(ring_buffer_is_full(&rb));
    CHECK(!ring_buffer_push(&rb, 0xFF));
    CHECK(ring_buffer_count(&rb) == CAPACITY - 1u);
}

static void test_wraparound(void)
{
    uint8_t       storage[CAPACITY];
    ring_buffer_t rb;
    uint8_t       out;
    uint32_t      i;

    ring_buffer_init(&rb, storage, CAPACITY);

    /* Push and pop repeatedly so head/tail wrap past the storage end
     * several times, then verify FIFO order still holds. */
    for(i = 0; i < CAPACITY * 3u; i++)
    {
        CHECK(ring_buffer_push(&rb, (uint8_t)(i & 0xFFu)));
        CHECK(ring_buffer_pop(&rb, &out));
        CHECK(out == (uint8_t)(i & 0xFFu));
    }

    CHECK(ring_buffer_is_empty(&rb));
}

static void test_free_space(void)
{
    uint8_t       storage[CAPACITY];
    ring_buffer_t rb;

    ring_buffer_init(&rb, storage, CAPACITY);

    CHECK(ring_buffer_free_space(&rb) == CAPACITY - 1u);
    CHECK(ring_buffer_push(&rb, 0));
    CHECK(ring_buffer_free_space(&rb) == CAPACITY - 2u);
}

int main(void)
{
    test_empty_initially();
    test_push_pop_order();
    test_fills_to_capacity_minus_one();
    test_wraparound();
    test_free_space();

    return maat_test_failures;
}
