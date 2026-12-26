
#include "interrupts.h"
#include "drivers/serial.h"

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

void isr_handler(struct interrupt_frame *frame)
{
    last_exception_vector = frame->vector;
    last_exception_error = frame->error_code;

    if (frame->vector < 32)
        last_exception_name = exception_names[frame->vector];

    serial_print("\r\nKERNEL EXCEPTION: ");
    serial_print(
        frame->vector < 32
            ? exception_names[frame->vector]
            : "Unknown"
    );

    serial_print("\r\nvector: ");
    serial_print_hex(frame->vector);

    serial_print("\r\nerror:  ");
    serial_print_hex(frame->error_code);

    serial_print("\r\nrip:    ");
    serial_print_hex(frame->rip);

    if (frame->vector == 14)
    {
        uint64_t cr2;

        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));

        serial_print("\r\ncr2:    ");
        serial_print_hex(cr2);
    }

    serial_print("\r\n");

    for (;;)
        __asm__ volatile ("cli; hlt");
}