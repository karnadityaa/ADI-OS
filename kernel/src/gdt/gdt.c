
#include "gdt.h"

#include <stdint.h>

// GDT pointer structure.
struct gdt_pointer
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

// GDT entries:
// 0x00 = Null descriptor
// 0x08 = Kernel code
// 0x10 = Kernel data

static uint64_t gdt_entries[3] =
{
    0x0000000000000000ULL,
    0x00AF9A000000FFFFULL,
    0x00CF92000000FFFFULL
};

static struct gdt_pointer gdtr;

extern void gdt_flush(struct gdt_pointer *pointer);

void gdt_init(void)
{
    gdtr.limit = sizeof(gdt_entries) - 1;
    gdtr.base = (uint64_t)(uintptr_t)&gdt_entries;

    gdt_flush(&gdtr);
}

