/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_UDP_H
#define MAAT_REG_UDP_H

#include <stddef.h>
#include <stdint.h>

/* AT91SAM7S256 USB Device Port. Endpoints 0-3; EP1 and EP2 are dual-banked
 * (docs/spec/03-usb.md). */

#define UDP_NUM_ENDPOINTS 4u

typedef struct
{
    uint32_t UDP_FRM_NUM;           /* 0x00 Frame number */
    uint32_t UDP_GLB_STAT;          /* 0x04 Global state */
    uint32_t UDP_FADDR;             /* 0x08 Function address */
    uint32_t reserved0;
    uint32_t UDP_IER;               /* 0x10 Interrupt enable */
    uint32_t UDP_IDR;               /* 0x14 Interrupt disable */
    uint32_t UDP_IMR;               /* 0x18 Interrupt mask */
    uint32_t UDP_ISR;               /* 0x1C Interrupt status */
    uint32_t UDP_ICR;               /* 0x20 Interrupt clear */
    uint32_t reserved1;
    uint32_t UDP_RST_EP;            /* 0x28 Reset endpoint */
    uint32_t reserved2;
    uint32_t UDP_CSR[UDP_NUM_ENDPOINTS]; /* 0x30 Endpoint control/status */
    uint32_t reserved3[4];
    uint32_t UDP_FDR[UDP_NUM_ENDPOINTS]; /* 0x50 Endpoint FIFO data */
    uint32_t reserved4[5];
    uint32_t UDP_TXVC;              /* 0x74 Transceiver control */
} udp_regs_t;

#define UDP ((volatile udp_regs_t *)0xFFFB0000U)

/* UDP_GLB_STAT */
#define UDP_GLB_STAT_FADDEN (1u << 0)
#define UDP_GLB_STAT_CONFG  (1u << 1)
#define UDP_GLB_STAT_ESR    (1u << 2)
#define UDP_GLB_STAT_RSMINPR (1u << 3)
#define UDP_GLB_STAT_RMWUPE (1u << 4)

/* UDP_FADDR */
#define UDP_FADDR_FEN   (1u << 8)

/* UDP_IER / UDP_IDR / UDP_IMR / UDP_ISR / UDP_ICR bits */
#define UDP_INT_EP0    (1u << 0)
#define UDP_INT_EP1    (1u << 1)
#define UDP_INT_EP2    (1u << 2)
#define UDP_INT_EP3    (1u << 3)
#define UDP_ISR_RXSUSP   (1u << 8)
#define UDP_ISR_RXRSM    (1u << 9)
#define UDP_ISR_EXTRSM   (1u << 10)
#define UDP_ISR_SOFINT   (1u << 11)
#define UDP_ISR_ENDBUSRES (1u << 12)
#define UDP_ISR_WAKEUP   (1u << 13)

/* UDP_RST_EP */
#define UDP_RST_EP_BIT(ep) (1u << (ep))

/* UDP_CSR[ep] fields */
#define UDP_CSR_TXCOMP     (1u << 0)
#define UDP_CSR_RX_DATA_BK0 (1u << 1)
#define UDP_CSR_RXSETUP    (1u << 2)
#define UDP_CSR_STALLSENT  (1u << 3)
#define UDP_CSR_TXPKTRDY   (1u << 4)
#define UDP_CSR_FORCESTALL (1u << 5)
#define UDP_CSR_RX_DATA_BK1 (1u << 6)
#define UDP_CSR_DIR        (1u << 7)
#define UDP_CSR_EPTYPE_CTRL        (0u << 8)
#define UDP_CSR_EPTYPE_ISO_OUT     (1u << 8)
#define UDP_CSR_EPTYPE_BULK_OUT    (2u << 8)
#define UDP_CSR_EPTYPE_INT_OUT     (3u << 8)
#define UDP_CSR_EPTYPE_ISO_IN      (5u << 8)
#define UDP_CSR_EPTYPE_BULK_IN     (6u << 8)
#define UDP_CSR_EPTYPE_INT_IN      (7u << 8)
#define UDP_CSR_DTGLE      (1u << 11)
#define UDP_CSR_EPEDS      (1u << 15)
#define UDP_CSR_RXBYTECNT_SHIFT 16

/* UDP_TXVC */
#define UDP_TXVC_TXVDIS (1u << 8)
#define UDP_TXVC_PUON   (1u << 9)

_Static_assert(offsetof(udp_regs_t, UDP_ISR) == 0x1C, "UDP_ISR offset");
_Static_assert(offsetof(udp_regs_t, UDP_RST_EP) == 0x28, "UDP_RST_EP offset");
_Static_assert(offsetof(udp_regs_t, UDP_CSR) == 0x30, "UDP_CSR offset");
_Static_assert(offsetof(udp_regs_t, UDP_FDR) == 0x50, "UDP_FDR offset");
_Static_assert(offsetof(udp_regs_t, UDP_TXVC) == 0x74, "UDP_TXVC offset");

#endif /* MAAT_REG_UDP_H */
