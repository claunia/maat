/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Flux capture interrupt (docs/spec/05-flux-capture.md).
 *
 * Every falling edge of /RDATA (TIOA2) triggers timer/counter 2, which in
 * hardware copies the count into register A and restarts from zero. So
 * register A holds the interval since the previous transition, measured
 * without any software latency, and its overrun flag (LOVRS) means
 * exactly one thing: a transition arrived before the previous interval
 * was read, and was lost. The read then fails (5.4).
 *
 * (A free-running counter with two capture registers was tried first. It
 * needs register B loaded on the rising edge, and the timer reports a
 * double load of either register as an overrun: with a real drive, whose
 * pulse width the handler's latency sometimes straddles, that gave false
 * overruns after index pulses.)
 *
 * The handler writes the intervals to the flux buffer already in
 * Greaseweazle stream encoding; the read loop only copies bytes to USB.
 * It is the FIQ, and it uses no stack and no memory in the common case.
 * Its state lives in the FIQ-mode banked registers, which nothing else
 * can touch:
 *
 *   r8   address of timer/counter 2
 *   r9   write pointer into the flux buffer
 *   r10  ticks to add to the next interval: 0x10000 for every counter
 *        wrap since the last transition, less any time already sent with
 *        FLUXOP_SPACE before an index pulse (so it can be negative)
 *   r11  the stop point: FLUX_STOP_SLACK bytes before the read loop's
 *        position in the buffer (flux_fiq_set_tail)
 *   r12, r13  scratch
 *
 * /INDEX arrives on the same vector (IRQ1, fast-forced). The handler only
 * takes the time of the pulse and notes where in the stream it belongs
 * (flux_fiq_state.index_queue); the read loop writes the FLUXOP_INDEX
 * bytes when it sends that point of the stream. The index path borrows
 * r0 and r1, saved in flux_fiq_state.
 *
 * Timing, measured on a board (flux_capture.c has the method): one flux
 * transition costs 0.64 us of CPU time, entry and return included.
 */

#include "flux_fiq.h"
#include "memory_map.h"

    .syntax unified
    .arm

    .equ TC_CV,  0x10
    .equ TC_RA,  0x14
    .equ TC_SR,  0x20
    .equ TC_IDR, 0x28

    .equ TC_SR_COVFS, 0x01          /* counter wrapped */
    .equ TC_SR_LOVRS, 0x02          /* a capture was overwritten before it was read */
    .equ TC_SR_LDRAS, 0x20          /* register A holds a new capture */

    /* AIC registers, addressed from 0xFFFFF0FF (which "mvn" can build). */
    .equ AIC_NEAR,  0xFFFFF0FF
    .equ AIC_IPR,   0xFFFFF10C - AIC_NEAR
    .equ AIC_IDCR,  0xFFFFF124 - AIC_NEAR
    .equ AIC_ICCR,  0xFFFFF128 - AIC_NEAR
    .equ AIC_BIT_TC2,  1 << 14
    .equ AIC_BIT_IRQ1, 1 << 31

    .equ SPACE_CHUNK, FLUX_SPACE_CHUNK

    .if (FLUX_BUF_START != 0x00208000) || (FLUX_BUF_SIZE != 0x8000)
    .error "the write pointer wrap below assumes the flux buffer is 0x00208000-0x0020FFFF"
    .endif

/* Stores the low byte of \reg in the flux buffer. The buffer is the
 * 32 KiB below 0x00210000, so stepping off its end sets bit 16: clearing
 * it and setting bit 15 again wraps to the start, and changes nothing
 * otherwise. r11 is the stop point, FLUX_STOP_SLACK bytes before the read
 * position: reaching it means the buffer is full. The fast path stores
 * one-byte items only, so it can stop at once. */
    .macro PUT reg, full
    strb    \reg, [r9], #1
    bic     r9, r9, #0x10000
    orr     r9, r9, #0x8000
    cmp     r9, r11
    beq     \full
    .endm

/* The same in the slow paths, which have saved lr: reaching the stop
 * point marks the buffer full (fiq_mark_full) but lets the item being
 * written finish, so the stream never ends inside one. */
    .macro PUT_S reg
    strb    \reg, [r9], #1
    bic     r9, r9, #0x10000
    orr     r9, r9, #0x8000
    cmp     r9, r11
    bleq    fiq_mark_full
    .endm

/* Stores \value in four bytes as N28, using r1. */
    .macro PUT_N28 value
    mov     r1, \value, lsl #1
    orr     r1, r1, #1
    PUT_S   r1
    mov     r1, \value, lsr #6
    orr     r1, r1, #1
    PUT_S   r1
    mov     r1, \value, lsr #13
    orr     r1, r1, #1
    PUT_S   r1
    mov     r1, \value, lsr #20
    orr     r1, r1, #1
    PUT_S   r1
    .endm

    .macro PUT_CONST value
    mov     r1, #\value
    PUT_S   r1
    .endm

    .section .text.flux_fiq, "ax"
    .align 4

    .global _fiq_handler
_fiq_handler:
    ldr     r12, [r8, #TC_SR]               /* reading it clears it */
    and     r13, r12, #(TC_SR_LDRAS | TC_SR_COVFS | TC_SR_LOVRS)
    cmp     r13, #TC_SR_LDRAS
    bne     fiq_unusual                     /* anything but a plain capture */

    ldr     r13, [r8, #TC_RA]
    add     r12, r13, r10                   /* interval */
    mov     r10, #0

fiq_emit:
    sub     r13, r12, #1
    cmp     r13, #249
    bhs     fiq_not_one_byte                /* 0, or 250 and more */
    PUT     r12, fiq_ring_full
    subs    pc, lr, #4

/* ---- Anything but a plain capture ---- */

fiq_unusual:
    /* A wrap reported together with a capture happened before it: the
     * capture restarted the counter from zero, which takes 2.7 ms to wrap
     * again, far longer than the handler can be late. */
    tst     r12, #TC_SR_COVFS
    addne   r10, r10, #0x10000
    tst     r12, #TC_SR_LDRAS
    beq     fiq_no_capture

fiq_capture_unusual:
    tst     r12, #TC_SR_LOVRS
    beq     1f

    /* A transition was lost. Count it; the read loop stops the read. */
    ldr     r13, =flux_fiq_state
    ldr     r12, [r13, #FLUX_STATE_OVERRUNS]
    add     r12, r12, #1
    str     r12, [r13, #FLUX_STATE_OVERRUNS]

1:  ldr     r13, [r8, #TC_RA]
    add     r12, r13, r10
    mov     r10, #0
    b       fiq_emit

/* ---- Intervals that don't fit one byte ---- */

fiq_not_one_byte:
    cmp     r12, #0
    moveq   r12, #1                         /* can't happen; the encoding has no 0 */
    beq     fiq_emit

    ldr     r13, =flux_fiq_state
    str     r0, [r13, #FLUX_STATE_SAVE_R0]
    str     r1, [r13, #FLUX_STATE_SAVE_R1]
    str     lr, [r13, #FLUX_STATE_SAVE_LR]
    mov     r0, r12

    ldr     r1, =1525
    cmp     r0, r1
    bhs     fiq_space

    /* 250..1524: 250 + (v - 250) / 255, then 1 + (v - 250) % 255. */
    sub     r0, r0, #250
    mov     r1, #250
2:  cmp     r0, #255
    subhs   r0, r0, #255
    addhs   r1, r1, #1
    bhs     2b
    PUT_S   r1
    add     r0, r0, #1
    PUT_S   r0
    b       fiq_restore_return

    /* 1525 and more: FLUXOP_SPACE for all but 249 ticks, then 249. A
     * gap too long for one opcode is sent as several. */
fiq_space:
    ldr     r1, =(SPACE_CHUNK + 4096)
    cmp     r0, r1
    blo     3f
    PUT_CONST 255
    PUT_CONST 2
    PUT_CONST 0x01                          /* N28(SPACE_CHUNK) */
    PUT_CONST 0x01
    PUT_CONST 0x01
    PUT_CONST 0x81
    sub     r0, r0, #SPACE_CHUNK
    b       fiq_space

3:  PUT_CONST 255
    PUT_CONST 2
    sub     r0, r0, #249
    PUT_N28 r0
    PUT_CONST 249

fiq_restore_return:
    ldr     lr, [r13, #FLUX_STATE_SAVE_LR]
    ldr     r1, [r13, #FLUX_STATE_SAVE_R1]
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]
    subs    pc, lr, #4

/* ---- No capture: a counter wrap, an index pulse, or both ---- */

fiq_no_capture:
    mvn     r13, #0xF00                     /* AIC_NEAR */
    ldr     r12, [r13, #AIC_IPR]
    tst     r12, #AIC_BIT_IRQ1
    subseq  pc, lr, #4

    /* Index pulse: take the time first, then the status again: something
     * may have happened since the first read. */
    ldr     r12, [r8, #TC_CV]
    ldr     r13, =flux_fiq_state
    stmia   r13, {r0, r1}                   /* FLUX_STATE_SAVE_R0, _R1 */
    ldr     r0, [r8, #TC_SR]

    /* The usual case, as short as it can be: no wrap, no offset, no
     * debounce. At 1 Mbit/s a Gotek puts a transition right after the
     * pulse, and the handler must be back for the one after it. The index
     * queue isn't checked for room: the read loop notices an overwritten
     * entry. */
    tst     r0, #(TC_SR_COVFS | TC_SR_LOVRS)
    cmpeq   r10, #0
    ldreq   r1, [r13, #FLUX_STATE_INDEX_MASK]
    cmpeq   r1, #0
    bne     fiq_index_full
    tst     r0, #TC_SR_LDRAS
    ldrne   r12, [r8, #TC_RA]               /* a transition came: the pulse goes there */
    ldr     r1, [r13, #FLUX_STATE_INDEX_COUNT]
    and     r0, r1, #(FLUX_INDEX_QUEUE_LEN - 1)
    add     r1, r1, #1
    str     r1, [r13, #FLUX_STATE_INDEX_COUNT]
    add     r0, r13, r0, lsl #4
    str     r9, [r0, #FLUX_STATE_INDEX_QUEUE]
    str     r12, [r0, #(FLUX_STATE_INDEX_QUEUE + 4)]
    mvn     r0, #0xF00
    mov     r1, #AIC_BIT_IRQ1
    str     r1, [r0, #AIC_ICCR]             /* the edge detector of a fast-forced source */
    ldmia   r13, {r0, r1}
    subseq  pc, lr, #4

    /* That transition: r12 is its interval (r10 is 0). One byte here;
     * anything longer by fiq_emit. */
    sub     r13, r12, #1
    cmp     r13, #249
    bhs     fiq_emit
    PUT     r12, fiq_ring_full
    subs    pc, lr, #4

    /* Everything else, in full. */
fiq_index_full:
    mov     r1, r12
    mov     r12, r0
    mov     r0, r1
    str     r12, [r13, #FLUX_STATE_SAVE_SR]
    tst     r12, #TC_SR_LDRAS
    bne     4f

    /* No transition since: a wrap in between happened before or after
     * the count was read, which its value tells. */
    tst     r12, #TC_SR_COVFS
    beq     5f
    tst     r0, #0x8000
    addeq   r10, r10, #0x10000              /* wrapped before: count already restarted */
    add     r0, r0, r10
    addne   r10, r10, #0x10000              /* wrapped after */
    b       6f

    /* A transition arrived around the time the count was read, so the
     * count may already belong to the next interval. The pulse goes at
     * that transition instead: within the handler's latency, under a
     * microsecond, of the edge. */
4:  tst     r12, #TC_SR_COVFS
    addne   r10, r10, #0x10000              /* before the transition, as in fiq_unusual */
    ldr     r0, [r8, #TC_RA]
    str     r0, [r13, #FLUX_STATE_RACE_COUNT] /* the transition's count, written below */
    bic     r12, r12, #TC_SR_COVFS
    str     r12, [r13, #FLUX_STATE_SAVE_SR]
5:  add     r0, r0, r10

    /* With no flux for a long time the offset outgrows what one opcode
     * holds: the read loop sends FLUXOP_SPACE for whole chunks first,
     * which moves the cursor, so the next interval shrinks to match. */
6:  mov     r1, r0
7:  cmp     r1, #SPACE_CHUNK
    subhs   r1, r1, #SPACE_CHUNK
    subhs   r10, r10, #SPACE_CHUNK
    bhs     7b

    /* Queue it, unless the read loop is that far behind. */
    ldr     r1, [r13, #FLUX_STATE_INDEX_COUNT]
    ldr     r12, [r13, #FLUX_STATE_INDEX_TAKEN]
    sub     r12, r1, r12
    cmp     r12, #FLUX_INDEX_QUEUE_LEN
    bhs     fiq_ring_full_restore
    and     r12, r1, #(FLUX_INDEX_QUEUE_LEN - 1)
    add     r12, r13, r12, lsl #4
    str     r9, [r12, #FLUX_STATE_INDEX_QUEUE]
    str     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 4)]
    add     r1, r1, #1
    str     r1, [r13, #FLUX_STATE_INDEX_COUNT]

    /* The edge detector needs an explicit clear when the source is
     * fast-forced. Debounce (index_mask): keep the input masked until
     * the read loop opens it again. */
    mvn     r12, #0xF00
    mov     r1, #AIC_BIT_IRQ1
    str     r1, [r12, #AIC_ICCR]
    ldr     r0, [r13, #FLUX_STATE_INDEX_MASK]
    cmp     r0, #0
    strne   r0, [r13, #FLUX_STATE_INDEX_MASKED]
    strne   r1, [r12, #AIC_IDCR]

    ldr     r12, [r13, #FLUX_STATE_SAVE_SR]
    ldr     r1, [r13, #FLUX_STATE_SAVE_R1]
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]

    tst     r12, #TC_SR_LDRAS
    subseq  pc, lr, #4

    /* The transition that came while the pulse was taken, with the count
     * read then. Register A is not read again: by now it may hold the
     * next transition, and reading it would hide that one's overrun
     * (datasheet: the flag means a load before the previous value was
     * read) and lose it. */
    tst     r12, #TC_SR_LOVRS
    ldrne   r12, [r13, #FLUX_STATE_OVERRUNS]
    addne   r12, r12, #1
    strne   r12, [r13, #FLUX_STATE_OVERRUNS]
    ldr     r13, [r13, #FLUX_STATE_RACE_COUNT]
    add     r12, r13, r10
    mov     r10, #0
    b       fiq_emit

/* ---- The stop point, reached in the middle of an item ----
 * Called with bl from PUT_S (r13 = flux_fiq_state): stops the capture as
 * fiq_ring_full does, then returns so the item is completed. r11 becomes
 * an address the write pointer never reaches. Clobbers r12. */

fiq_mark_full:
    mov     r11, #1
    str     r11, [r13, #FLUX_STATE_RING_FULL]
    mov     r11, #0xFF
    str     r11, [r8, #TC_IDR]
    mvn     r12, #0xF00
    mov     r11, #AIC_BIT_IRQ1
    orr     r11, r11, #AIC_BIT_TC2
    str     r11, [r12, #AIC_IDCR]
    mov     r11, #1
    mov     pc, lr

/* ---- The buffer is full: stop capturing (05-flux-capture.md, 5.4) ---- */

fiq_ring_full_restore:
    ldr     r1, [r13, #FLUX_STATE_SAVE_R1]
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]

fiq_ring_full:
    ldr     r13, =flux_fiq_state
    mov     r12, #1
    str     r12, [r13, #FLUX_STATE_RING_FULL]
    mov     r12, #0xFF
    str     r12, [r8, #TC_IDR]
    mvn     r13, #0xF00
    mov     r12, #AIC_BIT_IRQ1
    orr     r12, r12, #AIC_BIT_TC2
    str     r12, [r13, #AIC_IDCR]
    subs    pc, lr, #4

    .ltorg

/* ==== Packed encoding (docs/spec/05-flux-capture.md, 5.6) ====
 *
 * The same capture, but the stream is written in codes of `width` bits:
 * code c is an interval of base + c ticks, and the all-ones code (ESC)
 * switches to the byte form above for one item, after zero padding to the
 * next byte boundary. One handler per width (4, 5, 6), so the width is an
 * immediate; capture_start points the FIQ vector at the right one. The
 * registers change meaning:
 *
 *   r8   address of timer/counter 2 (as above)
 *   r9   write pointer into the flux buffer (as above)
 *   r10  bits not yet written, the earliest in bit 0
 *   r11  control (FLUX_PACKED_CONTROL): bits 0-7 how many bits r10
 *        holds, 8-10 the width, 11 P_DEBOUNCE, 15-24 the base, and the
 *        flags P_OFF (bit 29), P_INDEX (bit 30) and P_SLOW (bit 31)
 *   r12, r13  scratch
 *
 * "r11, lsr #15" is the base, plus at least 0x10000 when a flag is set
 * (they all come with P_SLOW): then no 16-bit count gives a code, and the
 * capture leaves the fast path. P_OFF: flux_fiq_state.offset (what r10
 * held above: ticks to add to the next interval) is not zero. The bottom
 * byte of r11 is the bit count, which is all a register-specified shift
 * uses.
 *
 * Index pulses cost the handler what they cost the standard one, because
 * at 1 Mbit/s nothing more fits: a Gotek puts a transition right after
 * the pulse, and the handler must read it before the next one. So the
 * pulse writes nothing. It queues the write pointer with the bits waiting
 * in r10, and empties r10. P_INDEX makes the next capture leave its
 * interval in flux_fiq_state.after_index instead of the buffer. The read
 * loop then writes, at that place in the stream: those bits, ESC, padding,
 * the INDEX opcode and that interval in byte form. The stream goes on
 * from there with the codes the handler wrote, starting on a byte
 * boundary.
 *
 * The buffer is checked every 256 bytes instead of at every byte: when a
 * write reaches a 256-byte boundary, the pointer wraps if it has to, and
 * the capture stops unless the next block, plus P_STOP_MARGIN, is free.
 * The item being written is completed first (at most 9 bytes), so the
 * stream never ends inside an item, and the write pointer never catches
 * up with the read loop: equal means empty.
 *
 * Fast path, counted from the ARM7TDMI timings (entry not included): 19
 * cycles without a byte to store, 25 with one. The standard one is 23.
 * Intervals of 1-249 ticks out of range (glitches, the first interval of
 * a read) get ESC, padding and the byte in the handler itself.
 */

    .equ P_SLOW, 0x80000000
    .equ P_INDEX, 0x40000000
    .equ P_OFF, 0x20000000
    .equ P_GAP, 0x10000000                  /* FLUX_PACKED_GAP */
    .equ P_FLAGS, 0xF0000000
    .equ P_DEBOUNCE, 0x800                  /* index_mask is set: FLUX_PACKED_DEBOUNCE */
    .equ P_STOP_MARGIN, 272

/* After a byte that reached a 256-byte boundary: wraps the write pointer
 * and stops the capture if the read loop is too close. Clobbers r12 and
 * r13. */
    .macro P_BLOCK_CHECK
    cmp     r9, #FLUX_BUF_END
    moveq   r9, #FLUX_BUF_START
    ldr     r13, =flux_fiq_state
    ldr     r12, [r13, #FLUX_STATE_TAIL]
    sub     r12, r12, r9
    mov     r12, r12, lsl #17               /* free bytes, modulo 32 KiB... */
    sub     r12, r12, #(1 << 17)            /* ...less 1, so that 0 (empty) is the largest */
    cmp     r12, #(P_STOP_MARGIN << 17)
    bhs     .Lp_room\@
    mov     r12, #1
    str     r12, [r13, #FLUX_STATE_RING_FULL]
    mov     r12, #0xFF
    str     r12, [r8, #TC_IDR]
    mvn     r13, #0xF00                     /* AIC_NEAR */
    mov     r12, #AIC_BIT_IRQ1
    orr     r12, r12, #AIC_BIT_TC2
    str     r12, [r13, #AIC_IDCR]
.Lp_room\@:
    .endm

    .macro PACKED_HANDLER w
    .global _fiq_packed_\w
_fiq_packed_\w:
    ldr     r12, [r8, #TC_SR]               /* reading it clears it */
    and     r12, r12, #(TC_SR_LDRAS | TC_SR_COVFS | TC_SR_LOVRS)
    cmp     r12, #TC_SR_LDRAS
    bne     fiq_p_unusual                   /* anything but a plain capture */

    ldr     r12, [r8, #TC_RA]
    sub     r12, r12, r11, lsr #15          /* the code, if it is one */
    cmp     r12, #((1 << \w) - 1)
    bhs     .Lp_not_code\@                  /* out of range, ESC, or a flag set */

    orr     r10, r10, r12, lsl r11
    add     r11, r11, #\w
    tst     r11, #8                         /* 8 bits or more (at most 13) */
    subseq  pc, lr, #4

    strb    r10, [r9], #1
    mov     r10, r10, lsr #8
    sub     r11, r11, #8
    tst     r9, #0xFF
    subsne  pc, lr, #4
    P_BLOCK_CHECK
    subs    pc, lr, #4

.Lp_not_code\@:
    add     r12, r12, r11, lsr #15          /* back to the count */
    tst     r11, #(P_OFF | P_INDEX)
    bne     .Lp_flagged\@

    /* A one-byte interval in byte form, without saving anything: at
     * least 4 bytes to the next 256-byte boundary, so the (at most 3)
     * bytes need no check. Else the slow path. */
    sub     r13, r12, #1
    cmp     r13, #249
    bhs     .Lp_long\@                      /* 0, or 250 and more */
    and     r13, r9, #0xFF
    cmp     r13, #0xFC
    bhs     fiq_p_slow_capture
    mov     r13, #((1 << \w) - 1)           /* ESC */
    orr     r10, r10, r13, lsl r11
    add     r11, r11, #\w
    tst     r11, #8
    strbne  r10, [r9], #1
    movne   r10, r10, lsr #8
    subne   r11, r11, #8
    tst     r11, #0xFF                      /* padding */
    strbne  r10, [r9], #1
    mov     r10, #0
    bic     r11, r11, #0xFF
    strb    r12, [r9], #1
    subs    pc, lr, #4

    /* 250 ticks or more (a damaged or empty area): the read loop writes
     * it (FLUX_STATE_DEFER_QUEUE), so that the flux after it, which may be
     * dense, isn't held up. No registers to save: r10 is free once its
     * bits are in the entry. Room is checked against defer_limit, which
     * the read loop keeps. */
.Lp_long\@:
    ldr     r13, =flux_fiq_state
    str     r12, [r13, #FLUX_STATE_DEFER_RAW]
    ldr     r12, [r13, #FLUX_STATE_DEFER_COUNT]
    ldr     r13, [r13, #FLUX_STATE_DEFER_LIMIT]
    cmp     r12, r13
    beq     fiq_p_defer_full_fast           /* full: stop, without this interval */
    ldr     r13, =flux_fiq_state
    orr     r10, r10, r11, lsl #24          /* the bits waiting, and their count */
    bic     r11, r11, #0xFF
    add     r12, r12, #1
    str     r12, [r13, #FLUX_STATE_DEFER_COUNT]
    sub     r12, r12, #1
    and     r12, r12, #(FLUX_DEFER_QUEUE_LEN - 1)
    add     r12, r13, r12, lsl #4
    str     r9, [r12, #FLUX_STATE_DEFER_QUEUE]
    str     r10, [r12, #(FLUX_STATE_DEFER_QUEUE + 4)]
    ldr     r10, [r13, #FLUX_STATE_DEFER_RAW]
    str     r10, [r12, #(FLUX_STATE_DEFER_QUEUE + 8)]
    ldr     r10, [r13, #FLUX_STATE_INDEX_COUNT]
    str     r10, [r12, #(FLUX_STATE_DEFER_QUEUE + 12)]
    mov     r10, #0
    subs    pc, lr, #4

.Lp_flagged\@:
    tst     r11, #P_GAP
    bne     .Lp_gap_end\@
    tst     r11, #P_OFF
    bne     fiq_p_slow_capture

    /* The first interval after an index pulse: the read loop writes it. */
    ldr     r13, =flux_fiq_state
    ldr     r13, [r13, #FLUX_STATE_AFTER_INDEX]
    str     r12, [r13]
    bic     r11, r11, #P_FLAGS
    subs    pc, lr, #4

    /* The end of a long gap: the entry was prepared while there was no
     * flux (fiq_p_unusual), with the bits waiting, so r10 is free. Only
     * the interval to finish, and the entry to count. */
.Lp_gap_end\@:
    ldr     r13, =flux_fiq_state
    ldr     r10, [r13, #FLUX_STATE_OFFSET]
    add     r12, r12, r10                   /* the interval */
    mov     r10, #0
    str     r10, [r13, #FLUX_STATE_OFFSET]
    ldr     r10, [r13, #FLUX_STATE_DEFER_COUNT]
    add     r10, r10, #1
    str     r10, [r13, #FLUX_STATE_DEFER_COUNT]
    sub     r10, r10, #1
    and     r10, r10, #(FLUX_DEFER_QUEUE_LEN - 1)
    add     r10, r13, r10, lsl #4
    str     r12, [r10, #(FLUX_STATE_DEFER_QUEUE + 8)]
    mov     r10, #0
    bic     r11, r11, #P_FLAGS
    subs    pc, lr, #4
    .endm

    .section .text.flux_fiq_packed, "ax"
    .align 4

    PACKED_HANDLER 4
    PACKED_HANDLER 5
    PACKED_HANDLER 6

/* ---- Anything but a plain capture (r12 = the status bits) ---- */

fiq_p_unusual:
    ldr     r13, =flux_fiq_state
    stmia   r13, {r0, r1, lr}               /* FLUX_STATE_SAVE_R0, _R1, _LR */

    /* A wrap reported together with a capture happened before it (see
     * fiq_unusual). */
    tst     r12, #TC_SR_COVFS
    beq     41f
    ldr     r0, [r13, #FLUX_STATE_OFFSET]
    add     r0, r0, #0x10000
    str     r0, [r13, #FLUX_STATE_OFFSET]

    /* A long gap starts: there is time now, so prepare the entry its
     * interval will go in (see .Lp_gap_end), unless one is prepared or the
     * interval belongs to an index pulse. */
    tst     r11, #(P_GAP | P_INDEX)
    bne     40f
    ldr     r0, [r13, #FLUX_STATE_DEFER_COUNT]
    ldr     r1, [r13, #FLUX_STATE_DEFER_TAKEN]
    sub     r1, r0, r1
    cmp     r1, #FLUX_DEFER_QUEUE_LEN
    bhs     fiq_p_defer_full
    and     r0, r0, #(FLUX_DEFER_QUEUE_LEN - 1)
    add     r0, r13, r0, lsl #4
    str     r9, [r0, #FLUX_STATE_DEFER_QUEUE]
    orr     r1, r10, r11, lsl #24
    str     r1, [r0, #(FLUX_STATE_DEFER_QUEUE + 4)]
    ldr     r1, [r13, #FLUX_STATE_INDEX_COUNT]
    str     r1, [r0, #(FLUX_STATE_DEFER_QUEUE + 12)]
    mov     r10, #0
    bic     r11, r11, #0xFF
    orr     r11, r11, #P_GAP
40: orr     r11, r11, #(P_SLOW | P_OFF)
41: tst     r12, #TC_SR_LDRAS
    beq     fiq_p_no_capture

    tst     r12, #TC_SR_LOVRS
    ldrne   r0, [r13, #FLUX_STATE_OVERRUNS]
    addne   r0, r0, #1
    strne   r0, [r13, #FLUX_STATE_OVERRUNS]
    ldr     r12, [r8, #TC_RA]

    b       fiq_p_capture

fiq_p_slow_capture:                         /* r12 = the count */
    ldr     r13, =flux_fiq_state
    stmia   r13, {r0, r1, lr}

/* ---- A capture the slow way (r12 = the count, r13 = flux_fiq_state) ---- */

fiq_p_capture:
    ldr     r0, [r13, #FLUX_STATE_OFFSET]
    add     r0, r0, r12                     /* the interval */
    mov     r1, #0
    str     r1, [r13, #FLUX_STATE_OFFSET]

    /* The first interval after an index pulse: the read loop writes it. */
    tst     r11, #P_INDEX
    ldrne   r1, [r13, #FLUX_STATE_AFTER_INDEX]
    strne   r0, [r1]
    bicne   r11, r11, #P_FLAGS
    bne     fiq_p_restore_return

    /* The end of a long gap: its entry is prepared (fiq_p_unusual). */
    tst     r11, #P_GAP
    bic     r11, r11, #P_FLAGS
    beq     42f
    ldr     r1, [r13, #FLUX_STATE_DEFER_COUNT]
    and     r12, r1, #(FLUX_DEFER_QUEUE_LEN - 1)
    add     r12, r13, r12, lsl #4
    str     r0, [r12, #(FLUX_STATE_DEFER_QUEUE + 8)]
    add     r1, r1, #1
    str     r1, [r13, #FLUX_STATE_DEFER_COUNT]
    b       fiq_p_restore_return
42:

    /* Anything else goes to the read loop (FLUX_STATE_DEFER_QUEUE):
     * writing ESC, padding and a byte form of up to 7 bytes here would
     * take longer than a transition at 1 Mbit/s allows, and the long
     * interval that needs it (the gap after a seek, a damaged area) is
     * followed by ordinary flux. Queued as an index pulse is: the place,
     * and the bits waiting; the handler goes on from a byte boundary. */
    ldr     r1, [r13, #FLUX_STATE_DEFER_COUNT]
    ldr     r12, [r13, #FLUX_STATE_DEFER_TAKEN]
    sub     r12, r1, r12
    cmp     r12, #FLUX_DEFER_QUEUE_LEN
    bhs     fiq_p_defer_full
    and     r12, r1, #(FLUX_DEFER_QUEUE_LEN - 1)
    add     r12, r13, r12, lsl #4
    str     r9, [r12, #FLUX_STATE_DEFER_QUEUE]
    orr     lr, r10, r11, lsl #24
    str     lr, [r12, #(FLUX_STATE_DEFER_QUEUE + 4)]
    str     r0, [r12, #(FLUX_STATE_DEFER_QUEUE + 8)]
    ldr     lr, [r13, #FLUX_STATE_INDEX_COUNT]
    str     lr, [r12, #(FLUX_STATE_DEFER_QUEUE + 12)] /* index pulses before it */
    add     r1, r1, #1
    str     r1, [r13, #FLUX_STATE_DEFER_COUNT]
    mov     r10, #0
    bic     r11, r11, #0xFF
    b       fiq_p_restore_return

    /* The same from the short deferral path, which saved nothing. */
fiq_p_defer_full_fast:
    ldr     r13, =flux_fiq_state
    mov     r12, #FLUX_RING_FULL_DEFER
    str     r12, [r13, #FLUX_STATE_RING_FULL]
    mov     r12, #0xFF
    str     r12, [r8, #TC_IDR]
    mvn     r13, #0xF00
    mov     r12, #AIC_BIT_IRQ1
    orr     r12, r12, #AIC_BIT_TC2
    str     r12, [r13, #AIC_IDCR]
    subs    pc, lr, #4

    /* The read loop is that far behind: stop capturing, as for a full
     * buffer, without this interval (FLUX_RING_FULL_DEFER). The stream
     * stays whole up to here. */
fiq_p_defer_full:
    mov     r12, #FLUX_RING_FULL_DEFER
    str     r12, [r13, #FLUX_STATE_RING_FULL]
    mov     r12, #0xFF
    str     r12, [r8, #TC_IDR]
    mvn     r12, #0xF00
    mov     r1, #AIC_BIT_IRQ1
    orr     r1, r1, #AIC_BIT_TC2
    str     r1, [r12, #AIC_IDCR]

fiq_p_restore_return:
    ldr     r13, =flux_fiq_state
    ldmia   r13, {r0, r1, lr}
    subs    pc, lr, #4

/* ---- No capture: a counter wrap, an index pulse, or both ----
 * As fiq_no_capture, with the offset in memory. r13 = flux_fiq_state. */

fiq_p_no_capture:
    mvn     r12, #0xF00                     /* AIC_NEAR */
    ldr     r12, [r12, #AIC_IPR]
    tst     r12, #AIC_BIT_IRQ1
    beq     fiq_p_restore_return

    /* The usual case, as short as it can be: no offset, no wrap, no
     * pulse waiting, no debounce. */
    tst     r11, #(P_OFF | P_INDEX)
    tsteq   r11, #P_DEBOUNCE
    bne     fiq_p_index
    ldr     r0, [r8, #TC_CV]                /* the time first */
    ldr     lr, [r8, #TC_SR]                /* then the status, at once */
    tst     lr, #(TC_SR_COVFS | TC_SR_LOVRS)
    bne     fiq_p_index_status
    tst     lr, #TC_SR_LDRAS
    ldrne   r0, [r8, #TC_RA]                /* a transition came: the pulse goes there */
    ldr     r1, [r13, #FLUX_STATE_INDEX_COUNT]
    and     r12, r1, #(FLUX_INDEX_QUEUE_LEN - 1)
    add     r12, r13, r12, lsl #4
    str     r9, [r12, #FLUX_STATE_INDEX_QUEUE]
    str     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 4)]
    strne   r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 12)] /* its interval is the one after */
    orr     lr, r10, r11, lsl #24
    str     lr, [r12, #(FLUX_STATE_INDEX_QUEUE + 8)]
    mov     r10, #0
    streq   r10, [r12, #(FLUX_STATE_INDEX_QUEUE + 12)]
    addeq   lr, r12, #(FLUX_STATE_INDEX_QUEUE + 12)
    streq   lr, [r13, #FLUX_STATE_AFTER_INDEX]
    orreq   r11, r11, #(P_SLOW | P_INDEX)
    bic     r11, r11, #0xFF
    add     r1, r1, #1
    str     r1, [r13, #FLUX_STATE_INDEX_COUNT]
    mvn     r12, #0xF00
    mov     r1, #AIC_BIT_IRQ1
    str     r1, [r12, #AIC_ICCR]            /* the edge detector of a fast-forced source */
    b       fiq_p_restore_return

/* Everything else, in full. */
fiq_p_index:

    /* A pulse before the transition after the previous one: that one's
     * escape takes this one too (after = all ones). */
    tst     r11, #P_INDEX
    ldrne   r12, [r13, #FLUX_STATE_AFTER_INDEX]
    mvnne   r0, #0
    strne   r0, [r12]

    ldr     r0, [r8, #TC_CV]                /* the time first */
    ldr     lr, [r8, #TC_SR]                /* then the status, at once */
fiq_p_index_status:
    ldr     r1, [r13, #FLUX_STATE_OFFSET]
    tst     lr, #TC_SR_LDRAS
    bne     31f

    tst     lr, #TC_SR_COVFS
    beq     32f
    tst     r0, #0x8000
    addeq   r1, r1, #0x10000                /* wrapped before: count already restarted */
    add     r0, r0, r1
    addne   r1, r1, #0x10000                /* wrapped after */
    b       33f

    /* A transition came around the time the count was read: the pulse
     * goes at that transition (see fiq_no_capture), whose interval is
     * the one after the pulse. */
31: tst     lr, #TC_SR_COVFS
    addne   r1, r1, #0x10000                /* before the transition */
    ldr     r0, [r8, #TC_RA]
32: add     r0, r0, r1

33: cmp     r0, #SPACE_CHUNK
    subhs   r0, r0, #SPACE_CHUNK
    subhs   r1, r1, #SPACE_CHUNK
    bhs     33b

    /* Queue it: its time, the write pointer, and the bits waiting, which
     * the read loop writes. The handler goes on from a byte boundary. */
    ldr     r12, [r13, #FLUX_STATE_INDEX_COUNT]
    and     r12, r12, #(FLUX_INDEX_QUEUE_LEN - 1)
    add     r12, r13, r12, lsl #4
    str     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 4)]
    str     r9, [r12, #FLUX_STATE_INDEX_QUEUE]
    orr     r0, r10, r11, lsl #24
    str     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 8)]
    add     r0, r12, #(FLUX_STATE_INDEX_QUEUE + 12)
    str     r0, [r13, #FLUX_STATE_AFTER_INDEX]
    mov     r10, #0
    bic     r11, r11, #0xFF

    /* During a long gap the bits that came before it wait in the prepared
     * entry: they go with this pulse, and the gap's interval after it. */
    tst     r11, #P_GAP
    beq     37f
    ldr     r0, [r13, #FLUX_STATE_DEFER_COUNT]
    and     r0, r0, #(FLUX_DEFER_QUEUE_LEN - 1)
    add     r0, r13, r0, lsl #4
    ldr     r10, [r0, #(FLUX_STATE_DEFER_QUEUE + 4)]
    str     r10, [r12, #(FLUX_STATE_INDEX_QUEUE + 8)]
    mov     r10, #0
    str     r10, [r0, #(FLUX_STATE_DEFER_QUEUE + 4)]
    ldr     r10, [r13, #FLUX_STATE_INDEX_COUNT]
    add     r10, r10, #1
    str     r10, [r0, #(FLUX_STATE_DEFER_QUEUE + 12)]
    mov     r10, #0

37: tst     lr, #TC_SR_LDRAS
    beq     34f
    /* The transition: its interval is the one after the pulse. */
    tst     lr, #TC_SR_LOVRS
    ldrne   r0, [r13, #FLUX_STATE_OVERRUNS]
    addne   r0, r0, #1
    strne   r0, [r13, #FLUX_STATE_OVERRUNS]
    ldr     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 4)]
    str     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 12)]
    mov     r1, #0                          /* the offset was that interval's */
    bic     r11, r11, #P_FLAGS              /* a prepared gap entry is dropped: this was its interval */
    b       35f

    /* The next interval comes with the pulse, unless a gap's entry takes
     * it: then the escape stays open for it. */
34: tst     r11, #P_GAP
    mvnne   r0, #0                          /* FLUX_AFTER_ANOTHER_INDEX */
    moveq   r0, #0
    str     r0, [r12, #(FLUX_STATE_INDEX_QUEUE + 12)]
    orreq   r11, r11, #(P_SLOW | P_INDEX)
35: str     r1, [r13, #FLUX_STATE_OFFSET]
    cmp     r1, #0
    orrne   r11, r11, #(P_SLOW | P_OFF)

    ldr     r0, [r13, #FLUX_STATE_INDEX_COUNT]
    add     r0, r0, #1
    str     r0, [r13, #FLUX_STATE_INDEX_COUNT]

    /* The edge detector needs an explicit clear when the source is
     * fast-forced. Debounce (index_mask): keep the input masked until
     * the read loop opens it again. */
    mvn     r12, #0xF00
    mov     r1, #AIC_BIT_IRQ1
    str     r1, [r12, #AIC_ICCR]
    ldr     r0, [r13, #FLUX_STATE_INDEX_MASK]
    cmp     r0, #0
    strne   r0, [r13, #FLUX_STATE_INDEX_MASKED]
    strne   r1, [r12, #AIC_IDCR]
    b       fiq_p_restore_return

    .ltorg

/* ---- Access to the handler's registers from C ----
 *
 * Called in supervisor mode. Each switches to FIQ mode for a few
 * instructions, then restores the caller's mode. r0-r3 are the same
 * registers in both modes.
 *
 * flux_fiq_head() and flux_fiq_set_tail() leave the FIQ enabled while
 * they are in FIQ mode. That is safe: each reads or writes a single
 * register in one instruction, and the handler returns to FIQ mode with
 * r8-r11 as it left them. It is also necessary. With the FIQ masked for
 * those four instructions, a real drive's HD stream lost a transition
 * about once in 6 million: on every such overrun the handler had been
 * held off for over 2 us and resumed right after one of these helpers.
 * Unmasked: none in 120 reads, 41 million transitions. The cause of the
 * long hold-off isn't understood; the measurement is what's recorded. */

    .macro ENTER_FIQ_MODE mask
    mrs     r3, cpsr
    bic     r2, r3, #0x1F
    orr     r2, r2, #\mask
    msr     cpsr_c, r2
    .endm

    .macro LEAVE_FIQ_MODE
    msr     cpsr_c, r3
    bx      lr
    .endm

    .equ MODE_FIQ_MASKED, 0xD1              /* FIQ mode, IRQ and FIQ masked */
    .equ MODE_FIQ_OPEN,   0x91              /* FIQ mode, IRQ masked */

    .global flux_fiq_setup
flux_fiq_setup:
    ENTER_FIQ_MODE MODE_FIQ_MASKED          /* called with capture off */
    ldr     r8, =0xFFFA0080                 /* timer/counter 2 */
    mov     r9, r0
    mov     r10, #0
    mov     r11, r0
    LEAVE_FIQ_MODE

    .global flux_fiq_setup_packed
flux_fiq_setup_packed:
    ENTER_FIQ_MODE MODE_FIQ_MASKED          /* called with capture off */
    ldr     r8, =0xFFFA0080                 /* timer/counter 2 */
    mov     r9, r0
    mov     r10, #0
    mov     r11, r1
    LEAVE_FIQ_MODE

    .global flux_fiq_packed_bits
flux_fiq_packed_bits:
    ENTER_FIQ_MODE MODE_FIQ_MASKED          /* called with capture off */
    str     r11, [r0]
    mov     r0, r10
    LEAVE_FIQ_MODE

    .global flux_fiq_head
flux_fiq_head:
    ENTER_FIQ_MODE MODE_FIQ_OPEN
    mov     r0, r9
    LEAVE_FIQ_MODE

    .global flux_fiq_set_tail
flux_fiq_set_tail:
    ENTER_FIQ_MODE MODE_FIQ_OPEN
    mov     r11, r0
    LEAVE_FIQ_MODE

    .ltorg
