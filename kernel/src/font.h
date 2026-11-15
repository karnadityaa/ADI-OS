
#ifndef FONT_H
#define FONT_H

#include <stdint.h>

#define FONT_WIDTH  5
#define FONT_HEIGHT 7

// Draw one character.
void font_draw_char(
    uint64_t x,
    uint64_t y,
    char character,
    uint32_t scale,
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

// Draw a complete string.
uint64_t font_draw_text(
    uint64_t x,
    uint64_t y,
    const char *text,
    uint32_t scale,
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

#endif
