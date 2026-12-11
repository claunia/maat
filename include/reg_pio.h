/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_PIO_H
#define MAAT_REG_PIO_H

#include <stddef.h>
#include <stdint.h>

/* AT91SAM7S256 PIO Controller A (only PIO controller on this part). */

typedef struct
{
    uint32_t PIO_PER;    /* 0x00 PIO enable */
    uint32_t PIO_PDR;    /* 0x04 PIO disable */
    uint32_t PIO_PSR;    /* 0x08 PIO status */
    uint32_t reserved0;
    uint32_t PIO_OER;    /* 0x10 Output enable */
    uint32_t PIO_ODR;    /* 0x14 Output disable */
    uint32_t PIO_OSR;    /* 0x18 Output status */
    uint32_t reserved1;
    uint32_t PIO_IFER;   /* 0x20 Input filter enable */
    uint32_t PIO_IFDR;   /* 0x24 Input filter disable */
    uint32_t PIO_IFSR;   /* 0x28 Input filter status */
    uint32_t reserved2;
    uint32_t PIO_SODR;   /* 0x30 Set output data */
    uint32_t PIO_CODR;   /* 0x34 Clear output data */
    uint32_t PIO_ODSR;   /* 0x38 Output data status */
    uint32_t PIO_PDSR;   /* 0x3C Pin data status */
    uint32_t PIO_IER;    /* 0x40 Interrupt enable */
    uint32_t PIO_IDR;    /* 0x44 Interrupt disable */
    uint32_t PIO_IMR;    /* 0x48 Interrupt mask */
    uint32_t PIO_ISR;    /* 0x4C Interrupt status */
    uint32_t PIO_MDER;   /* 0x50 Multi-driver enable */
    uint32_t PIO_MDDR;   /* 0x54 Multi-driver disable */
    uint32_t PIO_MDSR;   /* 0x58 Multi-driver status */
    uint32_t reserved3;
    uint32_t PIO_PPUDR;  /* 0x60 Pull-up disable */
    uint32_t PIO_PPUER;  /* 0x64 Pull-up enable */
    uint32_t PIO_PPUSR;  /* 0x68 Pull-up status */
    uint32_t reserved4;
    uint32_t PIO_ASR;    /* 0x70 Peripheral A select */
    uint32_t PIO_BSR;    /* 0x74 Peripheral B select */
    uint32_t PIO_ABSR;   /* 0x78 AB select status */
    uint32_t reserved5[9];
    uint32_t PIO_OWER;   /* 0xA0 Output write enable */
    uint32_t PIO_OWDR;   /* 0xA4 Output write disable */
    uint32_t PIO_OWSR;   /* 0xA8 Output write status */
} pio_regs_t;

#define PIOA ((volatile pio_regs_t *)0xFFFFF400U)

_Static_assert(offsetof(pio_regs_t, PIO_OER) == 0x10, "PIO_OER offset");
_Static_assert(offsetof(pio_regs_t, PIO_SODR) == 0x30, "PIO_SODR offset");
_Static_assert(offsetof(pio_regs_t, PIO_PDSR) == 0x3C, "PIO_PDSR offset");
_Static_assert(offsetof(pio_regs_t, PIO_ISR) == 0x4C, "PIO_ISR offset");
_Static_assert(offsetof(pio_regs_t, PIO_PPUER) == 0x64, "PIO_PPUER offset");
_Static_assert(offsetof(pio_regs_t, PIO_BSR) == 0x74, "PIO_BSR offset");
_Static_assert(offsetof(pio_regs_t, PIO_OWER) == 0xA0, "PIO_OWER offset");

#endif /* MAAT_REG_PIO_H */
