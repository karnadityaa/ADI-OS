#ifndef PMM_H
#define PMM_H

#include <stdbool.h>
#include <stdint.h>

struct limine_memmap_response;

bool pmm_init(
    const struct limine_memmap_response *memmap,
    uint64_t hhdm_offset
);

uint64_t pmm_alloc(void);
bool pmm_free(uint64_t physical_address);

uint64_t pmm_get_total_pages(void);
uint64_t pmm_get_free_pages(void);

#endif
