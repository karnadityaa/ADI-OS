#ifndef TIMEKEEPING_H
#define TIMEKEEPING_H

#include <stdint.h>

// Returns milliseconds elapsed since the Local APIC timer started.
uint64_t uptime_ms(void);

// Sleeps for at least the requested number of milliseconds.
// Requires interrupts to be enabled.
void sleep_ms(uint64_t milliseconds);

#endif
