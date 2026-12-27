#include "pic.h"

#include <stdint.h>

#define PIC1_COMMAND  0x20
#define PIC1_DATA     0x21

#define PIC2_COMMAND  0xA0
#define PIC2_DATA     0xA1

#define PIC_EOI       0x20

#define ICW1_INIT     0x10
#define ICW1_ICW4     0x01

#define ICW4_8086     0x01

#define PIC1_OFFSET   0x20
#define PIC2_OFFSET   0x28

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

static inline void io_wait(void)
{
    outb(0x80, 0);
}

void pic_init(void)
{
    // Save the current interrupt masks.
    uint8_t mask1 = inb(PIC1_DATA);
    uint8_t mask2 = inb(PIC2_DATA);

    // Begin PIC initialization.
    outb(PIC1_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();

    outb(PIC2_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();

    // Remap master PIC to vectors 32–39.
    outb(PIC1_DATA, PIC1_OFFSET);
    io_wait();

    // Remap slave PIC to vectors 40–47.
    outb(PIC2_DATA, PIC2_OFFSET);
    io_wait();

    // Tell master PIC that slave is connected to IRQ2.
    outb(PIC1_DATA, 0x04);
    io_wait();

    // Tell slave PIC its cascade identity.
    outb(PIC2_DATA, 0x02);
    io_wait();

    // Set 8086 mode.
    outb(PIC1_DATA, ICW4_8086);
    io_wait();

    outb(PIC2_DATA, ICW4_8086);
    io_wait();

    // Keep all IRQs masked during initial setup.
    (void)mask1;
    (void)mask2;

    outb(PIC1_DATA, 0xFF);
    outb(PIC2_DATA, 0xFF);
}

void pic_send_eoi(uint8_t irq)
{
    if (irq >= 16)
        return;

    // A slave IRQ must also acknowledge the master PIC.
    if (irq >= 8)
        outb(PIC2_COMMAND, PIC_EOI);

    outb(PIC1_COMMAND, PIC_EOI);
}

void pic_set_mask(uint8_t irq)
{
    if (irq >= 16)
        return;

    uint16_t port;
    uint8_t value;

    if (irq < 8)
    {
        port = PIC1_DATA;
    }
    else
    {
        port = PIC2_DATA;
        irq -= 8;
    }

    value = inb(port) | (uint8_t)(1U << irq);
    outb(port, value);
}

void pic_clear_mask(uint8_t irq)
{
    if (irq >= 16)
        return;

    uint16_t port;
    uint8_t value;

    if (irq < 8)
    {
        port = PIC1_DATA;
    }
    else
    {
        port = PIC2_DATA;
        irq -= 8;
    }

    value = inb(port) & (uint8_t)~(1U << irq);
    outb(port, value);
}

uint16_t pic_get_mask(void)
{
    uint8_t master = inb(PIC1_DATA);
    uint8_t slave = inb(PIC2_DATA);

    return ((uint16_t)slave << 8) | master;
}

uint8_t pic_read_irr(void)
{
    outb(PIC1_COMMAND, 0x0A);
    return inb(PIC1_COMMAND);
}

uint8_t pic_read_isr(void)
{
    outb(PIC1_COMMAND, 0x0B);
    return inb(PIC1_COMMAND);
}

uint8_t pic_read_imcr(void)
{
    uint8_t value;

    // Select the IMCR register.
    outb(0x22, 0x70);

    // Read its value.
    value = inb(0x23);

    return value;
}
