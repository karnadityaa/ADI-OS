#ifndef SPINLOCK_H
#define SPINLOCK_H

#include <stdint.h>

#include "scheduler/irqlock.h"

/*
 * Atomic spinlock.
 * Interrupts are disabled while held to prevent
 * same-CPU interrupt reentrancy deadlocks.
 */
typedef struct
{
    uint32_t value;
} spinlock_t;

#define SPINLOCK_INIT { .value = 0 }

/*
 * Initialize before the lock is used concurrently.
 */
static inline void spinlock_init(spinlock_t *lock)
{
    __atomic_store_n(&lock->value, 0, __ATOMIC_RELAXED);
}

/*
 * Disable local interrupts and acquire the lock.
 * Returns the original interrupt flags.
 */
static inline uint64_t spinlock_lock_irqsave(spinlock_t *lock)
{
    uint64_t flags = irq_save();

    /* Test-and-test-and-set to reduce unnecessary writes. */
    for (;;)
    {
        while (__atomic_load_n(&lock->value, __ATOMIC_RELAXED))
        {
            __asm__ volatile ("pause" ::: "memory");
        }

        if (!__atomic_exchange_n(
                &lock->value,
                1,
                __ATOMIC_ACQUIRE))
        {
            break;
        }
    }

    return flags;
}

/*
 * Release the lock and restore the original
 * interrupt state.
 */
static inline void spinlock_unlock_irqrestore(
    spinlock_t *lock,
    uint64_t flags
)
{
    __atomic_store_n(&lock->value, 0, __ATOMIC_RELEASE);
    irq_restore(flags);
}

#endif
