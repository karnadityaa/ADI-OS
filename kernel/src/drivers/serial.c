#include "serial.h"
#include "sync/spinlock.h"

#include <stdint.h>
#include <stddef.h>

#define COM1 0x3F8

#define SERIAL_DATA       (COM1 + 0)
#define SERIAL_INTERRUPT (COM1 + 1)
#define SERIAL_FIFO      (COM1 + 2)
#define SERIAL_LINE_CTRL (COM1 + 3)
#define SERIAL_MODEM_CTRL (COM1 + 4)
#define SERIAL_LINE_STATUS (COM1 + 5)

#define SERIAL_TIMEOUT 1000000

static bool initialized = false;

/* Protects complete serial output operations. */
static spinlock_t serial_lock = SPINLOCK_INIT;

void serial_panic_unlock(void)
{
    spinlock_init(&serial_lock);
}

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

void serial_init(void)
{
    // Disable UART interrupts.
    outb(SERIAL_INTERRUPT, 0x00);

    // Enable divisor latch access.
    outb(SERIAL_LINE_CTRL, 0x80);

    // Divisor 1 = 115200 baud.
    outb(SERIAL_DATA, 0x01);
    outb(SERIAL_INTERRUPT, 0x00);

    // 8 data bits, no parity, one stop bit.
    outb(SERIAL_LINE_CTRL, 0x03);

    // Enable FIFO, clear buffers.
    outb(SERIAL_FIFO, 0xC7);

    // Enable DTR, RTS and OUT2.
    outb(SERIAL_MODEM_CTRL, 0x0B);

    initialized = true;
}

bool serial_is_initialized(void)
{
    return initialized;
}

/*
 * Internal character output.
 * Caller must already hold serial_lock.
 */
static void serial_putc_locked(char c)
{
    if (!initialized)
        return;

    // Bounded wait for transmitter readiness.
    for (uint32_t i = 0; i < SERIAL_TIMEOUT; i++)
    {
        if (inb(SERIAL_LINE_STATUS) & 0x20)
        {
            outb(SERIAL_DATA, (uint8_t)c);
            return;
        }
    }
}

/*
 * Public single-character output API.
 */
void serial_putc(char c)
{
    uint64_t flags = spinlock_lock_irqsave(&serial_lock);

    serial_putc_locked(c);

    spinlock_unlock_irqrestore(&serial_lock, flags);
}

/*
 * Print a complete string without interleaving
 * with other serial output operations.
 */
void serial_print(const char *str)
{
    if (str == NULL)
        return;

    uint64_t flags = spinlock_lock_irqsave(&serial_lock);

    while (*str)
        serial_putc_locked(*str++);

    spinlock_unlock_irqrestore(&serial_lock, flags);
}

/*
 * Print a complete 64-bit hexadecimal value.
 */
void serial_print_hex(uint64_t value)
{
    static const char digits[] = "0123456789ABCDEF";

    uint64_t flags = spinlock_lock_irqsave(&serial_lock);

    for (int shift = 60; shift >= 0; shift -= 4)
        serial_putc_locked(digits[(value >> shift) & 0xF]);

    spinlock_unlock_irqrestore(&serial_lock, flags);
}
