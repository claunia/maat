/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdint.h>

#include "reg_mc.h"
#include "vectors.h"

/* Defined in startup.S: the 8-instruction/8-literal vector table template
 * (64 bytes), relocatable as-is since every entry is "ldr pc, [literal]"
 * with position-independent literal addresses. */
extern const uint32_t vectors_template[];
extern const uint32_t vectors_template_end[];

/*
 * Remaps SRAM to the base of the address space and copies the vector
 * table there, so the CPU's fixed-address IRQ (0x18) and FIQ (0x1C)
 * exception vectors become Maat's own. MUST be called with IRQ and FIQ
 * still masked, and before any code relies on either firing -- see
 * src/startup/startup.S for why this is necessary at all.
 */
void vectors_install(void)
{
    uint32_t *dst = (uint32_t *)0x00000000U;
    const uint32_t *src = vectors_template;

    /* Before remap, 0x0 aliases the (read-only) boot ROM: the write loop
     * below would be a no-op (or fault) unless the remap happens first. */
    MC_RCR = MC_RCR_RCB;

    while(src < vectors_template_end)
        *dst++ = *src++;
}
