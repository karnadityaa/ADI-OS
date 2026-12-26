#ifndef SERIAL_H
#define SERIAL_H

#include <stdint.h>
#include <stdbool.h>

void serial_init(void);
bool serial_is_initialized(void);
void serial_putc(char c);
void serial_print(const char *str);
void serial_print_hex(uint64_t value);

#endif
#include "serial.h"

#include <stdint.h>

#define COM1 0x3F8

#define SERIAL_DATA       (COM1 + 0)
#define SERIAL_INTERRUPT (COM1 + 1)
#define SERIAL_FIFO      (COM1 + 2)
#define SERIAL_LINE_CTRL (COM1 + 3)
#define SERIAL_MODEM_CTRL (COM1 + 4)
#define SERIAL_LINE_STATUS (COM1 + 5)

#define SERIAL_TIMEOUT 1000000

static bool initialized = false;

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

void serial_putc(char c)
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

void serial_print(const char *str)
{
    if (!str)
        return;

    while (*str)
        serial_putc(*str++);
}

void serial_print_hex(uint64_t value)
{
    static const char digits[] = "0123456789ABCDEF";

    for (int shift = 60; shift >= 0; shift -= 4)
        serial_putc(digits[(value >> shift) & 0xF]);
}
