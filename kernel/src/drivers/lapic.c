#include "lapic.h"

#include "memory/vmm.h"

#define IA32_APIC_BASE_MSR  0x1B

#define APIC_ENABLE_BIT     (1ULL << 11)
#define APIC_X2APIC_BIT     (1ULL << 10)

#define APIC_PHYSICAL_MASK  0x0000000FFFFFF000ULL

#define LAPIC_VIRTUAL_BASE  0x0000500000000000ULL

#define LAPIC_LINT0         0x350

#define LAPIC_MMIO_FLAGS    0x1BULL

#define LAPIC_EOI 0x0B0

static volatile uint32_t *lapic_base = 0;

/*
 * Read a Model-Specific Register.
 */
static uint64_t lapic_read_msr(uint32_t msr)
{
    uint32_t low;
    uint32_t high;

    __asm__ volatile (
        "rdmsr"
        : "=a"(low), "=d"(high)
        : "c"(msr)
    );

    return ((uint64_t)high << 32) | low;
}

/*
 * Initialize the Local APIC.
 */
bool lapic_init(void)
{
    if (!vmm_is_initialized()) {
        return false;
    }

    // Read IA32_APIC_BASE.
    uint64_t apic_msr = lapic_read_msr(IA32_APIC_BASE_MSR);

    // Verify that the Local APIC is enabled.
    if ((apic_msr & APIC_ENABLE_BIT) == 0) {
        return false;
    }

    // We currently support xAPIC mode, not x2APIC.
    if ((apic_msr & APIC_X2APIC_BIT) != 0) {
        return false;
    }

    // Extract the physical MMIO address.
    uint64_t apic_physical_base =
        apic_msr & APIC_PHYSICAL_MASK;

    // Map the Local APIC MMIO page.
    if (!vmm_map_page(
            LAPIC_VIRTUAL_BASE,
            apic_physical_base,
            LAPIC_MMIO_FLAGS))
    {
        return false;
    }

    lapic_base =
        (volatile uint32_t *)(uintptr_t)LAPIC_VIRTUAL_BASE;

    // Configure LINT0 for ExtINT delivery.
    uint32_t lint0_value = lapic_read(LAPIC_LINT0);

    // Clear the mask bit while preserving other settings.
    lint0_value &= ~(1U << 16);

    lapic_write(LAPIC_LINT0, lint0_value);

    __asm__ volatile ("mfence" ::: "memory");

    return true;
}

/*
 * Read a Local APIC register.
 */
uint32_t lapic_read(uint32_t offset)
{
    if (lapic_base == 0) {
        return 0;
    }

    return lapic_base[offset / sizeof(uint32_t)];
}

/*
 * Write a Local APIC register.
 */
void lapic_write(uint32_t offset, uint32_t value)
{
    if (lapic_base == 0) {
        return;
    }

    lapic_base[offset / sizeof(uint32_t)] = value;
}

/*
 * Send End Of Interrupt to the Local APIC.
 */
void lapic_send_eoi(void)
{
    lapic_write(LAPIC_EOI, 0);
}
