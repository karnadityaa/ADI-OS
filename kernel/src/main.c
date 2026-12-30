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
#include "tests/memory_tests.h"
#include "time/timekeeping.h"
#include "tests/time_tests.h"
#include "tests/scheduler_tests.h"
#include "memory/heap.h"
#include "tests/heap_tests.h"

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



    // ==============================================
    // 3. Initialize GDT and IDT
    // ==============================================

    gdt_init();
    idt_init();
    irq_init();
    pic_init();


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
    // Run Memory Manager Tests
    // ==============================================

    if (!memory_tests_run(pml4_virtual, current_cr3)) {
        serial_print("ERROR: Memory tests failed\r\n");
        hcf();
    }

    if (!heap_init()) {
        serial_print("ERROR: Kernel heap initialization failed\r\n");
        hcf();
    }

    serial_print("DEBUG: Kernel heap initialized\r\n");

    if (!heap_tests_run())
    {
        serial_print("ERROR: Kernel heap tests failed\r\n");
        hcf();
    }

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
    // 16. Final Boot Log
    // ==============================================

    adi_boot_update(
        &boot,
        60,
        "Memory checks passed",
        logs,
        2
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
    // 18. Run Kernel Timekeeping Tests
    // ==============================================

    if (!time_tests_run())
    {
        serial_print("ERROR: Kernel timekeeping tests failed\r\n");
        hcf();
    }

    // ==============================================
    // 19. Run Cooperative Scheduler Tests
    // ==============================================

    serial_print("ADI-OS: Starting scheduler tests\r\n");

    if (!scheduler_tests_run())
    {
        serial_print("ERROR: Scheduler tests failed\r\n");
        hcf();
    }


    // ==============================================
    // 20. Kernel Uptime Monitor
    // ==============================================

    serial_print("ADI-OS: Kernel timekeeping started\r\n");

    for (;;)
    {
        sleep_ms(1000);

        uint64_t elapsed_ms = uptime_ms();

        serial_print("ADI-OS uptime (ms): ");
        serial_print_hex(elapsed_ms);
        serial_print("\r\n");
    }
}
