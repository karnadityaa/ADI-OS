#ifndef IRQ_H
#define IRQ_H

#include <stdint.h>
#include <stdbool.h>

#include "interrupts.h"

#define IRQ_COUNT 16
#define IRQ_VECTOR_BASE 32

typedef void (*irq_handler_t)(struct interrupt_frame *frame);

void irq_init(void);

bool irq_register_handler(uint8_t irq, irq_handler_t handler);

void irq_dispatch(struct interrupt_frame *frame);

#endif
