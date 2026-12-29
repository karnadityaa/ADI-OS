#include "timekeeping.h"
#include <stddef.h>
#include "../drivers/lapic_timer.h"
#include "../scheduler/sched.h"

#include <stdint.h>

#define TIMER_FREQUENCY_HZ 100ULL
#define TIMER_TICK_MS      (1000ULL / TIMER_FREQUENCY_HZ)

uint64_t uptime_ms(void) {
    return lapic_timer_get_ticks() * TIMER_TICK_MS;
}

void sleep_ms(uint64_t milliseconds) {
    if (milliseconds == 0) {
        return;
    }

    // Round up so the requested duration is never shortened.
    uint64_t required_ticks =
        milliseconds / TIMER_TICK_MS +
        (milliseconds % TIMER_TICK_MS != 0) +
        1;  // the current tick is already partly over

    // Inside a task, let other tasks run while we wait.
    if (scheduler_get_current() != TASK_INVALID_ID) {
        scheduler_sleep_current(required_ticks);
        return;
    }

    uint64_t start_ticks = lapic_timer_get_ticks();

    // Use HLT to let the CPU sleep until an interrupt wakes it.
    // This function requires interrupts to be enabled.
    while ((lapic_timer_get_ticks() - start_ticks) < required_ticks) {
        __asm__ volatile ("hlt" ::: "memory");
    }
}
