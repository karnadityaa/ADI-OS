#include "gdt.h"

#include <stdint.h>

#define TSS_SELECTOR 0x18
#define DF_STACK_SIZE 16384

struct gdt_pointer
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

struct tss
{
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

// 0x00 = Null descriptor
// 0x08 = Kernel code
// 0x10 = Kernel data
// 0x18 = TSS (takes two slots)
static uint64_t gdt_entries[5] =
{
    0x0000000000000000ULL,
    0x00AF9A000000FFFFULL,
    0x00CF92000000FFFFULL
};

static struct gdt_pointer gdtr;
static struct tss tss;

__attribute__((aligned(16)))
static uint8_t double_fault_stack[DF_STACK_SIZE];

extern void gdt_flush(struct gdt_pointer *pointer);

void gdt_init(void)
{
    // IST1: stacks grow down, so point at the top.
    tss.ist[0] = (uint64_t)(uintptr_t)(double_fault_stack + DF_STACK_SIZE);
    tss.iomap_base = sizeof(tss);    // no I/O bitmap

    uint64_t base = (uint64_t)(uintptr_t)&tss;
    uint64_t limit = sizeof(tss) - 1;

    gdt_entries[3] =
        (limit & 0xFFFF) |
        ((base & 0xFFFFFF) << 16) |
        (0x89ULL << 40) |            // present, available 64-bit TSS
        (((limit >> 16) & 0xF) << 48) |
        (((base >> 24) & 0xFF) << 56);
    gdt_entries[4] = base >> 32;

    gdtr.limit = sizeof(gdt_entries) - 1;
    gdtr.base = (uint64_t)(uintptr_t)&gdt_entries;

    gdt_flush(&gdtr);

    __asm__ volatile ("ltr %0" : : "r"((uint16_t)TSS_SELECTOR));
}