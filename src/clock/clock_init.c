/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "clock_init.h"
#include "reg_mc.h"
#include "reg_pmc.h"
#include "reg_wdt.h"

/*
 * docs/spec/01-hardware.md, 1.2: PLL = 18.432 MHz * 72/14 ~= 96.1097 MHz
 * (MUL field is programmed one less than the multiplier, per the
 * datasheet, so CKGR_PLLR_MUL(71) actually means *72). MCK = PLL / 2 =
 * 48.054857 MHz.
 */
#define PLL_MUL   71u /* programmed value; actual multiplier is 72 */
#define PLL_DIV   14u
#define PLL_COUNT 0x3Fu /* PLL start-up time, worst case */

#define MOSC_STARTUP_COUNT 0x40u /* main oscillator start-up time, conservative */

void clock_init(void)
{
    /* 1. Disable the watchdog. WDT_MR is write-once: whatever reset left
     * it as, this is the only chance to change it. */
    WDT->WDT_MR = WDT_MR_WDDIS;

    /* 2. Flash wait states for MCK = 48 MHz (1 wait state at 3V3,
     * per the datasheet's AC characteristics for this flash). */
    MC_FMR = MC_FMR_FWS(1) | MC_FMR_FMCN(48);

    /* Main oscillator: enable and wait for it to stabilise. */
    PMC->CKGR_MOR = CKGR_MOR_MOSCEN | CKGR_MOR_OSCOUNT(MOSC_STARTUP_COUNT);
    while((PMC->PMC_SR & PMC_SR_MOSCS) == 0u)
        ;

    /* PLL: MUL=72 (programmed as 71), DIV=14 -> 96.1097 MHz. */
    PMC->CKGR_PLLR = CKGR_PLLR_MUL(PLL_MUL) | CKGR_PLLR_DIV(PLL_DIV) | CKGR_PLLR_PLLCOUNT(PLL_COUNT);
    while((PMC->PMC_SR & PMC_SR_LOCK) == 0u)
        ;

    /* MCK = PLL / 2. The datasheet requires selecting the prescaler
     * before switching CSS to PLL when coming from the slow clock, so do
     * this in two writes. */
    PMC->PMC_MCKR = PMC_MCKR_PRES_CLK_2;
    while((PMC->PMC_SR & PMC_SR_MCKRDY) == 0u)
        ;

    PMC->PMC_MCKR = PMC_MCKR_PRES_CLK_2 | PMC_MCKR_CSS_PLL;
    while((PMC->PMC_SR & PMC_SR_MCKRDY) == 0u)
        ;
}
