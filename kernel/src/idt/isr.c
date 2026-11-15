
#include "interrupts.h"
#include "framebuffer.h"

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
    {
        last_exception_name = exception_names[frame->vector];
    }

    // Visual confirmation: invalid opcode = vector 6
    if (frame->vector == 6)
    {
        fb_draw_rect(20, 20, 40, 40, 255, 0, 0);
    }

    for (;;)
    {
        __asm__ volatile ("cli; hlt");
    }
}