/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "clock_init.h"
#include "reg_mc.h"
#include "reg_pmc.h"
#include "reg_wdt.h"

/*
 * docs/spec/01-hardware.md, 1.2: PLL = 18.432 MHz * 73 / 14 = 96.109714 MHz.
 * The MUL field holds the multiplier minus one. MCK = PLL / 2 =
 * 48.054857 MHz, and the USB clock is PLL / 2 as well (USBDIV = 1).
 */
#define PLL_MUL 72u /* multiplier 73 */
#define PLL_DIV 14u
#define PLL_COUNT 0x3Fu /* PLL start-up time, worst case */

#define MOSC_STARTUP_COUNT 0x40u /* main oscillator start-up time, conservative */

static void wait_for(uint32_t status_bit) { while((PMC->PMC_SR & status_bit) == 0u); }

void clock_init(void)
{
    /* 1. Disable the watchdog. WDT_MR is write-once: if SAM-BA already
     * wrote it, this write is ignored and the watchdog stays as SAM-BA
     * left it (disabled). */
    WDT->WDT_MR = WDT_MR_WDDIS;

    /* 2. Flash wait states for MCK = 48 MHz. Ma'at runs from SRAM and
     * never programs the flash; this only keeps reads of it valid. */
    MC_FMR = MC_FMR_FWS(1) | MC_FMR_FMCN(72);

    /* Main oscillator: enable and wait for it to stabilise. */
    PMC->CKGR_MOR = CKGR_MOR_MOSCEN | CKGR_MOR_OSCOUNT(MOSC_STARTUP_COUNT);
    wait_for(PMC_SR_MOSCS);

    /* SAM-BA normally leaves MCK running from the PLL. Move MCK to the
     * main oscillator before touching the PLL: clock source first, then
     * the prescaler, as the datasheet requires when slowing down. */
    PMC->PMC_MCKR = (PMC->PMC_MCKR & ~PMC_MCKR_CSS_MASK) | PMC_MCKR_CSS_MAIN;
    wait_for(PMC_SR_MCKRDY);
    PMC->PMC_MCKR = PMC_MCKR_CSS_MAIN | PMC_MCKR_PRES_CLK;
    wait_for(PMC_SR_MCKRDY);

    /* PLL at 96.109714 MHz, USB clock = PLL / 2. */
    PMC->CKGR_PLLR =
        CKGR_PLLR_USBDIV(1) | CKGR_PLLR_MUL(PLL_MUL) | CKGR_PLLR_PLLCOUNT(PLL_COUNT) | CKGR_PLLR_DIV(PLL_DIV);
    wait_for(PMC_SR_LOCK);

    /* MCK = PLL / 2: prescaler first, then the clock source, as the
     * datasheet requires when speeding up. */
    PMC->PMC_MCKR = PMC_MCKR_CSS_MAIN | PMC_MCKR_PRES_CLK_2;
    wait_for(PMC_SR_MCKRDY);
    PMC->PMC_MCKR = PMC_MCKR_CSS_PLL | PMC_MCKR_PRES_CLK_2;
    wait_for(PMC_SR_MCKRDY);
}
