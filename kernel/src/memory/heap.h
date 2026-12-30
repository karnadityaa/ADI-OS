#ifndef HEAP_H
#define HEAP_H

#include <stdbool.h>
#include <stddef.h>

#define HEAP_BASE       0x0000700000000000ULL
#define HEAP_MAX_SIZE   (1024ULL * 1024ULL * 1024ULL)
#define HEAP_ALIGNMENT  16ULL

// Initialize the kernel heap.
bool heap_init(void);

// Allocate memory from the kernel heap.
void *kmalloc(size_t size);

// Free a previously allocated block.
// Returns false for invalid pointers or double frees.
bool kfree(void *pointer);

#endif
