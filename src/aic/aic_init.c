/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdint.h>

#include "aic_init.h"
#include "reg_aic.h"

static void spurious_handler(void)
{
    /* Nothing Maat can usefully do about a spurious interrupt beyond not
     * treating it as a real one; returning leaves AIC_EOICR to the IRQ
     * wrapper in startup.S as normal. */
}

void aic_init(void)
{
    unsigned i;

    for(i = 0; i < AIC_NUM_SOURCES; i++)
    {
        AIC->AIC_IDCR = 1u << i;
        AIC->AIC_SVR[i] = (uint32_t)(uintptr_t)spurious_handler;
        AIC->AIC_SMR[i] = AIC_SMR_PRIOR(0);
    }

    AIC->AIC_SPU = (uint32_t)(uintptr_t)spurious_handler;
}

void aic_configure_irq(unsigned source, unsigned priority, void (*handler)(void))
{
    AIC->AIC_IDCR = 1u << source;
    AIC->AIC_SVR[source] = (uint32_t)(uintptr_t)handler;
    AIC->AIC_SMR[source] = AIC_SMR_PRIOR(priority) | AIC_SRCTYPE_INT_LEVEL_SENSITIVE;
    AIC->AIC_IECR = 1u << source;
}
