/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_REG_TC_H
#define MAAT_REG_TC_H

#include <stdint.h>

/* AT91SAM7S256 Timer/Counter channel. TC0, TC1 and TC2 share this layout,
 * each at its own base address; TC2's TIOA input is PA26 (flux capture,
 * not configured in this pass). Maat uses one channel (tc_tick.c) for a
 * millisecond tick. */

typedef struct
{
    uint32_t TC_CCR;   /* 0x00 Channel control */
    uint32_t TC_CMR;   /* 0x04 Channel mode */
    uint32_t reserved0[2];
    uint32_t TC_CV;    /* 0x10 Counter value */
    uint32_t TC_RA;    /* 0x14 Register A */
    uint32_t TC_RB;    /* 0x18 Register B */
    uint32_t TC_RC;    /* 0x1C Register C */
    uint32_t TC_SR;    /* 0x20 Status */
    uint32_t TC_IER;   /* 0x24 Interrupt enable */
    uint32_t TC_IDR;   /* 0x28 Interrupt disable */
    uint32_t TC_IMR;   /* 0x2C Interrupt mask */
} tc_channel_t;

#define TC0 ((tc_channel_t *)0xFFFA0000U)
#define TC1 ((tc_channel_t *)0xFFFA0040U)
#define TC2 ((tc_channel_t *)0xFFFA0080U)

/* TC_BMR / TC block control register, shared by the three channels. */
#define TC_BCR (*(volatile uint32_t *)0xFFFA00C0U)
#define TC_BMR (*(volatile uint32_t *)0xFFFA00C4U)

/* TC_CCR fields */
#define TC_CCR_CLKEN  (1u << 0)
#define TC_CCR_CLKDIS (1u << 1)
#define TC_CCR_SWTRG  (1u << 2)

/* TC_CMR fields (waveform mode, used by tc_tick.c) */
#define TC_CMR_TCCLKS_MCK2    0u /* TIMER_CLOCK1 = MCK / 2 */
#define TC_CMR_TCCLKS_MCK8    1u /* TIMER_CLOCK2 = MCK / 8 */
#define TC_CMR_TCCLKS_MCK32   2u /* TIMER_CLOCK3 = MCK / 32 */
#define TC_CMR_TCCLKS_MCK128  3u /* TIMER_CLOCK4 = MCK / 128 */
#define TC_CMR_TCCLKS_MCK1024 4u /* TIMER_CLOCK5 = MCK / 1024 */
#define TC_CMR_WAVE           (1u << 15)
#define TC_CMR_WAVSEL_UP_RC   (2u << 13) /* up mode, reset on RC compare */
#define TC_CMR_CPCTRG         (1u << 14) /* RC compare resets the counter */

/* TC_SR / TC_IER / TC_IDR / TC_IMR bits */
#define TC_SR_COVFS  (1u << 0) /* counter overflow */
#define TC_SR_LDRAS  (1u << 1) /* RA loaded */
#define TC_SR_LDRBS  (1u << 2) /* RB loaded */
#define TC_SR_CPAS   (1u << 3) /* RA compare */
#define TC_SR_CPBS   (1u << 4) /* RB compare */
#define TC_SR_CPCS   (1u << 5) /* RC compare */

#endif /* MAAT_REG_TC_H */
