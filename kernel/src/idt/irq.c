#include "irq.h"

static irq_handler_t irq_handlers[IRQ_COUNT] = { 0 };

void irq_init(void)
{
    for (uint8_t i = 0; i < IRQ_COUNT; i++)
        irq_handlers[i] = 0;
}

bool irq_register_handler(uint8_t irq, irq_handler_t handler)
{
    if (irq >= IRQ_COUNT || handler == 0)
        return false;

    irq_handlers[irq] = handler;

    return true;
}

void irq_dispatch(struct interrupt_frame *frame)
{
    if (frame == 0)
        return;

    if (frame->vector < IRQ_VECTOR_BASE)
        return;

    uint64_t irq = frame->vector - IRQ_VECTOR_BASE;

    if (irq >= IRQ_COUNT)
        return;

    irq_handler_t handler = irq_handlers[irq];

    if (handler != 0)
        handler(frame);
}
