/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Image header, reset entry and the low exception vector table.
 *
 * Maat is not reached through the ARM7TDMI's own reset exception: SAM-BA's
 * `G` command performs a plain jump to 0x00202000 in ARM state. The first
 * word there (this file's .header section) is therefore an ordinary
 * branch instruction, not something any exception mechanism interprets.
 *
 * ARM7TDMI always takes IRQ at physical address 0x18 and FIQ at 0x1C,
 * regardless of where the running program lives, and those addresses
 * belong to SAM-BA's own (unknown, not to be relied upon) vector table
 * until Maat changes that. So before IRQ/FIQ are ever unmasked, _reset
 * remaps SRAM to the base of the address space (MC_RCR) and installs its
 * own small vector table at the now-aliased 0x0 -- which is safe because
 * by the time this happens SAM-BA has already finished running and will
 * never resume (docs/spec/02-boot-and-memory.md: Maat "MAY reuse [SAM-BA's
 * working area] once it has taken control, since it never returns to
 * SAM-BA except through a reset").
 */

    .syntax unified
    .arm

    .extern main
    .extern __bss_start__
    .extern __bss_end__
    .extern __irq_stack_top__
    .extern __fiq_stack_top__
    .extern __svc_stack_top__

/* ---- 0x00202000: the 0x40-byte image header ---- */

    .section .header, "ax"
    .align 4

    b       _reset                  /* 0x00: branch to entry */
    .ascii  "MAAT"                  /* 0x04: magic */
    .hword  1                       /* 0x08: header_version */
    .hword  0x40                    /* 0x0A: header_size */
    .byte   1                       /* 0x0C: fw_major */
    .byte   0                       /* 0x0D: fw_minor */
    .hword  0                       /* 0x0E: reserved */
    .space  32, 0                   /* 0x10: serial, unset */
    .word   0                       /* 0x30: image_size, patched by tools/patch_header.py */
    .word   0                       /* 0x34: crc32, patched by tools/patch_header.py */
    .space  8, 0                    /* 0x38: reserved */

/* ---- Low vector table, installed at the SRAM-remapped 0x0 alias ----
 *
 * This is a second, separate table from the header above: it is copied
 * (not executed in place) to address 0x00000000 after remap, by
 * vectors_install() below. Each entry loads PC from the literal pool that
 * immediately follows the table (standard AT91 vector idiom), so the
 * table is itself a chunk of 8 words of code plus 8 words of literals,
 * 64 bytes total, matching the room available before SAM-BA's own
 * low-memory usage would otherwise matter (irrelevant here: this is
 * SRAM's own base once remapped, not flash).
 */

    .section .text, "ax"
    .align 4

    .global vectors_template
    .global vectors_template_end
vectors_template:
    ldr     pc, vec_reset
    ldr     pc, vec_undef
    ldr     pc, vec_swi
    ldr     pc, vec_prefetch_abort
    ldr     pc, vec_data_abort
    ldr     pc, vec_reserved
    ldr     pc, vec_irq
    ldr     pc, vec_fiq
vec_reset:            .word _reset
vec_undef:            .word _fault_undef
vec_swi:              .word _fault_swi
vec_prefetch_abort:   .word _fault_prefetch
vec_data_abort:       .word _fault_data
vec_reserved:         .word _fault_undef
vec_irq:               .word _irq_handler
vec_fiq:               .word _fiq_handler
vectors_template_end:

/* ---- Reset entry ---- */

    .global _reset
_reset:
    /* Processor modes: enter SVC with both IRQ and FIQ masked. SAM-BA is
     * documented to leave them masked already, but AGENTS.md says not to
     * assume anything else it leaves behind. */
    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #0xD3          /* SVC, I=1, F=1 */
    msr     cpsr_c, r0

    /* Set up the FIQ-mode stack pointer. */
    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #0xD1          /* FIQ, I=1, F=1 */
    msr     cpsr_c, r0
    ldr     sp, =__fiq_stack_top__

    /* Abort and undefined modes share that stack: a fault never returns
     * (see the fault handlers below), and the FIQ handler uses no stack. */
    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #0xD7          /* ABT, I=1, F=1 */
    msr     cpsr_c, r0
    ldr     sp, =__fiq_stack_top__

    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #0xDB          /* UND, I=1, F=1 */
    msr     cpsr_c, r0
    ldr     sp, =__fiq_stack_top__

    /* Set up the IRQ-mode stack pointer. */
    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #0xD2          /* IRQ, I=1, F=1 */
    msr     cpsr_c, r0
    ldr     sp, =__irq_stack_top__

    /* Back to SVC for the rest of start-up and the C main loop. */
    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #0xD3          /* SVC, I=1, F=1 */
    msr     cpsr_c, r0
    ldr     sp, =__svc_stack_top__

    /* Zero .bss. */
    ldr     r0, =__bss_start__
    ldr     r1, =__bss_end__
    mov     r2, #0
bss_zero_loop:
    cmp     r0, r1
    bge     bss_zero_done
    str     r2, [r0], #4
    b       bss_zero_loop
bss_zero_done:

    bl      main
    /* main() never returns; if it somehow does, fall back to the
     * bootloader rather than running off into the weeds. */
    b       boot_to_samba

/* ---- Fault handlers ----
 *
 * No OS, no recoverable fault model: the safest action on any of these is
 * to force the board back to SAM-BA (same mechanism as the normal
 * bootloader-return path), rather than hang or run on with corrupted
 * state. */

    .global _fault_undef
    .global _fault_swi
    .global _fault_prefetch
    .global _fault_data
_fault_undef:
_fault_swi:
_fault_prefetch:
_fault_data:
    /* Back to SVC mode with IRQ and FIQ masked and a fresh stack: nothing
     * of the interrupted context is needed any more. */
    msr     cpsr_c, #0xD3
    ldr     sp, =__svc_stack_top__
    b       boot_to_samba

/* ---- IRQ wrapper ----
 *
 * Standard AT91 idiom: AIC_IVR is read both to acknowledge the interrupt
 * at the controller and to fetch the address of the source's own
 * handler (as programmed into AIC_SVR[source] by that driver's init
 * code). AIC_EOICR is written on the way out to allow further interrupts
 * of equal or lower priority. */

    .equ AIC_IVR,   0xFFFFF100
    .equ AIC_EOICR, 0xFFFFF130

    .global _irq_handler
_irq_handler:
    /* The handlers are C functions: they preserve r4-r11 themselves, so
     * only the caller-saved registers go on the IRQ stack. Six words
     * keep the stack 8-byte aligned, as the procedure call standard
     * requires. Interrupts don't nest. */
    sub     lr, lr, #4
    stmfd   sp!, {r0-r3, r12, lr}

    ldr     r0, =AIC_IVR
    ldr     r1, [r0]                /* read AIC_IVR: acknowledges + fetches handler address */
    mov     lr, pc
    bx      r1                      /* call the driver's handler; it returns here */

    ldr     r0, =AIC_EOICR
    str     r0, [r0]                /* any value written ends the interrupt */

    ldmfd   sp!, {r0-r3, r12, pc}^

/* ---- FIQ handler ----
 *
 * Placeholder for this pass: no source is fast-forced to FIQ yet (flux
 * capture, which owns this vector, is a later milestone). FIQ mode's own
 * banked r8-r14/SPSR mean this never needs to touch any stack; the real
 * handler must keep that property (docs/spec/05-flux-capture.md: the
 * capture interrupt must not be delayed by anything else). */

    .global _fiq_handler
_fiq_handler:
    subs    pc, lr, #4
