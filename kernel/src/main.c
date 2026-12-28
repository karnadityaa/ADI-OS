#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdnoreturn.h>
#include <limine.h>

#include "framebuffer.h"
#include "bootscreen.h"
#include "gdt/gdt.h"
#include "idt/idt.h"
#include "memory/pmm.h"
#include "memory/vmm.h"
#include "drivers/serial.h"
#include "idt/irq.h"
#include "drivers/pic.h"
#include "drivers/pit.h"
#include "drivers/lapic.h"
#include "drivers/lapic_timer.h"

#define MAX_WIDTH  1920
#define MAX_HEIGHT 1080
#define MAX_PIXELS ((size_t)MAX_WIDTH * MAX_HEIGHT)

#define PAGE_PRESENT  (1ULL << 0)
#define PAGE_SIZE_BIT (1ULL << 7)

#define PAGE_ADDRESS_MASK 0x000FFFFFFFFFF000ULL

static uint32_t boot_base[MAX_PIXELS];
static uint32_t boot_back[MAX_PIXELS];

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] =
    LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] =
    LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] =
    LIMINE_REQUESTS_END_MARKER;


// --------------------------------------------------
// Halt CPU
// --------------------------------------------------

static noreturn void hcf(void)
{
    for (;;)
        asm volatile ("hlt");
}


// --------------------------------------------------
// Convert uint64_t to hexadecimal
// --------------------------------------------------

static void uint64_to_hex(uint64_t value, char *buffer)
{
    const char digits[] = "0123456789ABCDEF";

    buffer[0] = '0';
    buffer[1] = 'x';

    for (int i = 0; i < 16; i++) {
        unsigned shift = (unsigned)(15 - i) * 4;
        buffer[2 + i] = digits[(value >> shift) & 0xF];
    }

    buffer[18] = '\0';
}


// --------------------------------------------------
// Convert physical address to HHDM virtual address
// --------------------------------------------------

static volatile uint64_t *physical_to_hhdm(
    uint64_t physical_address,
    uint64_t hhdm_offset
)
{
    if (physical_address > UINT64_MAX - hhdm_offset)
        return NULL;

    uint64_t virtual_address =
        hhdm_offset + physical_address;

    if (virtual_address > UINTPTR_MAX)
        return NULL;

    return (volatile uint64_t *)(uintptr_t)virtual_address;
}


// --------------------------------------------------
// Kernel Main
// --------------------------------------------------

void kmain(void)
{

    serial_init();
    serial_print("ADI-OS: Serial initialized\r\n");
    // ==============================================
    // 1. Verify Limine
    // ==============================================

    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision))
        hcf();

    if (memmap_request.response == NULL)
        hcf();

    struct limine_memmap_response *memmap =
        memmap_request.response;

    if (memmap->entry_count == 0 || memmap->entries == NULL)
        hcf();

    if (hhdm_request.response == NULL)
        hcf();

    struct limine_hhdm_response *hhdm =
        hhdm_request.response;

    uint64_t hhdm_offset = hhdm->offset;




    // ==============================================
    // 2. Read CR3
    // ==============================================

    uint64_t current_cr3;

    asm volatile (
        "mov %%cr3, %0"
        : "=r"(current_cr3)
    );

    current_cr3 &= ~0xFFFULL;

    if (current_cr3 == 0)
        hcf();

    // Calculate the virtual address of the PML4
    // through the Higher Half Direct Map.
    if (current_cr3 > UINT64_MAX - hhdm_offset)
        hcf();

    uint64_t pml4_virtual =
        hhdm_offset + current_cr3;

    volatile uint64_t *pml4 =
        physical_to_hhdm(current_cr3, hhdm_offset);

    if (pml4 == NULL)
        hcf();


    // ==============================================
    // 3. Initialize GDT and IDT
    // ==============================================

    gdt_init();
    idt_init();
    irq_init();
    pic_init();

    __asm__ volatile ("int $0xff");

    serial_print("DEBUG: GDT, IDT and PIC initialized\r\n");


    // ==============================================
    // 4. Initialize Framebuffer
    // ==============================================

    if (framebuffer_request.response == NULL ||
        framebuffer_request.response->framebuffer_count < 1)
        hcf();

    struct limine_framebuffer *fb =
        framebuffer_request.response->framebuffers[0];

    if (!fb_init(fb))
        hcf();

    uint64_t width = fb_get_width();
    uint64_t height = fb_get_height();

    if (width > MAX_WIDTH || height > MAX_HEIGHT)
        hcf();


    // ==============================================
    // 5. Initialize Boot Screen
    // ==============================================

    adi_boot boot;

    adi_boot_init(
        &boot,
        (uint32_t)width,
        (uint32_t)height,
        boot_base,
        boot_back,
        ADI_ACCENT_TEAL
    );

    adi_log_line logs[4];

    char debug_text[19];

    uint64_t inspected_virtual_address = pml4_virtual;
    uint64_t mapped_physical_address = 0;
    uint64_t mapping_size = 0;


    // ==============================================
    // 6. Inspect PML4
    // ==============================================

    uint64_t hhdm_index =
        (pml4_virtual >> 39) & 0x1FFULL;

    uint64_t hhdm_entry = pml4[hhdm_index];

    if ((hhdm_entry & PAGE_PRESENT) == 0)
        hcf();

    // ==============================================
    // 7. Inspect PDPT
    // ==============================================

    uint64_t pdpt_physical =
        hhdm_entry & PAGE_ADDRESS_MASK;

    volatile uint64_t *pdpt =
        physical_to_hhdm(pdpt_physical, hhdm_offset);

    if (pdpt == NULL)
        hcf();

    uint64_t pdpt_index =
        (pml4_virtual >> 30) & 0x1FFULL;

    uint64_t pdpt_entry = pdpt[pdpt_index];

    if ((pdpt_entry & PAGE_PRESENT) == 0)
        hcf();


    // ==============================================
    // 8. Check PDPT Large Page
    // ==============================================

    bool pdpt_large_page =
        (pdpt_entry & PAGE_SIZE_BIT) != 0;

    if (!pdpt_large_page)
    {
        // ==========================================
        // 9. Inspect Page Directory
        // ==========================================

        uint64_t pd_physical =
            pdpt_entry & PAGE_ADDRESS_MASK;

        volatile uint64_t *pd =
            physical_to_hhdm(pd_physical, hhdm_offset);

        if (pd == NULL)
            hcf();

        uint64_t pd_index =
            (pml4_virtual >> 21) & 0x1FFULL;

        uint64_t pd_entry = pd[pd_index];


        // ==========================================
        // 10. Check Page Directory Entry
        // ==========================================

        if ((pd_entry & PAGE_PRESENT) != 0)
        {
            bool pd_large_page =
                (pd_entry & PAGE_SIZE_BIT) != 0;

            if (pd_large_page)
{
                mapping_size = 2ULL * 1024 * 1024;

                mapped_physical_address =
                    (pd_entry & 0x000FFFFFFFE00000ULL) |
                    (inspected_virtual_address & 0x1FFFFFULL);
}

            if (!pd_large_page)
            {
                // ==================================
                // 11. Inspect Page Table
                // ==================================

                uint64_t pt_physical =
                    pd_entry & PAGE_ADDRESS_MASK;

                volatile uint64_t *pt =
                    physical_to_hhdm(
                        pt_physical,
                        hhdm_offset
                    );

                if (pt == NULL)
                    hcf();

                uint64_t pt_index =
                    (pml4_virtual >> 12) & 0x1FFULL;
            }
        }
    }


    // ==============================================
    // 12. Prepare Debug Log
    // ==============================================

    uint64_to_hex(mapped_physical_address, debug_text);

    char size_text[19];
    uint64_to_hex(mapping_size, size_text);

    // ==============================================
    // 13. Update Boot Screen
    // ==============================================

    logs[0].state = ADI_LOG_OK;
    logs[0].text = "Kernel framebuffer initialized";

    adi_boot_update(
        &boot,
        20,
        "Initializing graphics",
        logs,
        1
    );

    fb_blit_rgb32(boot.back);


    // ==============================================
    // 14. Initialize Physical Memory Manager
    // ==============================================

    if (!pmm_init(memmap, hhdm_offset)) {
        serial_print("ERROR: PMM initialization failed\r\n");
        hcf();
    }

    serial_print("DEBUG: PMM initialized\r\n");

    if (!vmm_init(hhdm_offset)) {
        serial_print("ERROR: VMM initialization failed\r\n");
        hcf();
    }

    serial_print("DEBUG: VMM initialized\r\n");

    // ==============================================
    // Initialize Local APIC
    // ==============================================

    if (!lapic_init()) {
        serial_print("ERROR: Local APIC initialization failed\r\n");
        hcf();
    }

    serial_print("ADI-OS: Local APIC initialized\r\n");

    // ==============================================
    // VMM Address Translation Test
    // ==============================================

    uint64_t translated_address = 0;

    if (!vmm_translate(pml4_virtual, &translated_address)) {
        serial_print("ERROR: VMM translation failed\r\n");
        hcf();
    }

    if (translated_address != current_cr3) {
        serial_print("ERROR: PML4 translation mismatch\r\n");
        hcf();
    }

    serial_print("DEBUG: VMM address translation passed\r\n");

        // ==============================================
// VMM mapping test
// ==============================================

// Allocate a physical page.
uint64_t test_physical = pmm_alloc();

if (test_physical == 0)
    hcf();

// Choose an unused virtual address.
// This address must not overlap existing kernel or HHDM mappings.
uint64_t test_virtual = 0x0000400000000000ULL;

// Create the mapping.
if (!vmm_map_page(
        test_virtual,
        test_physical,
        0x03ULL))
{
    pmm_free(test_physical);
    hcf();
}

// Verify the translation.
uint64_t test_translated = 0;

if (!vmm_translate(test_virtual, &test_translated))
    hcf();

if (test_translated != test_physical)
    hcf();

// Write and read a test value.
volatile uint64_t *test_pointer =
    (volatile uint64_t *)(uintptr_t)test_virtual;

*test_pointer = 0xAD10AD10CAFEBEEFULL;

if (*test_pointer != 0xAD10AD10CAFEBEEFULL)
    hcf();

// Remove the mapping.
if (!vmm_unmap_page(test_virtual))
    hcf();

// Verify that the mapping no longer exists.
if (vmm_translate(test_virtual, &test_translated)) {
    hcf();
}

// Free the physical page.
if (!pmm_free(test_physical)) {
    hcf();
}

serial_print("DEBUG: VMM mapping test passed\r\n");

if (!vmm_is_initialized()) {
    hcf();
}

serial_print("DEBUG: VMM initialization check passed\r\n");

    logs[1].state = ADI_LOG_OK;
    logs[1].text = "Physical memory manager initialized";


    adi_boot_update(
        &boot,
        40,
        "Preparing kernel services",
        logs,
        2
    );

    fb_blit_rgb32(boot.back);


    // ==============================================
    // 15. Test Physical Page Allocation
    // ==============================================

    uint64_t free_before = pmm_get_free_pages();

    uint64_t page1 = pmm_alloc();
    uint64_t page2 = pmm_alloc();
    uint64_t page3 = pmm_alloc();

    if (page1 == 0 || page2 == 0 || page3 == 0)
        hcf();

    if (page1 % 4096 != 0 ||
        page2 % 4096 != 0 ||
        page3 % 4096 != 0)
        hcf();

    if (page1 == page2 ||
        page2 == page3 ||
        page1 == page3)
        hcf();

    if (!pmm_free(page2))
        hcf();

    if (!pmm_free(page1))
        hcf();

    if (!pmm_free(page3))
        hcf();

    if (pmm_free(page1))
        hcf();

    if (pmm_free(page2 + 1))
        hcf();

    if (pmm_get_free_pages() != free_before)
        hcf();

    serial_print("DEBUG: PMM allocation tests passed\r\n");


    // ==============================================
    // 16. Final Boot Log
    // ==============================================

    logs[2].state = ADI_LOG_OK;
    logs[2].text = debug_text;

    logs[3].state = ADI_LOG_OK;
    logs[3].text = size_text;

    adi_boot_update(
        &boot,
        60,
        "Inspecting virtual memory mappings",
        logs,
        4
    );

    fb_blit_rgb32(boot.back);

    // ==============================================
    // 17. Initialize Programmable Interval Timer
    // ==============================================

    pit_init(100);

    serial_print("ADI-OS: PIT initialized at 100 Hz\r\n");

    // Enable CPU maskable interrupts.
    __asm__ volatile ("sti");

    serial_print("ADI-OS: Hardware interrupts enabled\r\n");

    if (!lapic_timer_init(100))
    {
        serial_print("ERROR: Local APIC timer initialization failed\r\n");
        hcf();
    }

    serial_print("ADI-OS: Local APIC timer initialized at 100 Hz\r\n");

    // Disable legacy PIT IRQ0 after APIC calibration.
    pic_set_mask(0);

    serial_print("ADI-OS: PIT IRQ0 masked\r\n");

    // ==============================================
    // 18. Local APIC Timer Test
    // ==============================================

    uint64_t last_reported_tick = 0;

    for (;;)
    {
        __asm__ volatile ("hlt");

        uint64_t current_ticks = lapic_timer_get_ticks();

        if (current_ticks >= last_reported_tick + 100)
        {
            last_reported_tick = current_ticks;

            serial_print("APIC ticks: ");
            serial_print_hex(current_ticks);
            serial_print("\r\n");
        }
    }
}