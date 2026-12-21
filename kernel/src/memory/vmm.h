#ifndef VMM_H
#define VMM_H

#include <stdint.h>
#include <stdbool.h>

// Initialize the Virtual Memory Manager.
bool vmm_init(uint64_t hhdm_offset);

// Translate a virtual address into a physical address.
bool vmm_translate(
    uint64_t virtual_address,
    uint64_t *physical_address
);

// Map one 4 KiB virtual page to a physical page.
bool vmm_map_page(
    uint64_t virtual_address,
    uint64_t physical_address,
    uint64_t flags
);

// Remove a 4 KiB virtual mapping.
// Does not free the physical page.
bool vmm_unmap_page(uint64_t virtual_address);

// Check whether the VMM has initialized.
bool vmm_is_initialized(void);

#endif