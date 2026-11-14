#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdnoreturn.h>
#include <limine.h>
#include "framebuffer.h"

// Limine base revision.
__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] =
    LIMINE_BASE_REVISION(6);

// Framebuffer request.
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

// Limine request markers.
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] =
    LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] =
    LIMINE_REQUESTS_END_MARKER;

// Halt CPU.
static noreturn void hcf(void)
{
    for (;;)
    {
        asm volatile ("hlt");
    }
}

// Kernel entry point.
void kmain(void)
{
    // Verify Limine compatibility.
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision))
    {
        hcf();
    }

    // Check framebuffer availability.
    if (framebuffer_request.response == NULL ||
        framebuffer_request.response->framebuffer_count < 1)
    {
        hcf();
    }

    // Get framebuffer.
    struct limine_framebuffer *fb =
        framebuffer_request.response->framebuffers[0];

    // Initialize framebuffer.
    if (!fb_init(fb))
    {
        hcf();
    }

    // Get screen dimensions.
    uint64_t width = fb_get_width();
    uint64_t height = fb_get_height();

    // Dark navy background.
    fb_clear(10, 15, 30);

    // Cyan top bar.
    fb_draw_rect(0, 0, width, 6, 0, 180, 255);

    // Center coordinates.
    uint64_t center_x = width / 2;
    uint64_t center_y = height / 2;

    // Outer logo square.
    fb_draw_rect(
        center_x - 100,
        center_y - 100,
        200, 200,
        15, 35, 65
    );

    // Inner cyan square.
    fb_draw_rect(
        center_x - 70,
        center_y - 70,
        140, 140,
        0, 180, 255
    );

    // Keep kernel alive.
    hcf();
}
