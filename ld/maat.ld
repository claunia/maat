/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * Linker script for Maat: a single flat image loaded and executed from
 * AT91SAM7S256 SRAM at 0x00202000 (docs/spec/02-boot-and-memory.md).
 *
 * SAM-BA uploads the raw .bin directly to its run address, so there is no
 * load-address/run-address split and no .data copy-down loop at start-up:
 * initialised globals arrive already initialised. .bss still has to be
 * zeroed, because SRAM content before upload is whatever the previous
 * session (or SAM-BA itself) left behind.
 */

ENTRY(_reset)

MEMORY
{
    sram (rwx) : ORIGIN = 0x00202000, LENGTH = 0x0020FFFF - 0x00202000 + 1
}

/* Sizes, in bytes. Kept here, not duplicated in C, so the memory map has a
 * single source of truth. */
MAAT_IRQ_STACK_SIZE  = 512;
MAAT_FIQ_STACK_SIZE  = 256;
MAAT_SVC_STACK_SIZE  = 4096;
MAAT_FLUX_BUF_SIZE   = 32768;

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

    /* The flux capture buffer. Deliberately its own section, outside
     * .bss, so start-up does not spend time zeroing 32 KiB it is about to
     * overwrite with captured data anyway (docs/spec/05-flux-capture.md). */
    .flux_buf (NOLOAD) : ALIGN(4)
    {
        __flux_buf_start__ = .;
        . += MAAT_FLUX_BUF_SIZE;
        __flux_buf_end__ = .;
    } > sram

    /* Stacks, growing down from the top of SRAM. */
    .stacks (NOLOAD) : ALIGN(8)
    {
        __fiq_stack_bottom__ = .;
        . += MAAT_FIQ_STACK_SIZE;
        __fiq_stack_top__ = .;

        __irq_stack_bottom__ = .;
        . += MAAT_IRQ_STACK_SIZE;
        __irq_stack_top__ = .;

        __svc_stack_bottom__ = .;
        . += MAAT_SVC_STACK_SIZE;
        __svc_stack_top__ = .;
    } > sram

    ASSERT(__flux_buf_end__ <= __fiq_stack_bottom__,
           "Maat image (code+data+bss+flux buffer) overflows into the stack area")
    ASSERT(__svc_stack_top__ <= (0x00202000 + 0x0020FFFF - 0x00202000 + 1),
           "stacks overflow SRAM")

    /DISCARD/ :
    {
        *(.comment)
        *(.ARM.attributes)
    }
}
