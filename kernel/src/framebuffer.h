
#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include <limine.h>

bool fb_init(struct limine_framebuffer *framebuffer);

void fb_clear(
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

void fb_putpixel(
    uint64_t x,
    uint64_t y,
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

void fb_draw_rect(
    uint64_t x,
    uint64_t y,
    uint64_t width,
    uint64_t height,
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

uint64_t fb_get_width(void);
uint64_t fb_get_height(void);

void fb_blit_rgb32(const uint32_t *source);

#endif
