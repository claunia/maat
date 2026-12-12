/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Runs the flux capture handlers themselves (src/flux/flux_fiq.S) under
 * qemu-arm, and checks that the stream they write is exactly what the
 * reference encoder (src/flux/flux_encode.c) gives for the same flux.
 *
 * A freestanding Linux program: no C library, raw system calls. The
 * timer/counter 2 and AIC registers are plain memory mapped at their
 * addresses, and the flux buffer at its own; each "interrupt" sets the
 * status and capture registers and calls the handler (fiq_sim_shim.S).
 * A model of the read loop drains the buffer and inserts the index
 * opcodes, as src/flux/flux_capture.c does.
 *
 * Not covered: the status re-read races of the index path (the memory
 * can't change between two reads), which need real hardware.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "flux_encode.h"
#include "flux_fiq.h"
#include "gw_protocol.h"
#include "memory_map.h"

#define SYS_EXIT 1
#define SYS_WRITE 4
#define SYS_MMAP2 192

static long sys(long n, long a, long b, long c, long d, long e, long f)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    register long r5 __asm__("r5") = f;
    register long r7 __asm__("r7") = n;

    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7) : "memory");

    return r0;
}

void *memset(void *dst, int c, size_t n)
{
    uint8_t *p = dst;

    while(n--) *p++ = (uint8_t)c;

    return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t       *p = dst;
    const uint8_t *q = src;

    while(n--) *p++ = *q++;

    return dst;
}

static void put(const char *s)
{
    size_t n = 0;

    while(s[n]) n++;

    sys(SYS_WRITE, 1, (long)s, (long)n, 0, 0, 0);
}

static void put_number(uint32_t v)
{
    char b[12];
    int  i = 11;

    b[i] = 0;

    do
    {
        b[--i] = (char)('0' + v % 10);
        v /= 10;
    }
    while(v);

    put(b + i);
}

/* Maps fixed addresses: 3 = read and write, 0x32 = private, fixed, anonymous. */
static bool map(uint32_t address, uint32_t size)
{ return sys(SYS_MMAP2, (long)address, (long)size, 3, 0x32, -1, 0) == (long)address; }

flux_fiq_state_t flux_fiq_state;

typedef struct
{
    uint32_t r8, r9, r10, r11, r0, r1;
} fiq_sim_regs_t;

void fiq_sim_call(void (*handler)(void), fiq_sim_regs_t *regs);

#define TC2_CV (*(volatile uint32_t *)0xFFFA0090u)
#define TC2_RA (*(volatile uint32_t *)0xFFFA0094u)
#define TC2_SR (*(volatile uint32_t *)0xFFFA00A0u)
#define AIC_IPR (*(volatile uint32_t *)0xFFFFF10Cu)

#define SR_COVFS 0x01u
#define SR_LDRAS 0x20u
#define IPR_IRQ1 (1u << 31)

#define BUF ((uint8_t *)FLUX_BUF_START)
#define STREAM_MAX 400000u

static fiq_sim_regs_t regs;
static void (*handler)(void);
static bool     packed;
static uint32_t width, base;
static uint8_t *tail;
static int      failures;

static uint8_t       stream[STREAM_MAX]; /* what the read loop sent */
static uint32_t      stream_len;
static uint8_t       expected[STREAM_MAX]; /* the reference encoder's */
static uint32_t      expected_len;
static flux_packed_t reference;

static void fail(const char *what)
{
    put(what);
    failures++;
}

static void fire(void)
{
    fiq_sim_call(handler, &regs);

    if(regs.r0 != 0x11111111u || regs.r1 != 0x22222222u) fail("r0 or r1 not preserved\n");

    TC2_SR  = 0;
    AIC_IPR = 0;
}

static void wrap(void)
{
    TC2_SR = SR_COVFS;
    fire();
}

static void capture_count(uint32_t count)
{
    TC2_RA = count;
    TC2_SR = SR_LDRAS;
    fire();
}

/* A flux interval of any length: counter wraps, then the capture. */
static void capture(uint32_t v)
{
    for(; v >= 0x10000u; v -= 0x10000u) wrap();

    capture_count(v);
}

static void index_pulse(uint32_t count)
{
    TC2_CV  = count;
    TC2_SR  = 0;
    AIC_IPR = IPR_IRQ1;
    fire();
}

static void expect_interval(uint32_t v)
{
    if(packed)
        expected_len += (uint32_t)flux_packed_interval(&reference, v, expected + expected_len);
    else
        expected_len += (uint32_t)flux_encode_interval(v, expected + expected_len);
}

static void expect_index(uint32_t t)
{
    if(packed)
        expected_len += (uint32_t)flux_packed_index(&reference, t, expected + expected_len);
    else
        expected_len += (uint32_t)flux_encode_index(t, expected + expected_len);
}

static bool escape_open;

/* The read loop: bytes up to the write pointer, each index pulse when
 * its place is reached (flux_capture.c). `ending`: the capture has
 * stopped, so an index pulse doesn't wait for the interval after it. */
static void drain_loop(bool ending)
{
    for(;;)
    {
        /* An interval the handler left here comes first (flux_capture.c,
         * send_packed_deferred). */
        if(flux_fiq_state.defer_taken != flux_fiq_state.defer_count)
        {
            uint32_t slot = flux_fiq_state.defer_taken & (FLUX_DEFER_QUEUE_LEN - 1u);

            if(flux_fiq_state.defer_queue[slot].position == tail &&
               (int32_t)(flux_fiq_state.index_taken - flux_fiq_state.defer_queue[slot].after_indexes) >= 0)
            {
                uint32_t      bits  = flux_fiq_state.defer_queue[slot].bits;
                uint32_t      value = flux_fiq_state.defer_queue[slot].value;
                flux_packed_t p;

                flux_packed_init(&p, width, base);
                p.acc     = bits & 0x00FFFFFFu;
                p.bits    = bits >> 24;
                p.escaped = escape_open;
                stream_len += (uint32_t)flux_packed_escape(&p, stream + stream_len);

                for(; value >= FLUX_SPACE_CHUNK + 4096u; value -= FLUX_SPACE_CHUNK)
                {
                    stream[stream_len++] = 0xFF;
                    stream[stream_len++] = FLUXOP_SPACE;
                    stream_len += (uint32_t)flux_encode_n28(FLUX_SPACE_CHUNK, stream + stream_len);
                }

                stream_len += (uint32_t)flux_packed_interval(&p, value, stream + stream_len);
                escape_open = false;
                flux_fiq_state.defer_taken++;
                flux_fiq_state.defer_limit = flux_fiq_state.defer_taken + FLUX_DEFER_QUEUE_LEN;

                continue;
            }
        }

        if(flux_fiq_state.index_taken != flux_fiq_state.index_count)
        {
            uint32_t slot = flux_fiq_state.index_taken & (FLUX_INDEX_QUEUE_LEN - 1u);

            if(flux_fiq_state.index_queue[slot].position == tail)
            {
                if(!packed)
                    stream_len +=
                        (uint32_t)flux_encode_index(flux_fiq_state.index_queue[slot].ticks, stream + stream_len);
                else
                {
                    uint32_t      after = flux_fiq_state.index_queue[slot].after;
                    uint32_t      bits  = flux_fiq_state.index_queue[slot].bits;
                    flux_packed_t p;

                    if(after == 0 && !ending) break;

                    flux_packed_init(&p, width, base);
                    p.acc     = bits & 0x00FFFFFFu;
                    p.bits    = bits >> 24;
                    p.escaped = escape_open;
                    stream_len += (uint32_t)flux_packed_escape(&p, stream + stream_len);
                    stream_len +=
                        (uint32_t)flux_encode_index(flux_fiq_state.index_queue[slot].ticks, stream + stream_len);
                    escape_open = after == 0 || after == FLUX_AFTER_ANOTHER_INDEX;

                    if(!escape_open) stream_len += (uint32_t)flux_packed_interval(&p, after, stream + stream_len);
                }

                flux_fiq_state.index_taken++;

                continue;
            }
        }

        if(tail == (uint8_t *)regs.r9) break;

        stream[stream_len++] = *tail++;

        if(tail == BUF + FLUX_BUF_SIZE) tail = BUF;
    }

    if(packed)
        flux_fiq_state.tail = tail;
    else if(!flux_fiq_state.ring_full)
        regs.r11 = (uint32_t)flux_fiq_stop_point(tail, BUF, FLUX_BUF_SIZE);
}

static void drain(void) { drain_loop(false); }

static void start(uint32_t code_width, uint32_t code_base)
{
    static void (*const packed_handlers[])(void) = {_fiq_packed_4, _fiq_packed_5, _fiq_packed_6};

    memset(&flux_fiq_state, 0, sizeof(flux_fiq_state));
    memset(BUF, 0xAA, FLUX_BUF_SIZE);

    escape_open  = false;
    width        = code_width;
    base         = code_base;
    packed       = code_width != 0;
    tail         = BUF;
    stream_len   = 0;
    expected_len = 0;
    regs.r8      = 0xFFFA0080u;
    regs.r9      = (uint32_t)BUF;
    regs.r10     = 0;

    if(packed)
    {
        regs.r11                   = FLUX_PACKED_CONTROL(width, base);
        flux_fiq_state.tail        = BUF;
        flux_fiq_state.after_index = &flux_fiq_state.index_queue[0].after;
        flux_fiq_state.defer_count = 0;
        flux_fiq_state.defer_taken = 0;
        flux_fiq_state.defer_limit = FLUX_DEFER_QUEUE_LEN;
        handler                    = packed_handlers[width - FLUX_PACKED_WIDTH_MIN];
        flux_packed_init(&reference, width, base);
    }
    else
    {
        regs.r11 = (uint32_t)flux_fiq_stop_point(BUF, BUF, FLUX_BUF_SIZE);
        handler  = _fiq_handler;
    }
}

/* The end of the stream, as flux_capture.c's send_packed_end. */
static void finish(void)
{
    flux_packed_t p;

    drain_loop(true);

    if(!packed)
    {
        stream[stream_len++]     = 0;
        expected[expected_len++] = 0;

        return;
    }

    flux_packed_init(&p, width, base);
    p.acc     = regs.r10;
    p.bits    = regs.r11 & 0xFFu;
    p.escaped = escape_open;

    if(regs.r11 & FLUX_PACKED_GAP)
    {
        uint32_t bits = flux_fiq_state.defer_queue[flux_fiq_state.defer_count & (FLUX_DEFER_QUEUE_LEN - 1u)].bits;

        p.acc  = bits & 0x00FFFFFFu;
        p.bits = bits >> 24;
    }
    stream_len += (uint32_t)flux_packed_eos(&p, stream + stream_len);
    expected_len += (uint32_t)flux_packed_eos(&reference, expected + expected_len);
}

static void compare(const char *test, uint32_t round)
{
    uint32_t i;

    for(i = 0; i < stream_len && i < expected_len && stream[i] == expected[i]; i++);

    if(i == stream_len && i == expected_len) return;

    put(test);
    put(" round ");
    put_number(round);
    put(": width ");
    put_number(width);
    put(", base ");
    put_number(base);
    put(": first difference at byte ");
    put_number(i);
    put(" of ");
    put_number(stream_len);
    put(" (expected ");
    put_number(expected_len);
    put(")\n");
    failures++;
}

static uint32_t rng_state = 1;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;

    return rng_state;
}

/* Mostly in-range intervals, with every kind of exception. */
static uint32_t random_interval(void)
{
    uint32_t r = rng() % 1000;
    uint32_t v;

    if(r < 850)
        v = base + rng() % (packed ? (1u << width) + 2u : 60u);
    else if(r < 900)
        v = 1 + rng() % 249;
    else if(r < 940)
        v = 250 + rng() % 1400;
    else if(r < 960)
        v = 1525 + rng() % 70000;
    else if(r < 965)
        v = 0x10000u * (1 + rng() % 3) + rng() % 300;
    else
        v = base > 2 ? base - 1 - rng() % 2 : 1;

    return v ? v : 1;
}

static void test_random_stream(uint32_t code_width, uint32_t code_base, uint32_t round)
{
    uint32_t events      = 200 + rng() % 30000;
    uint32_t drain_every = 1 + rng() % 50;

    start(code_width, code_base);

    for(uint32_t k = 0; k < events; k++)
    {
        uint32_t v = random_interval();

        if(rng() % 300 == 0)
        {
            /* One or two index pulses, after any wraps, before the capture. */
            uint32_t pulses = 1 + rng() % 2;
            uint32_t wraps  = v >> 16;
            uint32_t count  = rng() % ((v & 0xFFFFu) ? (v & 0xFFFFu) : 1u);

            for(uint32_t q = 0; q < wraps; q++) wrap();

            for(uint32_t q = 0; q < pulses; q++)
            {
                index_pulse(count);
                expect_index(count + wraps * 0x10000u);
            }

            if(k % drain_every == 0) drain();

            capture_count(v & 0xFFFFu);
        }
        else
            capture(v);

        expect_interval(v);

        if(k % drain_every == 0) drain();

        if(flux_fiq_state.ring_full)
        {
            fail("random stream: unexpected stop\n");

            return;
        }
    }

    /* Sometimes an index pulse that no capture follows. */
    if(rng() % 3 == 0)
    {
        index_pulse(5);
        expect_index(5);
    }

    finish();
    compare("random stream", round);
}

/* A read that starts during the gap a Gotek leaves after a seek: about
 * 9 ms without flux (three counter wraps), then dense flux with an index
 * pulse soon after. The long first interval goes to the read loop. */
static void test_gap_then_flux(uint32_t code_width, uint32_t code_base, uint32_t round)
{
    start(code_width, code_base);
    capture(216768);
    expect_interval(216768);

    for(uint32_t k = 0; k < 4000; k++)
    {
        uint32_t v = base + rng() % (packed ? (1u << width) - 1u : 60u);

        if(k == 500)
        {
            index_pulse(3);
            expect_index(3);
        }

        capture(v);
        expect_interval(v);

        if(k % 7 == 0) drain();
    }

    finish();
    compare("gap then flux", round);
}

/* The read loop stops draining: the handler must stop at a block boundary,
 * never reach the read position, and leave a stream that ends cleanly. */
static void test_overflow(uint32_t code_width, uint32_t code_base, uint32_t round)
{
    uint32_t k = 0;
    uint32_t used;

    start(code_width, code_base);

    while(!flux_fiq_state.ring_full)
    {
        uint32_t v = rng() % 9 == 0 ? 250 + rng() % 3000 : base + rng() % (packed ? (1u << width) - 1u : 60u);

        if(rng() % 500 == 0 && flux_fiq_state.index_count - flux_fiq_state.index_taken < 4)
        {
            uint32_t count = rng() % v;

            index_pulse(count);
            expect_index(count);
            capture_count(v);
        }
        else
            capture(v);

        /* A full defer queue stops the capture without that interval. */
        if(flux_fiq_state.ring_full != FLUX_RING_FULL_DEFER) expect_interval(v);

        if(++k < 3000) drain();
    }

    used = ((uint32_t)regs.r9 - (uint32_t)tail) & (FLUX_BUF_SIZE - 1u);

    if(used == 0 || used > FLUX_BUF_SIZE - 8u) fail("overflow: the buffer filled too far\n");

    finish();
    compare("overflow", round);
}

void _start(void)
{
    uint32_t round = 0;

    if(!map(0xFFFFF000u, 4096) || !map(0xFFFA0000u, 4096) || !map(FLUX_BUF_START, FLUX_BUF_SIZE))
    {
        put("can't map the simulated registers\n");
        sys(SYS_EXIT, 2, 0, 0, 0, 0, 0);
    }

    for(uint32_t w = FLUX_PACKED_WIDTH_MIN; w <= FLUX_PACKED_WIDTH_MAX; w++)
        for(int i = 0; i < 60; i++) test_random_stream(w, 1 + rng() % FLUX_PACKED_BASE_MAX, round++);

    for(int i = 0; i < 40; i++) test_random_stream(0, 20, round++);

    for(uint32_t w = FLUX_PACKED_WIDTH_MIN; w <= FLUX_PACKED_WIDTH_MAX; w++)
        for(uint32_t i = 1; i < 40; i++)
        {
            rng_state = i * 7919u;
            test_overflow(w, 10 + i * 7, round++);
        }

    for(uint32_t w = FLUX_PACKED_WIDTH_MIN; w <= FLUX_PACKED_WIDTH_MAX; w++) test_gap_then_flux(w, 20, round++);

    test_gap_then_flux(0, 20, round++);

    /* The standard handler: long items (two bytes, SPACE) at the stop. */
    for(uint32_t i = 1; i < 40; i++)
    {
        rng_state = i * 104729u;
        test_overflow(0, 1 + i * 5, round++);
    }

    put(failures ? "FAILED: " : "ok: ");
    put_number(round);
    put(" streams\n");

    sys(SYS_EXIT, failures != 0, 0, 0, 0, 0, 0);

    for(;;);
}
