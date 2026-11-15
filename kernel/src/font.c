
#include <stdint.h>
#include <stddef.h>
#include "font.h"
#include "framebuffer.h"

// Each character uses 5 columns and 7 rows.
// The most significant of the five bits is the leftmost pixel.

static const uint8_t glyphs[36][7] = {
    // A-Z
    {14,17,17,31,17,17,17}, // A
    {30,17,17,30,17,17,30}, // B
    {14,17,16,16,16,17,14}, // C
    {30,17,17,17,17,17,30}, // D
    {31,16,16,30,16,16,31}, // E
    {31,16,16,30,16,16,16}, // F
    {14,17,16,23,17,17,15}, // G
    {17,17,17,31,17,17,17}, // H
    {14,4,4,4,4,4,14},       // I
    {7,2,2,2,18,18,12},      // J
    {17,18,20,24,20,18,17}, // K
    {16,16,16,16,16,16,31}, // L
    {17,27,21,21,17,17,17}, // M
    {17,25,21,19,17,17,17}, // N
    {14,17,17,17,17,17,14}, // O
    {30,17,17,30,16,16,16}, // P
    {14,17,17,17,21,18,13}, // Q
    {30,17,17,30,20,18,17}, // R
    {15,16,16,14,1,1,30},   // S
    {31,4,4,4,4,4,4},       // T
    {17,17,17,17,17,17,14}, // U
    {17,17,17,17,17,10,4},  // V
    {17,17,17,21,21,21,10}, // W
    {17,17,10,4,10,17,17},  // X
    {17,17,10,4,4,4,4},     // Y
    {31,1,2,4,8,16,31},     // Z

    // 0-9
    {14,17,19,21,25,17,14}, // 0
    {4,12,4,4,4,4,14},      // 1
    {14,17,1,2,4,8,31},      // 2
    {30,1,1,14,1,1,30},      // 3
    {2,6,10,18,31,2,2},      // 4
    {31,16,16,30,1,1,30},    // 5
    {14,16,16,30,17,17,14},  // 6
    {31,1,2,4,8,8,8},        // 7
    {14,17,17,14,17,17,14},  // 8
    {14,17,17,15,1,1,14}     // 9
};

// Return the bitmap for a character.
static const uint8_t *get_glyph(char c)
{
    static const uint8_t space[7] = {0,0,0,0,0,0,0};
    static const uint8_t dash[7]  = {0,0,0,31,0,0,0};
    static const uint8_t dot[7]   = {0,0,0,0,0,12,12};
    static const uint8_t colon[7] = {0,12,12,0,12,12,0};
    static const uint8_t slash[7] = {1,1,2,4,8,16,16};
    static const uint8_t percent[7] = {17,2,4,8,16,17,0};
    static const uint8_t left_bracket[7] = {12,8,8,8,8,8,12};
    static const uint8_t right_bracket[7] = {6,2,2,2,2,2,6};
    static const uint8_t underscore[7] = {0,0,0,0,0,0,31};
    static const uint8_t question[7] = {14,17,1,2,4,0,4};

    if (c >= 'a' && c <= 'z')
        c -= ('a' - 'A');

    if (c >= 'A' && c <= 'Z')
        return glyphs[c - 'A'];

    if (c >= '0' && c <= '9')
        return glyphs[26 + c - '0'];

    switch (c) {
        case ' ': return space;
        case '-': return dash;
        case '.': return dot;
        case ':': return colon;
        case '/': return slash;
        case '%': return percent;
        case '[': return left_bracket;
        case ']': return right_bracket;
        case '_': return underscore;
        default:  return question;
    }
}

// Draw one character.
void font_draw_char(
    uint64_t x,
    uint64_t y,
    char character,
    uint32_t scale,
    uint8_t red,
    uint8_t green,
    uint8_t blue)
{
    if (scale == 0)
        return;

    const uint8_t *glyph = get_glyph(character);

    for (uint32_t row = 0; row < FONT_HEIGHT; row++) {
        for (uint32_t col = 0; col < FONT_WIDTH; col++) {

            if (glyph[row] & (1u << (FONT_WIDTH - 1 - col))) {

                for (uint32_t dy = 0; dy < scale; dy++) {
                    for (uint32_t dx = 0; dx < scale; dx++) {
                        fb_putpixel(
                            x + col * scale + dx,
                            y + row * scale + dy,
                            red, green, blue
                        );
                    }
                }
            }
        }
    }
}

// Draw a complete string.
uint64_t font_draw_text(
    uint64_t x,
    uint64_t y,
    const char *text,
    uint32_t scale,
    uint8_t red,
    uint8_t green,
    uint8_t blue)
{
    if (text == NULL || scale == 0)
        return x;

    uint64_t start_x = x;

    while (*text != '\0') {

        if (*text == '\n') {
            x = start_x;
            y += 9 * scale;
            text++;
            continue;
        }

        font_draw_char(
            x, y, *text,
            scale, red, green, blue
        );

        x += 6 * scale;
        text++;
    }

    return x;
}
