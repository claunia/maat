/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_WDT_H
#define MAAT_REG_WDT_H

#include <stdint.h>

/* AT91SAM7S256 Watchdog Timer. WDT_MR is write-once: whatever reset left
 * it as, it can only be programmed by Maat a single time at start-up
 * (docs/spec/02-boot-and-memory.md, 2.1: "disable the watchdog, it may be
 * running from reset"). */

typedef struct
{
    uint32_t WDT_CR; /* 0x00 Control (write-only) */
    uint32_t WDT_MR; /* 0x04 Mode (write-once) */
    uint32_t WDT_SR; /* 0x08 Status */
} wdt_regs_t;

#define WDT ((volatile wdt_regs_t *)0xFFFFFD40U)

#define WDT_CR_KEY   0xA5000000u
#define WDT_CR_WDRSTT (1u << 0)

#define WDT_MR_WDDIS (1u << 15)

#endif /* MAAT_REG_WDT_H */
