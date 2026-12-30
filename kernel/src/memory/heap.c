
#include "heap.h"

#include "pmm.h"
#include "vmm.h"
#include "sync/spinlock.h"

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define PAGE_SIZE 4096ULL
#define PAGE_MASK (PAGE_SIZE - 1)

#define PAGE_PRESENT  (1ULL << 0)
#define PAGE_WRITABLE (1ULL << 1)

#define HEAP_BLOCK_MAGIC 0xAD10B10C5EED1234ULL

#define MIN_BLOCK_SIZE HEAP_ALIGNMENT

typedef struct __attribute__((aligned(16))) heap_block
{
    uint64_t size;
    struct heap_block *prev;
    struct heap_block *next;
    uint64_t magic;
    bool free;
} heap_block_t;

static heap_block_t *heap_head;
static heap_block_t *heap_tail;

static uint64_t heap_committed;
static bool heap_initialized;

static spinlock_t heap_lock = SPINLOCK_INIT;

/*
 * Map one additional physical page into the heap.
 * Caller must hold heap_lock.
 */
static bool heap_grow_locked(void)
{
    if (heap_committed >= HEAP_MAX_SIZE)
        return false;

    if (heap_committed > HEAP_MAX_SIZE - PAGE_SIZE)
        return false;

    uint64_t virtual_address = HEAP_BASE + heap_committed;

    /*
     * Do not overwrite an existing mapping.
     */
    uint64_t existing_physical;

    if (vmm_translate(virtual_address, &existing_physical))
        return false;

    /*
     * Allocate a physical frame.
     */
    uint64_t physical_address = pmm_alloc();

    if (physical_address == 0)
        return false;

    /*
     * Map the frame into the heap.
     */
    if (!vmm_map_page(
            virtual_address,
            physical_address,
            PAGE_PRESENT | PAGE_WRITABLE))
    {
        pmm_free(physical_address);
        return false;
    }

    heap_committed += PAGE_SIZE;

    /*
     * Extend the last free block when possible.
     */
    if (heap_tail->free)
    {
        heap_tail->size += PAGE_SIZE;
        return true;
    }

    /*
     * Otherwise create a new free block.
     */
    heap_block_t *block =
        (heap_block_t *)(uintptr_t)virtual_address;

    block->size = PAGE_SIZE - sizeof(heap_block_t);
    block->prev = heap_tail;
    block->next = NULL;
    block->magic = HEAP_BLOCK_MAGIC;
    block->free = true;

    heap_tail->next = block;
    heap_tail = block;

    return true;
}

/*
 * Split a free block when enough space remains.
 * Caller must hold heap_lock.
 */
static void heap_split_block(
    heap_block_t *block,
    uint64_t requested_size
)
{
    uint64_t remaining =
        block->size - requested_size;

    if (remaining < sizeof(heap_block_t) + MIN_BLOCK_SIZE)
        return;

    heap_block_t *split =
        (heap_block_t *)((uint8_t *)(block + 1) + requested_size);

    split->size =
        remaining - sizeof(heap_block_t);

    split->prev = block;
    split->next = block->next;
    split->magic = HEAP_BLOCK_MAGIC;
    split->free = true;

    if (split->next != NULL)
        split->next->prev = split;
    else
        heap_tail = split;

    block->next = split;
    block->size = requested_size;
}

/*
 * Merge a free block with its next neighbor.
 * Caller must hold heap_lock.
 */
static void heap_merge_next(heap_block_t *block)
{
    heap_block_t *next = block->next;

    if (next == NULL || !next->free)
        return;

    block->size += sizeof(heap_block_t) + next->size;
    block->next = next->next;

    if (block->next != NULL)
        block->next->prev = block;
    else
        heap_tail = block;
}

/*
 * Initialize the kernel heap.
 */
bool heap_init(void)
{
    uint64_t flags = spinlock_lock_irqsave(&heap_lock);

    if (heap_initialized || !vmm_is_initialized())
    {
        spinlock_unlock_irqrestore(&heap_lock, flags);
        return false;
    }

    /*
     * Ensure the initial heap address is unused.
     */
    uint64_t existing_physical;

    if (vmm_translate(HEAP_BASE, &existing_physical))
    {
        spinlock_unlock_irqrestore(&heap_lock, flags);
        return false;
    }

    uint64_t physical_address = pmm_alloc();

    if (physical_address == 0)
    {
        spinlock_unlock_irqrestore(&heap_lock, flags);
        return false;
    }

    if (!vmm_map_page(
            HEAP_BASE,
            physical_address,
            PAGE_PRESENT | PAGE_WRITABLE))
    {
        pmm_free(physical_address);

        spinlock_unlock_irqrestore(&heap_lock, flags);
        return false;
    }

    heap_block_t *block =
        (heap_block_t *)(uintptr_t)HEAP_BASE;

    block->size = PAGE_SIZE - sizeof(heap_block_t);
    block->prev = NULL;
    block->next = NULL;
    block->magic = HEAP_BLOCK_MAGIC;
    block->free = true;

    heap_head = block;
    heap_tail = block;

    heap_committed = PAGE_SIZE;
    heap_initialized = true;

    spinlock_unlock_irqrestore(&heap_lock, flags);

    return true;
}

/*
 * Allocate aligned memory using first-fit.
 */
void *kmalloc(size_t size)
{
    if (size == 0)
        return NULL;

    if (size > SIZE_MAX - (HEAP_ALIGNMENT - 1))
        return NULL;

    uint64_t requested_size =
        ((uint64_t)size + HEAP_ALIGNMENT - 1) &
        ~(HEAP_ALIGNMENT - 1);

    if (requested_size > HEAP_MAX_SIZE - sizeof(heap_block_t))
        return NULL;

    uint64_t flags = spinlock_lock_irqsave(&heap_lock);

    if (!heap_initialized)
    {
        spinlock_unlock_irqrestore(&heap_lock, flags);
        return NULL;
    }

    for (;;)
    {
        heap_block_t *block = heap_head;

        while (block != NULL)
        {
            if (block->free && block->size >= requested_size)
            {
                heap_split_block(block, requested_size);
                block->free = false;

                void *result = (void *)(block + 1);

                spinlock_unlock_irqrestore(&heap_lock, flags);
                return result;
            }

            block = block->next;
        }

        /*
         * No block fits. Grow the heap and retry.
         */
        uint64_t missing = requested_size + sizeof(heap_block_t) -
            (heap_tail->free ? heap_tail->size : 0);
        uint64_t pages = (missing + PAGE_MASK) / PAGE_SIZE;

        // The extra pages are for page tables.
        if (pages + pages / 512 + 3 > pmm_get_free_pages() ||
            pages * PAGE_SIZE > HEAP_MAX_SIZE - heap_committed ||
            !heap_grow_locked())
        {
            spinlock_unlock_irqrestore(&heap_lock, flags);
            return NULL;
        }
    }
}

/*
 * Free an allocated block.
 */
bool kfree(void *pointer)
{
    if (pointer == NULL)
        return true;

    uintptr_t address = (uintptr_t)pointer;

    uint64_t flags = spinlock_lock_irqsave(&heap_lock);

    if (!heap_initialized ||
        address < HEAP_BASE + sizeof(heap_block_t) ||
        address >= HEAP_BASE + heap_committed ||
        address % HEAP_ALIGNMENT != 0)
    {
        spinlock_unlock_irqrestore(&heap_lock, flags);
        return false;
    }

    /*
     * Find the exact allocation.
     * Never dereference an arbitrary caller-supplied pointer.
     */
    heap_block_t *block = heap_head;

    while (block != NULL)
    {
        if ((void *)(block + 1) == pointer)
            break;

        block = block->next;
    }

    if (block == NULL ||
        block->magic != HEAP_BLOCK_MAGIC ||
        block->free)
    {
        spinlock_unlock_irqrestore(&heap_lock, flags);
        return false;
    }

    block->free = true;

    /*
     * Merge with the next free block.
     */
    heap_merge_next(block);

    /*
     * Merge with the previous free block.
     */
    if (block->prev != NULL && block->prev->free)
        heap_merge_next(block->prev);

    spinlock_unlock_irqrestore(&heap_lock, flags);

    return true;
}
