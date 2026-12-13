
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

#define MAX_WIDTH  1920
#define MAX_HEIGHT 1080
#define MAX_PIXELS ((size_t)MAX_WIDTH * MAX_HEIGHT)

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

static noreturn void hcf(void)
{
    for (;;)
        asm volatile ("hlt");
}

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


void kmain(void)
{
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision))
        hcf();

    // Verify Limine memory map response.
    if (memmap_request.response == NULL)
        hcf();

    struct limine_memmap_response *memmap =
        memmap_request.response;

    if (memmap->entry_count == 0 || memmap->entries == NULL)
        hcf();

    // Verify Limine HHDM response.
    if (hhdm_request.response == NULL)
        hcf();

    struct limine_hhdm_response *hhdm =
        hhdm_request.response;

    uint64_t hhdm_offset = hhdm->offset;
uint64_t current_cr3;

asm volatile (
    "mov %%cr3, %0"
    : "=r"(current_cr3)
);

// Remove the lower 12 bits (CR3 flags).
current_cr3 &= ~0xFFFULL;

if (current_cr3 == 0)
    hcf();

// Convert the physical PML4 address into an HHDM virtual address.
if (current_cr3 > UINT64_MAX - hhdm_offset)
    hcf();

uint64_t pml4_virtual = hhdm_offset + current_cr3;

if (pml4_virtual > UINTPTR_MAX)
    hcf();

volatile uint64_t *pml4 =
    (volatile uint64_t *)(uintptr_t)pml4_virtual;

    gdt_init();
    idt_init();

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

    adi_boot boot;

    adi_boot_init(
        &boot,
        (uint32_t)width,
        (uint32_t)height,
        boot_base,
        boot_back,
        ADI_ACCENT_TEAL
    );

    adi_log_line logs[3];
    
// Calculate the HHDM PML4 index.
uint64_t hhdm_index =
    (hhdm_offset >> 39) & 0x1FFULL;

    uint64_t hhdm_entry = pml4[hhdm_index];

if ((hhdm_entry & 1ULL) == 0)
    hcf();

// Verify that the HHDM PML4 entry is present.
if ((pml4[hhdm_index] & 1ULL) == 0)
    hcf();

// Convert the index into hexadecimal for the boot log.
char debug_text[19];
uint64_to_hex(hhdm_entry, debug_text);
    
    logs[0].state = ADI_LOG_OK;
    logs[0].text = "Kernel framebuffer initialized";

    adi_boot_update(
        &boot, 20,
        "Initializing graphics",
        logs, 1
    );

    fb_blit_rgb32(boot.back);

    // Initialize the Physical Memory Manager.
    if (!pmm_init(memmap, hhdm_offset))
        hcf();

    logs[1].state = ADI_LOG_OK;
    logs[1].text = "Physical memory manager initialized";

    adi_boot_update(
        &boot, 40,
        "Preparing kernel services",
        logs, 2
    );

    fb_blit_rgb32(boot.back);

    // Test multiple physical page allocations.
uint64_t free_before = pmm_get_free_pages();

uint64_t page1 = pmm_alloc();
uint64_t page2 = pmm_alloc();
uint64_t page3 = pmm_alloc();

// All allocations must succeed.
if (page1 == 0 || page2 == 0 || page3 == 0)
    hcf();

// All physical addresses must be page-aligned.
if (page1 % 4096 != 0 ||
    page2 % 4096 != 0 ||
    page3 % 4096 != 0)
    hcf();

// All allocated pages must be different.
if (page1 == page2 ||
    page2 == page3 ||
    page1 == page3)
    hcf();

// Free pages in a different order.
if (!pmm_free(page2))
    hcf();

if (!pmm_free(page1))
    hcf();

if (!pmm_free(page3))
    hcf();

// Double-free must be rejected.
if (pmm_free(page1))
    hcf();

// Unaligned free must be rejected.
if (pmm_free(page2 + 1))
    hcf();

// Free-page count must return to its original value.
if (pmm_get_free_pages() != free_before)
    hcf();

logs[2].state = ADI_LOG_OK;
logs[2].text = debug_text;

    adi_boot_update(
        &boot, 60,
        "Waiting for system initialization",
        logs, 3
    );

    fb_blit_rgb32(boot.back);

    hcf();
}

