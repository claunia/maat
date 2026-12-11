/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_PMC_H
#define MAAT_REG_PMC_H

#include <stddef.h>
#include <stdint.h>

/* AT91SAM7S256 Power Management Controller (datasheet Atmel doc6175, PMC chapter). */

typedef struct
{
    uint32_t PMC_SCER;   /* 0x00 System clock enable */
    uint32_t PMC_SCDR;   /* 0x04 System clock disable */
    uint32_t PMC_SCSR;   /* 0x08 System clock status */
    uint32_t reserved0;
    uint32_t PMC_PCER;   /* 0x10 Peripheral clock enable */
    uint32_t PMC_PCDR;   /* 0x14 Peripheral clock disable */
    uint32_t PMC_PCSR;   /* 0x18 Peripheral clock status */
    uint32_t reserved1;
    uint32_t CKGR_MOR;   /* 0x20 Main oscillator register */
    uint32_t CKGR_MCFR;  /* 0x24 Main clock frequency register */
    uint32_t reserved2;
    uint32_t CKGR_PLLR;  /* 0x2C PLL register */
    uint32_t PMC_MCKR;   /* 0x30 Master clock register */
    uint32_t reserved3[3];
    uint32_t PMC_PCK0;   /* 0x40 Programmable clock 0 */
    uint32_t PMC_PCK1;   /* 0x44 Programmable clock 1 */
    uint32_t PMC_PCK2;   /* 0x48 Programmable clock 2 */
    uint32_t reserved4[5];
    uint32_t PMC_IER;    /* 0x60 Interrupt enable */
    uint32_t PMC_IDR;    /* 0x64 Interrupt disable */
    uint32_t PMC_SR;     /* 0x68 Status */
    uint32_t PMC_IMR;    /* 0x6C Interrupt mask */
} pmc_regs_t;

#define PMC ((volatile pmc_regs_t *)0xFFFFFC00U)

/* PMC_SCER / PMC_SCDR / PMC_SCSR bits */
#define PMC_SCER_UDP (1u << 7) /* USB device port clock (UDPCK) */

/* CKGR_MOR fields */
#define CKGR_MOR_MOSCEN      (1u << 0)
#define CKGR_MOR_OSCBYPASS   (1u << 1)
#define CKGR_MOR_OSCOUNT(n)  (((n) & 0xFFu) << 8)

/* PMC_SR / status bits */
#define PMC_SR_MOSCS   (1u << 0)
#define PMC_SR_LOCK    (1u << 2)
#define PMC_SR_MCKRDY  (1u << 3)

/* CKGR_PLLR fields */
#define CKGR_PLLR_DIV(n)      ((n) & 0xFFu)
#define CKGR_PLLR_PLLCOUNT(n) (((n) & 0x3Fu) << 8)
#define CKGR_PLLR_MUL(n)      (((n) & 0x7FFu) << 16)
#define CKGR_PLLR_USBDIV(n)   (((n) & 0x3u) << 28)

/* PMC_MCKR fields */
#define PMC_MCKR_CSS_MASK     3u
#define PMC_MCKR_CSS_SLOW     0u
#define PMC_MCKR_CSS_MAIN     1u
#define PMC_MCKR_CSS_PLL      3u
#define PMC_MCKR_PRES_CLK     (0u << 2)
#define PMC_MCKR_PRES_CLK_2   (1u << 2)
#define PMC_MCKR_PRES_CLK_4   (2u << 2)

/* Peripheral IDs used by Maat (AT91SAM7S256 peripheral identifiers table). */
#define PID_PIOA 2u
#define PID_UDP  11u
#define PID_TC0  12u
#define PID_TC1  13u
#define PID_TC2  14u

_Static_assert(offsetof(pmc_regs_t, CKGR_MOR) == 0x20, "CKGR_MOR offset");
_Static_assert(offsetof(pmc_regs_t, CKGR_PLLR) == 0x2C, "CKGR_PLLR offset");
_Static_assert(offsetof(pmc_regs_t, PMC_MCKR) == 0x30, "PMC_MCKR offset");
_Static_assert(offsetof(pmc_regs_t, PMC_IER) == 0x60, "PMC_IER offset");
_Static_assert(offsetof(pmc_regs_t, PMC_SR) == 0x68, "PMC_SR offset");

#endif /* MAAT_REG_PMC_H */
