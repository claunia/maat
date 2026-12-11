/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Linker script for Ma'at: a single flat image loaded and executed from
 * AT91SAM7S256 SRAM at 0x00202000 (docs/spec/02-boot-and-memory.md).
 *
 * SAM-BA uploads the raw .bin directly to its run address, so there is no
 * load-address/run-address split and no .data copy-down loop at start-up:
 * initialised globals arrive already initialised. .bss still has to be
 * zeroed, because SRAM content before upload is whatever the previous
 * session (or SAM-BA itself) left behind.
 *
 * The 64 KiB of SRAM is used like this:
 *
 *   0x00200000  exception vectors (64 bytes, written by vectors_install())
 *   0x00200040  stacks: the 8 KiB SAM-BA used while it ran, free once Ma'at
 *               has control (02-boot-and-memory.md, 2.2)
 *   0x00202000  image: header, code, data, bss (24 KiB)
 *   0x00208000  flux buffer (32 KiB)
 *
 * The flux buffer sits on a 32 KiB boundary on purpose: the capture
 * interrupt wraps its write pointer with two bit operations
 * (src/flux/flux_fiq.S). include/memory_map.h repeats its address and
 * size for the C and assembly code; the ASSERTs below keep them equal.
 */

ENTRY(_reset)

MEMORY
{
    low  (rw)  : ORIGIN = 0x00200040, LENGTH = 0x00001FC0
    sram (rwx) : ORIGIN = 0x00202000, LENGTH = 0x00006000
    flux (rw)  : ORIGIN = 0x00208000, LENGTH = 0x00008000
}

MAAT_IRQ_STACK_SIZE   = 1024;
MAAT_FAULT_STACK_SIZE = 256;

SECTIONS
{
    /* The image header (docs/spec/02-boot-and-memory.md, 2.6) must be the
     * first 0x40 bytes of the image: its first word is the branch
     * instruction SAM-BA's `G` command jumps to. */
    .header : ALIGN(4)
    {
        __header_start__ = .;
        KEEP(*(.header))
    } > sram

    .text : ALIGN(4)
    {
        *(.text .text.*)
    } > sram

    .rodata : ALIGN(4)
    {
        *(.rodata .rodata.*)
    } > sram

    .data : ALIGN(4)
    {
        *(.data .data.*)
    } > sram

    .bss : ALIGN(4)
    {
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end__ = .;
    } > sram

    /* Stacks. The FIQ handler uses none. Abort and undefined mode share
     * a small one: a fault never returns. The supervisor stack, which
     * the main loop runs on, takes the rest of the region and grows down
     * towards the vectors. */
    .stacks (NOLOAD) : ALIGN(8)
    {
        __svc_stack_bottom__ = .;
        . = ORIGIN(low) + LENGTH(low) - MAAT_IRQ_STACK_SIZE - MAAT_FAULT_STACK_SIZE;
        __svc_stack_top__ = .;

        . += MAAT_IRQ_STACK_SIZE;
        __irq_stack_top__ = .;

        . += MAAT_FAULT_STACK_SIZE;
        __fault_stack_top__ = .;
    } > low

    .flux_buf (NOLOAD) :
    {
        __flux_buf_start__ = .;
        . += LENGTH(flux);
        __flux_buf_end__ = .;
    } > flux

    ASSERT(__flux_buf_start__ == 0x00208000 && __flux_buf_end__ == 0x00210000,
           "the flux buffer must match include/memory_map.h")

    /DISCARD/ :
    {
        *(.comment)
        *(.ARM.attributes)
    }
}
