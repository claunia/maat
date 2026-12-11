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
 *   r11  the read loop's position in the buffer: never written past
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
 * otherwise. Reaching the read position means the buffer is full. */
    .macro PUT reg, full
    strb    \reg, [r9], #1
    bic     r9, r9, #0x10000
    orr     r9, r9, #0x8000
    cmp     r9, r11
    beq     \full
    .endm

/* Stores \value in four bytes as N28, using r1. */
    .macro PUT_N28 value
    mov     r1, \value, lsl #1
    orr     r1, r1, #1
    PUT     r1, fiq_ring_full_restore
    mov     r1, \value, lsr #6
    orr     r1, r1, #1
    PUT     r1, fiq_ring_full_restore
    mov     r1, \value, lsr #13
    orr     r1, r1, #1
    PUT     r1, fiq_ring_full_restore
    mov     r1, \value, lsr #20
    orr     r1, r1, #1
    PUT     r1, fiq_ring_full_restore
    .endm

    .macro PUT_CONST value
    mov     r1, #\value
    PUT     r1, fiq_ring_full_restore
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
    PUT     r1, fiq_ring_full_restore
    add     r0, r0, #1
    PUT     r0, fiq_ring_full_restore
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
    ldr     r1, [r13, #FLUX_STATE_SAVE_R1]
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]
    subs    pc, lr, #4

/* ---- No capture: a counter wrap, an index pulse, or both ---- */

fiq_no_capture:
    mvn     r13, #0xF00                     /* AIC_NEAR */
    ldr     r12, [r13, #AIC_IPR]
    tst     r12, #AIC_BIT_IRQ1
    subseq  pc, lr, #4

    /* Index pulse: take the time first. */
    ldr     r12, [r8, #TC_CV]
    ldr     r13, =flux_fiq_state
    str     r0, [r13, #FLUX_STATE_SAVE_R0]
    str     r1, [r13, #FLUX_STATE_SAVE_R1]
    mov     r0, r12

    /* Status again: something may have happened since the first read. */
    ldr     r12, [r8, #TC_SR]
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
    add     r12, r13, r12, lsl #3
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
    b       fiq_capture_unusual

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
