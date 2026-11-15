
#include <stdint.h>
#include <stdbool.h>
#include "framebuffer.h"

static volatile uint32_t *fb_buffer = 0;

static uint64_t screen_width = 0;
static uint64_t screen_height = 0;
static uint64_t screen_pitch = 0;

static uint8_t red_size, green_size, blue_size;
static uint8_t red_shift, green_shift, blue_shift;

// Convert RGB channels into the framebuffer's pixel format.
static uint32_t make_pixel(uint8_t r, uint8_t g, uint8_t b)
{
    uint64_t red_max = ((uint64_t)1 << red_size) - 1;
    uint64_t green_max = ((uint64_t)1 << green_size) - 1;
    uint64_t blue_max = ((uint64_t)1 << blue_size) - 1;

    return (uint32_t)(
        ((r * red_max / 255) << red_shift) |
        ((g * green_max / 255) << green_shift) |
        ((b * blue_max / 255) << blue_shift)
    );
}

// Initialize framebuffer.
bool fb_init(struct limine_framebuffer *framebuffer)
{
    if (framebuffer == 0 ||
        framebuffer->address == 0 ||
        framebuffer->bpp != 32 ||
        framebuffer->memory_model != LIMINE_FRAMEBUFFER_RGB)
    {
        return false;
    }

    fb_buffer = framebuffer->address;

    screen_width = framebuffer->width;
    screen_height = framebuffer->height;
    screen_pitch = framebuffer->pitch / sizeof(uint32_t);

    red_size = framebuffer->red_mask_size;
    green_size = framebuffer->green_mask_size;
    blue_size = framebuffer->blue_mask_size;

    red_shift = framebuffer->red_mask_shift;
    green_shift = framebuffer->green_mask_shift;
    blue_shift = framebuffer->blue_mask_shift;

    if (screen_width == 0 || screen_height == 0 ||
        framebuffer->pitch < screen_width * sizeof(uint32_t))
    {
        fb_buffer = 0;
        return false;
    }

    return true;
}

// Draw one pixel.
void fb_putpixel(uint64_t x, uint64_t y,
                 uint8_t red, uint8_t green, uint8_t blue)
{
    if (fb_buffer == 0 ||
        x >= screen_width || y >= screen_height)
    {
        return;
    }

    fb_buffer[y * screen_pitch + x] =
        make_pixel(red, green, blue);
}

// Clear screen.
void fb_clear(uint8_t red, uint8_t green, uint8_t blue)
{
    fb_draw_rect(0, 0, screen_width, screen_height,
                 red, green, blue);
}

// Draw filled rectangle.
void fb_draw_rect(uint64_t x, uint64_t y,
                  uint64_t width, uint64_t height,
                  uint8_t red, uint8_t green, uint8_t blue)
{
    if (fb_buffer == 0 || x >= screen_width || y >= screen_height)
    {
        return;
    }

    if (width > screen_width - x)
        width = screen_width - x;

    if (height > screen_height - y)
        height = screen_height - y;

    uint32_t pixel = make_pixel(red, green, blue);

    for (uint64_t row = 0; row < height; row++)
    {
        for (uint64_t col = 0; col < width; col++)
        {
            fb_buffer[(y + row) * screen_pitch + (x + col)] = pixel;
        }
    }
}

uint64_t fb_get_width(void)
{
    return screen_width;
}

uint64_t fb_get_height(void)
{
    return screen_height;
}


void fb_blit_rgb32(const uint32_t *source)
{
    if (fb_buffer == 0 || source == 0)
        return;

    for (uint64_t y = 0; y < screen_height; y++)
    {
        for (uint64_t x = 0; x < screen_width; x++)
        {
            uint32_t rgb = source[y * screen_width + x];

            uint8_t red   = (rgb >> 16) & 0xFF;
            uint8_t green = (rgb >> 8) & 0xFF;
            uint8_t blue  = rgb & 0xFF;

            fb_buffer[y * screen_pitch + x] =
                make_pixel(red, green, blue);
        }
    }
}

