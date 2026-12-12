/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_CPU_H
#define MAAT_CPU_H

#include <stdint.h>

/* ARM7TDMI interrupt masking. Ma'at's C code runs in ARM state in a
 * privileged mode, so the CPSR can be written directly. */

#define CPU_CPSR_IRQ_MASK 0x80u
#define CPU_CPSR_FIQ_MASK 0x40u

static inline uint32_t cpu_cpsr_get(void)
{
    uint32_t cpsr;

    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));

    return cpsr;
}

static inline void cpu_cpsr_set_control(uint32_t cpsr) { __asm volatile("msr cpsr_c, %0" : : "r"(cpsr)); }

/* Unmasks IRQ. FIQ stays as it is: flux capture owns it. */
static inline void cpu_irq_enable(void) { cpu_cpsr_set_control(cpu_cpsr_get() & ~CPU_CPSR_IRQ_MASK); }

/* Masks IRQ and FIQ, for the paths that never return. */
static inline void cpu_interrupts_disable(void)
{ cpu_cpsr_set_control(cpu_cpsr_get() | CPU_CPSR_IRQ_MASK | CPU_CPSR_FIQ_MASK); }

/* Masks IRQ and returns the previous state for cpu_irq_restore(): for
 * short sections that share state with an IRQ handler. */
static inline uint32_t cpu_irq_save(void)
{
    uint32_t cpsr = cpu_cpsr_get();

    cpu_cpsr_set_control(cpsr | CPU_CPSR_IRQ_MASK);

    return cpsr;
}

static inline void cpu_irq_restore(uint32_t cpsr)
{ cpu_cpsr_set_control((cpu_cpsr_get() & ~CPU_CPSR_IRQ_MASK) | (cpsr & CPU_CPSR_IRQ_MASK)); }

static inline void cpu_fiq_enable(void) { cpu_cpsr_set_control(cpu_cpsr_get() & ~CPU_CPSR_FIQ_MASK); }

static inline void cpu_fiq_disable(void) { cpu_cpsr_set_control(cpu_cpsr_get() | CPU_CPSR_FIQ_MASK); }

#endif /* MAAT_CPU_H */
