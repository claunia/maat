/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>
#include <stdint.h>

#include "reg_mc.h"
#include "vectors.h"

/* Defined in startup.S: the 8-instruction/8-literal vector table template
 * (64 bytes), relocatable as-is since every entry is "ldr pc, [literal]"
 * with position-independent literal addresses. */
extern const uint32_t vectors_template[];
extern const uint32_t vectors_template_end[];

#define SRAM_BASE ((volatile uint32_t *)0x00200000U)
#define LOW_BASE ((volatile uint32_t *)0x00000000U)

/* Tells whether address 0 currently shows the SRAM. Only SRAM is
 * written: the first SRAM word is flipped twice and address 0 must
 * follow both times. */
static bool sram_is_remapped(void)
{
    uint32_t saved = SRAM_BASE[0];
    bool     follows;

    SRAM_BASE[0] = ~saved;
    follows      = LOW_BASE[0] == ~saved;
    SRAM_BASE[0] = saved;

    return follows && LOW_BASE[0] == saved;
}

/*
 * Puts Maat's vector table at the start of the SRAM and makes sure the
 * SRAM is what the CPU sees at address 0, where it fetches the IRQ
 * (0x18) and FIQ (0x1C) vectors. MUST be called with IRQ and FIQ masked.
 *
 * MC_RCR's remap bit toggles the mapping, and the state SAM-BA leaves is
 * not something to rely on, so the current state is tested first. The
 * table is written through the SRAM's own address, never through
 * address 0: that could be the flash when the remap is off. The first
 * 8 KiB of SRAM is free for this (docs/spec/02-boot-and-memory.md, 2.2).
 */
void vectors_install(void)
{
    volatile uint32_t *dst = SRAM_BASE;
    const uint32_t    *src = vectors_template;

    while(src < vectors_template_end) *dst++ = *src++;

    if(!sram_is_remapped()) MC_RCR = MC_RCR_RCB;
}
