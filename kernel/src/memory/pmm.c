#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <limine.h>

#include "pmm.h"
#include "memory.h"
#include "sync/spinlock.h"

#define PAGE_SIZE 4096ULL
#define PAGE_MASK (PAGE_SIZE - 1)

static uint8_t *used_bitmap;
static uint8_t *allocated_bitmap;

static uint64_t max_frames;
static uint64_t managed_frames;
static uint64_t free_frames;

static uint64_t allocation_hint = 1;

/* Protects PMM bitmaps, counters, and allocation metadata. */
static spinlock_t pmm_lock = SPINLOCK_INIT;

static bool add_overflow_u64(
    uint64_t a,
    uint64_t b,
    uint64_t *result
)
{
    if (a > UINT64_MAX - b)
        return true;

    *result = a + b;
    return false;
}

static bool bit_is_set(const uint8_t *bitmap, uint64_t index)
{
    return (bitmap[index / 8] & (1U << (index % 8))) != 0;
}

static void bit_set(uint8_t *bitmap, uint64_t index)
{
    bitmap[index / 8] |= (uint8_t)(1U << (index % 8));
}

static void bit_clear(uint8_t *bitmap, uint64_t index)
{
    bitmap[index / 8] &= (uint8_t)~(1U << (index % 8));
}

static void mark_used(uint64_t index)
{
    if (!bit_is_set(used_bitmap, index)) {
        bit_set(used_bitmap, index);
        free_frames--;
    }
}

bool pmm_init(
    const struct limine_memmap_response *memmap,
    uint64_t hhdm_offset
)
{
    if (memmap == NULL ||
        memmap->entries == NULL ||
        memmap->entry_count == 0)
        return false;

    uint64_t highest_usable_address = 0;

    /*
     * Find the highest physical address belonging
     * to a usable memory region.
     */
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        if (entry->length == 0)
            continue;

        uint64_t end;

        if (add_overflow_u64(entry->base, entry->length, &end))
            return false;

        if (end > highest_usable_address)
            highest_usable_address = end;
    }

    if (highest_usable_address == 0)
        return false;

    /*
     * Calculate how many physical frames we need
     * to represent in the bitmap.
     */
    max_frames = highest_usable_address / PAGE_SIZE;

    if (highest_usable_address % PAGE_SIZE)
        max_frames++;

    if (max_frames == 0 || max_frames > UINT64_MAX - 7)
        return false;

    uint64_t bitmap_bytes = (max_frames + 7) / 8;

    /*
     * We need two bitmaps:
     * 1. Used frames.
     * 2. Frames allocated by the PMM.
     */
    if (bitmap_bytes > UINT64_MAX / 2)
        return false;

    uint64_t metadata_bytes = bitmap_bytes * 2;

    uint64_t metadata_pages =
        metadata_bytes / PAGE_SIZE;

    if (metadata_bytes % PAGE_SIZE)
        metadata_pages++;

    if (metadata_pages == 0 ||
        metadata_pages > UINT64_MAX / PAGE_SIZE)
        return false;

    uint64_t metadata_size = metadata_pages * PAGE_SIZE;

    if (bitmap_bytes > SIZE_MAX)
        return false;

    /*
     * Find a sufficiently large, page-aligned
     * usable region for our bitmap storage.
     */
    uint64_t bitmap_phys = UINT64_MAX;

    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];

        if (entry->type != LIMINE_MEMMAP_USABLE ||
            entry->length == 0)
            continue;

        uint64_t end;

        if (add_overflow_u64(entry->base, entry->length, &end))
            return false;

        if (entry->base > UINT64_MAX - PAGE_MASK)
            continue;

        uint64_t start =
            (entry->base + PAGE_MASK) & ~PAGE_MASK;

        uint64_t aligned_end = end & ~PAGE_MASK;

        if (aligned_end < start)
            continue;

        if (aligned_end - start >= metadata_size) {
            bitmap_phys = start;
            break;
        }
    }

    if (bitmap_phys == UINT64_MAX)
        return false;

    /*
     * Convert the bitmap's physical address
     * into an accessible virtual address using HHDM.
     */
    uint64_t bitmap_virtual;

    if (add_overflow_u64(
            hhdm_offset,
            bitmap_phys,
            &bitmap_virtual))
        return false;

    if (bitmap_virtual > UINTPTR_MAX)
        return false;

    used_bitmap = (uint8_t *)(uintptr_t)bitmap_virtual;
    allocated_bitmap = used_bitmap + (size_t)bitmap_bytes;

    /*
     * Initially, mark every frame as used.
     * This keeps reserved memory and physical
     * address-space holes unavailable.
     */
    memset(used_bitmap, 0xFF, (size_t)bitmap_bytes);
    memset(allocated_bitmap, 0, (size_t)bitmap_bytes);

    free_frames = 0;
    managed_frames = 0;

    /*
     * Release only complete 4 KiB frames
     * inside Limine's usable memory regions.
     */
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];

        if (entry->type != LIMINE_MEMMAP_USABLE ||
            entry->length == 0)
            continue;

        uint64_t end;

        if (add_overflow_u64(entry->base, entry->length, &end))
            return false;

        uint64_t first_frame =
            entry->base / PAGE_SIZE +
            ((entry->base % PAGE_SIZE) != 0);

        uint64_t last_frame = end / PAGE_SIZE;

        for (uint64_t frame = first_frame;
             frame < last_frame && frame < max_frames;
             frame++) {

            if (bit_is_set(used_bitmap, frame)) {
                bit_clear(used_bitmap, frame);
                free_frames++;
                managed_frames++;
            }
        }
    }

    /*
     * Reserve the bitmap's own physical storage.
     */
    uint64_t metadata_first_frame = bitmap_phys / PAGE_SIZE;

    for (uint64_t i = 0; i < metadata_pages; i++)
        mark_used(metadata_first_frame + i);

    /*
     * Never allocate physical frame zero.
     */
    if (max_frames > 0)
        mark_used(0);

    allocation_hint = 1;

    return true;
}

static uint64_t pmm_alloc_locked(void)
{
    if (used_bitmap == NULL || free_frames == 0)
        return 0;

    /*
     * Search from the current allocation hint.
     */
    for (uint64_t i = allocation_hint; i < max_frames; i++) {
        if (!bit_is_set(used_bitmap, i)) {
            bit_set(used_bitmap, i);
            bit_set(allocated_bitmap, i);

            free_frames--;

            allocation_hint = i + 1;

            return i * PAGE_SIZE;
        }
    }

    /*
     * Wrap around and search the earlier frames.
     */
    for (uint64_t i = 1; i < allocation_hint; i++) {
        if (!bit_is_set(used_bitmap, i)) {
            bit_set(used_bitmap, i);
            bit_set(allocated_bitmap, i);

            free_frames--;

            allocation_hint = i + 1;

            return i * PAGE_SIZE;
        }
    }

    return 0;
}

static bool pmm_free_locked(uint64_t physical_address)
{
    if (used_bitmap == NULL)
        return false;

    if (physical_address % PAGE_SIZE != 0)
        return false;

    uint64_t frame = physical_address / PAGE_SIZE;

    if (frame >= max_frames)
        return false;

    /*
     * Only release frames allocated by pmm_alloc().
     * This protects kernel and bootloader memory.
     */
    if (!bit_is_set(allocated_bitmap, frame))
        return false;

    bit_clear(allocated_bitmap, frame);
    bit_clear(used_bitmap, frame);

    free_frames++;

    if (frame < allocation_hint)
        allocation_hint = frame;

    return true;
}

/*
 * Public allocation API.
 */
uint64_t pmm_alloc(void)
{
    uint64_t flags = spinlock_lock_irqsave(&pmm_lock);

    uint64_t physical_address = pmm_alloc_locked();

    spinlock_unlock_irqrestore(&pmm_lock, flags);

    return physical_address;
}

/*
 * Public deallocation API.
 */
bool pmm_free(uint64_t physical_address)
{
    uint64_t flags = spinlock_lock_irqsave(&pmm_lock);

    bool result = pmm_free_locked(physical_address);

    spinlock_unlock_irqrestore(&pmm_lock, flags);

    return result;
}

uint64_t pmm_get_total_pages(void)
{
    uint64_t flags = spinlock_lock_irqsave(&pmm_lock);

    uint64_t result = managed_frames;

    spinlock_unlock_irqrestore(&pmm_lock, flags);

    return result;
}

uint64_t pmm_get_free_pages(void)
{
    uint64_t flags = spinlock_lock_irqsave(&pmm_lock);

    uint64_t result = free_frames;

    spinlock_unlock_irqrestore(&pmm_lock, flags);

    return result;
}
