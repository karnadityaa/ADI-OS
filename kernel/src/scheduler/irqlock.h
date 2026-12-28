#ifndef IRQLOCK_H
#define IRQLOCK_H

#include <stdint.h>

// Disable interrupts and return the previous RFLAGS.
static inline uint64_t irq_save(void)
{
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return flags;
}

// Put RFLAGS back, re-enabling interrupts only if they were on.
static inline void irq_restore(uint64_t flags)
{
    __asm__ volatile ("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
}

#endif
