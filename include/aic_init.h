/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_AIC_INIT_H
#define MAAT_AIC_INIT_H

void aic_init(void);

/* Registers a handler for an IRQ-routed source: AIC_SVR[source] = handler,
 * AIC_SMR[source] = priority/mode, then enables it. Called by each
 * driver's own init function (tc_tick_init(), usb/udp_core_init(), ...)
 * rather than aic_init() knowing about every peripheral. */
void aic_configure_irq(unsigned source, unsigned priority, void (*handler)(void));

#endif /* MAAT_AIC_INIT_H */
