#include "heap_tests.h"

#include "../memory/heap.h"
#include "../drivers/serial.h"

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define TEST_PATTERN 0xAD10B10C5EED1234ULL

// --------------------------------------------------
// Basic allocation, memory access and alignment
// --------------------------------------------------

static bool test_basic_allocation(void)
{
    uint64_t *ptr = kmalloc(sizeof(uint64_t));

    if (ptr == NULL)
        return false;

    if ((uintptr_t)ptr % HEAP_ALIGNMENT != 0)
    {
        kfree(ptr);
        return false;
    }

    *ptr = TEST_PATTERN;

    if (*ptr != TEST_PATTERN)
    {
        kfree(ptr);
        return false;
    }

    if (!kfree(ptr))
        return false;

    return true;
}

// --------------------------------------------------
// Zero-size and oversized allocation
// --------------------------------------------------

static bool test_invalid_sizes(void)
{
    if (kmalloc(0) != NULL)
        return false;

    if (kmalloc((size_t)-1) != NULL)
        return false;

    if (kmalloc((size_t)HEAP_MAX_SIZE) != NULL)
        return false;

    return true;
}

// --------------------------------------------------
// Splitting and reusing freed blocks
// --------------------------------------------------

static bool test_block_reuse(void)
{
    void *first = kmalloc(64);
    void *second = kmalloc(64);

    if (first == NULL || second == NULL)
    {
        if (first != NULL) kfree(first);
        if (second != NULL) kfree(second);
        return false;
    }

    if (!kfree(first))
    {
        kfree(second);
        return false;
    }

    void *reused = kmalloc(32);

    if (reused != first)
    {
        if (reused != NULL) kfree(reused);
        kfree(second);
        return false;
    }

    if (!kfree(reused) || !kfree(second))
        return false;

    return true;
}

// --------------------------------------------------
// Adjacent free-block coalescing
// --------------------------------------------------

static bool test_block_coalescing(void)
{
    void *first = kmalloc(64);
    void *second = kmalloc(64);
    void *guard = kmalloc(64);

    if (first == NULL || second == NULL || guard == NULL)
    {
        if (first != NULL) kfree(first);
        if (second != NULL) kfree(second);
        if (guard != NULL) kfree(guard);
        return false;
    }

    if (!kfree(first) || !kfree(second))
    {
        kfree(guard);
        return false;
    }

    /*
     * The combined first and second blocks have enough
     * space for this allocation, including their merged
     * header. The guard prevents merging with later space.
     */
    void *combined = kmalloc(160);

    if (combined != first)
    {
        if (combined != NULL) kfree(combined);
        kfree(guard);
        return false;
    }

    if (!kfree(combined) || !kfree(guard))
        return false;

    return true;
}

// --------------------------------------------------
// Double-free and invalid-pointer rejection
// --------------------------------------------------

static bool test_invalid_free(void)
{
    uint64_t *ptr = kmalloc(64);

    if (ptr == NULL)
        return false;

    if (!kfree(ptr))
        return false;

    if (kfree(ptr))
        return false;

    /*
     * A stack address must never be accepted by kfree.
     */
    uint64_t stack_value = 0;

    if (kfree(&stack_value))
        return false;

    /*
     * An interior pointer is not an allocation start.
     */
    uint64_t *other = kmalloc(64);

    if (other == NULL)
        return false;

    if (kfree((void *)((uintptr_t)other + 16)))
    {
        kfree(other);
        return false;
    }

    return kfree(other);
}

// --------------------------------------------------
// Heap growth across page boundaries
// --------------------------------------------------

static bool test_heap_growth(void)
{
    const size_t allocation_size = 3 * 4096;

    uint8_t *ptr = kmalloc(allocation_size);

    if (ptr == NULL)
        return false;

    /*
     * Touch memory near both ends to verify that the
     * newly mapped heap pages are writable.
     */
    ptr[0] = 0xA5;
    ptr[allocation_size - 1] = 0x5A;

    if (ptr[0] != 0xA5 ||
        ptr[allocation_size - 1] != 0x5A)
    {
        kfree(ptr);
        return false;
    }

    return kfree(ptr);
}

// --------------------------------------------------
// Run all heap tests
// --------------------------------------------------

bool heap_tests_run(void)
{
    if (!test_basic_allocation())
    {
        serial_print("ERROR: Heap basic allocation test failed\r\n");
        return false;
    }

    if (!test_invalid_sizes())
    {
        serial_print("ERROR: Heap invalid-size test failed\r\n");
        return false;
    }

    if (!test_block_reuse())
    {
        serial_print("ERROR: Heap block reuse test failed\r\n");
        return false;
    }

    if (!test_block_coalescing())
    {
        serial_print("ERROR: Heap coalescing test failed\r\n");
        return false;
    }

    if (!test_invalid_free())
    {
        serial_print("ERROR: Heap invalid-free test failed\r\n");
        return false;
    }

    if (!test_heap_growth())
    {
        serial_print("ERROR: Heap growth test failed\r\n");
        return false;
    }

    serial_print("DEBUG: All kernel heap tests passed\r\n");

    return true;
}
