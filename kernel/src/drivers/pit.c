#include "pit.h"

#include "idt/irq.h"
#include "drivers/pic.h"

#include <stdint.h>

#define PIT_CHANNEL_0  0x40
#define PIT_COMMAND    0x43

#define PIT_BASE_FREQUENCY 1193182U

static volatile uint64_t ticks = 0;

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile (
        "outb %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;

    __asm__ volatile (
        "inb %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}

static void pit_irq_handler(struct interrupt_frame *frame)
{
    (void)frame;
    ticks++;
}

void pit_init(uint32_t frequency)
{
    if (frequency == 0)
        return;

    uint32_t divisor = PIT_BASE_FREQUENCY / frequency;

    if (divisor == 0)
        divisor = 1;

    if (divisor > 65535)
        divisor = 65535;

    // Register the IRQ0 handler.
    if (!irq_register_handler(0, pit_irq_handler))
        return;

    // Configure channel 0:
    // Channel 0, access mode low/high byte,
    // square wave generator, binary mode.
    outb(PIT_COMMAND, 0x36);

    // Send divisor, low byte first.
    outb(PIT_CHANNEL_0, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL_0, (uint8_t)((divisor >> 8) & 0xFF));

    // Unmask IRQ0.
    pic_clear_mask(0);
}

uint16_t pit_read_counter(void)
{
    uint8_t low;
    uint8_t high;

    // Latch channel 0's current count.
    outb(PIT_COMMAND, 0x00);

    // Read low byte first, then high byte.
    low = inb(PIT_CHANNEL_0);
    high = inb(PIT_CHANNEL_0);

    return ((uint16_t)high << 8) | low;
}

uint64_t pit_get_ticks(void)
{
    return ticks;
}
