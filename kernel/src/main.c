
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdnoreturn.h>
#include <limine.h>

#include "framebuffer.h"
#include "bootscreen.h"
#include "gdt/gdt.h"
#include "idt/idt.h"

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

    logs[0].state = ADI_LOG_OK;
    logs[0].text = "Kernel framebuffer initialized";

    adi_boot_update(
        &boot, 20,
        "Initializing graphics",
        logs, 1
    );

    fb_blit_rgb32(boot.back);

    logs[1].state = ADI_LOG_OK;
    logs[1].text = "Boot interface initialized";

    adi_boot_update(
        &boot, 40,
        "Preparing kernel services",
        logs, 2
    );

    fb_blit_rgb32(boot.back);

    logs[2].state = ADI_LOG_PENDING;
    logs[2].text = "Kernel ready";

    adi_boot_update(
        &boot, 60,
        "Waiting for system initialization",
        logs, 3
    );

    fb_blit_rgb32(boot.back);
    
    hcf();
}
