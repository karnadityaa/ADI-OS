#ifndef LAPIC_TIMER_H
#define LAPIC_TIMER_H

#include <stdint.h>
#include <stdbool.h>

#define LAPIC_TIMER_VECTOR 48

bool lapic_timer_init(uint32_t frequency);

uint64_t lapic_timer_get_ticks(void);

void lapic_timer_handler(void);

#endif
