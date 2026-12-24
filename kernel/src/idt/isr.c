
#include "interrupts.h"

static const char *exception_names[32] =
{
    "Division By Zero",
    "Debug",
    "Non-Maskable Interrupt",
    "Breakpoint",
    "Overflow",
    "Bound Range Exceeded",
    "Invalid Opcode",
    "Device Not Available",
    "Double Fault",
    "Coprocessor Segment Overrun",
    "Invalid TSS",
    "Segment Not Present",
    "Stack-Segment Fault",
    "General Protection Fault",
    "Page Fault",
    "Reserved",
    "x87 Floating Point Exception",
    "Alignment Check",
    "Machine Check",
    "SIMD Floating Point Exception",
    "Virtualization Exception",
    "Control Protection Exception",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Hypervisor Injection Exception",
    "VMM Communication Exception",
    "Security Exception",
    "Reserved"
};

volatile uint64_t last_exception_vector = 0;
volatile uint64_t last_exception_error = 0;

volatile const char *last_exception_name = "None";

static inline void outb(uint16_t port, uint8_t v) {
    __asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t v;
    __asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static void serial_putc(char c) {
    while (!(inb(0x3FD) & 0x20)) { }
    outb(0x3F8, (uint8_t)c);
}
static void serial_print(const char *s) {
    while (*s) serial_putc(*s++);
}
static void serial_field(const char *name, uint64_t v) {
    serial_print(name);
    for (int shift = 60; shift >= 0; shift -= 4)
        serial_putc("0123456789ABCDEF"[(v >> shift) & 0xF]);
    serial_print("\r\n");
}

void isr_handler(struct interrupt_frame *frame)
{
    uint64_t cr2;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));

    last_exception_vector = frame->vector;
    last_exception_error = frame->error_code;

    if (frame->vector < 32)
    {
        last_exception_name = exception_names[frame->vector];
    }

    serial_print("\r\nKERNEL EXCEPTION: ");
    serial_print(frame->vector < 32 ? exception_names[frame->vector] : "Unknown");
    serial_print("\r\n");
    serial_field("vector ", frame->vector);
    serial_field("error  ", frame->error_code);
    serial_field("rip    ", frame->rip);
    serial_field("cr2    ", cr2);   // only meaningful for page faults

    for (;;)
    {
        __asm__ volatile ("cli; hlt");
    }
}