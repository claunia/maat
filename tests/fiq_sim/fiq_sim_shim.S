/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Calls a flux capture handler (src/flux/flux_fiq.S) from user mode, for
 * tests/fiq_sim/fiq_sim.c under qemu-arm. The handler's state registers
 * r8-r11 come from and go back to a struct; r13 is scratch to it, so the
 * stack pointer is kept aside. The handler must return r0 and r1
 * unchanged: they are loaded with markers the caller checks.
 *
 * void fiq_sim_call(void (*handler)(void), fiq_sim_regs_t *regs);
 * regs: r8, r9, r10, r11, then r0 and r1 as the handler returned them.
 */

    .syntax unified
    .arm
    .text

    .global fiq_sim_call
fiq_sim_call:
    push    {r4-r11, lr}
    ldr     r2, =saved_sp
    str     sp, [r2]
    ldr     r2, =saved_regs
    str     r1, [r2]
    ldm     r1, {r8-r11}
    mov     r12, r0
    ldr     lr, =(back + 4)                 /* the handler returns to lr - 4 */
    ldr     r0, =0x11111111
    ldr     r1, =0x22222222
    bx      r12
back:
    ldr     r2, =saved_regs
    ldr     r2, [r2]
    stm     r2, {r8-r11}
    str     r0, [r2, #16]
    str     r1, [r2, #20]
    ldr     r2, =saved_sp
    ldr     sp, [r2]
    pop     {r4-r11, lr}
    bx      lr

    .ltorg

    .data
saved_sp:   .word 0
saved_regs: .word 0
