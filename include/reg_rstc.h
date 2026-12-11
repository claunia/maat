/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_RSTC_H
#define MAAT_REG_RSTC_H

#include <stdint.h>

/* AT91SAM7S256 Reset Controller. Used for the mandatory return-to-SAM-BA
 * path (docs/spec/02-boot-and-memory.md, 2.4). */

typedef struct
{
    uint32_t RSTC_CR; /* 0x00 Control (write-only) */
    uint32_t RSTC_SR; /* 0x04 Status */
    uint32_t RSTC_MR; /* 0x08 Mode */
} rstc_regs_t;

#define RSTC ((volatile rstc_regs_t *)0xFFFFFD00U)

#define RSTC_KEY            0xA5000000u
#define RSTC_CR_PROCRST     (1u << 0)
#define RSTC_CR_PERRST      (1u << 2)
#define RSTC_CR_EXTRST      (1u << 3)

#endif /* MAAT_REG_RSTC_H */
