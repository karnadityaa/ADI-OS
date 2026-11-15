/*
 * ADI-OS boot screen renderer.
 *
 * Pure C, integer-only, no libc and no firmware calls, so the same file works
 * in a UEFI loader, a kernel framebuffer console, or a host-side test.
 * It draws into 32-bit 0x00RRGGBB pixel buffers that YOU allocate and later
 * copy/Blt to the screen.
 */
#ifndef ADI_BOOTSCREEN_H
#define ADI_BOOTSCREEN_H

#include <stdint.h>

#define ADI_ACCENT_TEAL 0x004FD1C5u

enum { ADI_LOG_PENDING = 0, ADI_LOG_OK = 1, ADI_LOG_FAIL = 2 };

typedef struct {
    int         state;   /* ADI_LOG_* */
    const char *text;
} adi_log_line;

typedef struct {
    uint32_t  w, h;      /* screen size in pixels                          */
    uint32_t  accent;    /* 0x00RRGGBB                                     */
    int32_t   ts;        /* text scale (1 at 720p, 2 at 1080p, ...)        */
    uint32_t *base;      /* static layer: background, logo, wordmark       */
    uint32_t *back;      /* frame you present: base + progress + log       */
} adi_boot;

/* base/back must each hold w*h uint32_t. Renders the static layer once. */
void adi_boot_init(adi_boot *b, uint32_t w, uint32_t h,
                   uint32_t *base, uint32_t *back, uint32_t accent);

/* Compose a frame into b->back. pct is 0..100. 'logs' shows the last 3. */
void adi_boot_update(adi_boot *b, unsigned pct, const char *status,
                     const adi_log_line *logs, int nlogs);

#endif
