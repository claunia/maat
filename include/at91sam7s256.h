/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_AT91SAM7S256_H
#define MAAT_AT91SAM7S256_H

/* Aggregate header: pulls in every peripheral register definition Ma'at
 * uses. Include this instead of the individual reg_*.h files from driver
 * code, so new peripherals only need to be added in one place. */

#include "reg_aic.h"
#include "reg_mc.h"
#include "reg_pio.h"
#include "reg_pmc.h"
#include "reg_rstc.h"
#include "reg_tc.h"
#include "reg_udp.h"
#include "reg_wdt.h"

#endif /* MAAT_AT91SAM7S256_H */
