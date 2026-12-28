
#include "idt.h"
#include "interrupts.h"

#include <stdint.h>

#define IDT_ENTRIES 256
#define KERNEL_CODE_SELECTOR 0x08
#define IDT_INTERRUPT_GATE 0x8E

struct idt_entry
{
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

struct idt_pointer
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[IDT_ENTRIES];

static struct idt_pointer idtr;

extern void *isr_stub_table[49];
extern void isr255(void);

static void idt_set_gate(
    uint8_t vector,
    uintptr_t handler
)
{
    idt[vector].offset_low =
        handler & 0xFFFF;

    idt[vector].selector =
        KERNEL_CODE_SELECTOR;

    idt[vector].ist = 0;

    idt[vector].type_attributes =
        IDT_INTERRUPT_GATE;

    idt[vector].offset_middle =
        (handler >> 16) & 0xFFFF;

    idt[vector].offset_high =
        (handler >> 32) & 0xFFFFFFFF;

    idt[vector].reserved = 0;
}

static inline void idt_load(
    struct idt_pointer *pointer
)
{
    __asm__ volatile (
        "lidt (%0)"
        :
        : "r"(pointer)
        : "memory"
    );
}

void idt_init(void)
{
    // Clear all 256 entries.
    for (int i = 0; i < IDT_ENTRIES; i++)
    {
        idt[i].offset_low = 0;
        idt[i].selector = 0;
        idt[i].ist = 0;
        idt[i].type_attributes = 0;
        idt[i].offset_middle = 0;
        idt[i].offset_high = 0;
        idt[i].reserved = 0;
    }

    // Install CPU exception and hardware interrupt handlers.
    for (int i = 0; i < 49; i++)
    {
        idt_set_gate(
            (uint8_t)i,
            (uintptr_t)isr_stub_table[i]
        );
    }

    idtr.limit = sizeof(idt) - 1;
    idtr.base = (uintptr_t)&idt[0];

    // Double fault runs on its own stack (IST1).
    idt[8].ist = 1;

    // Local APIC spurious vector.
    idt_set_gate(255, (uintptr_t)isr255);

    // Load IDT into CPU.
    idt_load(&idtr);
}
