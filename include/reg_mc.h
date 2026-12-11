/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_MC_H
#define MAAT_REG_MC_H

#include <stdint.h>

/* AT91SAM7S256 Memory Controller: flash wait states (MC_FMR) and the
 * remap command (MC_RCR) that aliases SRAM at 0x0 so Ma'at can install its
 * own exception vector table (docs/spec is silent on this because it is
 * an implementation detail of how Ma'at survives being loaded mid-stream
 * by SAM-BA, not a behavioural requirement). */

#define MC_RCR (*(volatile uint32_t *)0xFFFFFF00U)
#define MC_ASR (*(volatile uint32_t *)0xFFFFFF04U)
#define MC_AASR (*(volatile uint32_t *)0xFFFFFF08U)
#define MC_FMR (*(volatile uint32_t *)0xFFFFFF60U)

#define MC_RCR_RCB (1u << 0) /* Remap command bit */

#define MC_FMR_FWS(n) (((n) & 0xFu) << 8)    /* Flash wait states */
#define MC_FMR_FMCN(n) (((n) & 0xFFu) << 16) /* Flash microsecond cycle number */

#endif /* MAAT_REG_MC_H */
