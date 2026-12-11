/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_AIC_H
#define MAAT_REG_AIC_H

#include <stddef.h>
#include <stdint.h>

/* AT91SAM7S256 Advanced Interrupt Controller. 32 sources (0..31). */

#define AIC_NUM_SOURCES 32u

typedef struct
{
    uint32_t AIC_SMR[AIC_NUM_SOURCES]; /* 0x000 Source mode */
    uint32_t AIC_SVR[AIC_NUM_SOURCES]; /* 0x080 Source vector */
    uint32_t AIC_IVR;                 /* 0x100 IRQ vector */
    uint32_t AIC_FVR;                 /* 0x104 FIQ vector */
    uint32_t AIC_ISR;                 /* 0x108 Interrupt status */
    uint32_t AIC_IPR;                 /* 0x10C Interrupt pending */
    uint32_t AIC_IMR;                 /* 0x110 Interrupt mask */
    uint32_t AIC_CISR;                /* 0x114 Core interrupt status */
    uint32_t reserved0[2];
    uint32_t AIC_IECR;                /* 0x120 Interrupt enable command */
    uint32_t AIC_IDCR;                /* 0x124 Interrupt disable command */
    uint32_t AIC_ICCR;                /* 0x128 Interrupt clear command */
    uint32_t AIC_ISCR;                /* 0x12C Interrupt set command */
    uint32_t AIC_EOICR;               /* 0x130 End of interrupt command */
    uint32_t AIC_SPU;                 /* 0x134 Spurious vector */
    uint32_t AIC_DCR;                 /* 0x138 Debug control */
    uint32_t reserved1;
    uint32_t AIC_FFER;                /* 0x140 Fast forcing enable */
    uint32_t AIC_FFDR;                /* 0x144 Fast forcing disable */
    uint32_t AIC_FFSR;                /* 0x148 Fast forcing status */
} aic_regs_t;

#define AIC ((volatile aic_regs_t *)0xFFFFF000U)

/* AIC_SMR fields */
#define AIC_SMR_PRIOR(p)      ((p) & 0x7u)
/* Internal sources: level or edge. External sources (FIQ, IRQ0, IRQ1):
 * low level, falling edge, high level or rising edge. */
#define AIC_SRCTYPE_INT_LEVEL_SENSITIVE (0u << 5)
#define AIC_SRCTYPE_INT_EDGE_TRIGGERED  (1u << 5)
#define AIC_SRCTYPE_EXT_LOW_LEVEL       (0u << 5)
#define AIC_SRCTYPE_EXT_NEGATIVE_EDGE   (1u << 5)
#define AIC_SRCTYPE_EXT_HIGH_LEVEL      (2u << 5)
#define AIC_SRCTYPE_EXT_POSITIVE_EDGE   (3u << 5)

/* Interrupt source IDs used by Maat (subset; matches reg_pmc.h PID_*). */
#define AIC_SRC_FIQ  0u
#define AIC_SRC_PIOA 2u
#define AIC_SRC_UDP  11u
#define AIC_SRC_TC0  12u
#define AIC_SRC_TC1  13u
#define AIC_SRC_TC2  14u
#define AIC_SRC_IRQ1 31u

_Static_assert(offsetof(aic_regs_t, AIC_SVR) == 0x80, "AIC_SVR offset");
_Static_assert(offsetof(aic_regs_t, AIC_IVR) == 0x100, "AIC_IVR offset");
_Static_assert(offsetof(aic_regs_t, AIC_IECR) == 0x120, "AIC_IECR offset");
_Static_assert(offsetof(aic_regs_t, AIC_EOICR) == 0x130, "AIC_EOICR offset");
_Static_assert(offsetof(aic_regs_t, AIC_FFER) == 0x140, "AIC_FFER offset");

#endif /* MAAT_REG_AIC_H */
