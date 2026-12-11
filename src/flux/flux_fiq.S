/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Flux capture interrupt (docs/spec/05-flux-capture.md).
 *
 * Timer/counter 2 runs free on the sample clock (MCK / 2) and its
 * hardware copies the count into register A at every falling edge of
 * /RDATA, so the time of a flux transition never depends on how soon
 * this handler runs. The handler turns consecutive captures into
 * intervals and writes them to the flux buffer already in Greaseweazle
 * stream encoding; the read loop only copies bytes to USB.
 *
 * It is the FIQ, and it uses no stack and no memory in the common case.
 * Its state lives in the FIQ-mode banked registers, which nothing else
 * can touch:
 *
 *   r8   address of timer/counter 2
 *   r9   write pointer into the flux buffer
 *   r10  cursor: timer count at the last flux emitted, minus 0x10000 for
 *        every counter wrap since, so "count - r10" is a whole interval
 *   r11  the read loop's position in the buffer: never written past
 *   r12, r13  scratch
 *
 * TC_RB: the timer loads register A again only after register B has been
 * loaded, so B is set to load on the rising edge of the same pulse. The
 * timer also reports an overrun (LOVRS) whenever A or B is loaded while
 * its previous value is unread: the handler reads B every time, so that
 * an overrun means what it should -- a transition arrived before the
 * handler had read the previous one. The two then come out as one
 * interval of their summed length (time is never lost) and are counted
 * in flux_fiq_state.
 *
 * /INDEX arrives on the same vector (IRQ1, fast-forced). It is rare, so
 * its path may borrow r0 and r1, saved in flux_fiq_state.
 *
 * Timing, measured on a board (flux_capture.c has the method): one flux
 * transition costs 0.73 us of CPU time, entry and return included.
 */

#include "flux_fiq.h"
#include "memory_map.h"

    .syntax unified
    .arm

    .equ TC_CV,  0x10
    .equ TC_RA,  0x14
    .equ TC_RB,  0x18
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

    /* Longest value sent in one FLUXOP_SPACE: far below the 28-bit limit. */
    .equ SPACE_CHUNK, 0x08000000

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
    sub     r12, r13, r10                   /* interval */
    mov     r10, r13
    ldr     r13, [r8, #TC_RB]               /* see the note on TC_RB above */

fiq_emit:
    sub     r13, r12, #1
    cmp     r13, #249
    bhs     fiq_not_one_byte                /* 0, or 250 and more */
    PUT     r12, fiq_ring_full
    subs    pc, lr, #4

/* ---- Anything but a plain capture ---- */

fiq_unusual:
    tst     r12, #TC_SR_LDRAS
    beq     fiq_no_capture

/* A capture together with a counter wrap or an overrun. */
fiq_capture_unusual:
    ldr     r13, =flux_fiq_state
    str     r0, [r13, #FLUX_STATE_SAVE_R0]

    tst     r12, #TC_SR_LOVRS
    ldrne   r0, [r13, #FLUX_STATE_OVERRUNS]
    addne   r0, r0, #1
    strne   r0, [r13, #FLUX_STATE_OVERRUNS]

    ldr     r0, [r8, #TC_RB]
    ldr     r0, [r8, #TC_RA]
    tst     r12, #TC_SR_COVFS
    beq     1f

    /* Which came first? The handler runs within microseconds of either,
     * so a capture from after the wrap holds a small count and one from
     * before it a large one. */
    tst     r0, #0x8000
    subeq   r10, r10, #0x10000              /* wrap, then capture */
    sub     r12, r0, r10
    mov     r10, r0
    subne   r10, r10, #0x10000              /* capture, then wrap */
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]
    b       fiq_emit

1:  sub     r12, r0, r10
    mov     r10, r0
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]
    b       fiq_emit

/* ---- Intervals that don't fit one byte ---- */

fiq_not_one_byte:
    cmp     r12, #0
    subseq  pc, lr, #4                      /* the same capture seen twice */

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
    tst     r12, #TC_SR_COVFS
    subne   r10, r10, #0x10000

    mvn     r13, #0xF00                     /* AIC_NEAR */
    ldr     r12, [r13, #AIC_IPR]
    tst     r12, #AIC_BIT_IRQ1
    subseq  pc, lr, #4

    /* Index pulse. Its edge detector needs an explicit clear when the
     * source is fast-forced. */
    mov     r12, #AIC_BIT_IRQ1
    str     r12, [r13, #AIC_ICCR]

    ldr     r13, =flux_fiq_state
    str     r0, [r13, #FLUX_STATE_SAVE_R0]
    str     r1, [r13, #FLUX_STATE_SAVE_R1]

    /* Debounce (index_mask): keep the input masked until the read loop
     * opens it again. */
    ldr     r0, [r13, #FLUX_STATE_INDEX_MASK]
    cmp     r0, #0
    beq     4f
    str     r0, [r13, #FLUX_STATE_INDEX_MASKED]
    mvn     r1, #0xF00
    str     r12, [r1, #AIC_IDCR]

4:  ldr     r0, [r13, #FLUX_STATE_INDEX_COUNT]
    add     r0, r0, #1
    str     r0, [r13, #FLUX_STATE_INDEX_COUNT]

    /* Ticks from the cursor to now. The status is read again in case the
     * counter wrapped since the first read; a capture it reports is
     * handled once the index is in the stream. */
    ldr     r0, [r8, #TC_CV]
    ldr     r12, [r8, #TC_SR]
    tst     r12, #TC_SR_COVFS
    beq     5f
    tst     r0, #0x8000
    subeq   r10, r10, #0x10000              /* wrapped before the count was read */
    sub     r0, r0, r10
    subne   r10, r10, #0x10000              /* wrapped after */
    b       6f
5:  sub     r0, r0, r10

    /* With no flux for a long time the offset would outgrow N28: move
     * the cursor forward with FLUXOP_SPACE first. */
6:  cmp     r0, #SPACE_CHUNK
    blo     7f
    PUT_CONST 255
    PUT_CONST 2
    PUT_CONST 0x01
    PUT_CONST 0x01
    PUT_CONST 0x01
    PUT_CONST 0x81
    sub     r0, r0, #SPACE_CHUNK
    add     r10, r10, #SPACE_CHUNK
    b       6b

7:  PUT_CONST 255
    PUT_CONST 1
    PUT_N28 r0

    ldr     r1, [r13, #FLUX_STATE_SAVE_R1]
    ldr     r0, [r13, #FLUX_STATE_SAVE_R0]

    tst     r12, #TC_SR_LDRAS
    subseq  pc, lr, #4
    bic     r12, r12, #TC_SR_COVFS          /* already counted */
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
 * Called in supervisor mode. Each switches to FIQ mode with IRQ and FIQ
 * masked for a few instructions, then restores the caller's mode and
 * masks. r0-r3 are the same registers in both modes. */

    .macro ENTER_FIQ_MODE
    mrs     r3, cpsr
    bic     r2, r3, #0x1F
    orr     r2, r2, #0xD1
    msr     cpsr_c, r2
    .endm

    .macro LEAVE_FIQ_MODE
    msr     cpsr_c, r3
    bx      lr
    .endm

    .global flux_fiq_setup
flux_fiq_setup:
    ENTER_FIQ_MODE
    ldr     r8, =0xFFFA0080                 /* timer/counter 2 */
    mov     r9, r0
    mov     r10, #0
    mov     r11, r0
    LEAVE_FIQ_MODE

    .global flux_fiq_head
flux_fiq_head:
    ENTER_FIQ_MODE
    mov     r0, r9
    LEAVE_FIQ_MODE

    .global flux_fiq_set_tail
flux_fiq_set_tail:
    ENTER_FIQ_MODE
    mov     r11, r0
    LEAVE_FIQ_MODE

    .ltorg
