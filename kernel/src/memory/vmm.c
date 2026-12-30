#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "vmm.h"
#include "pmm.h"
#include "sync/spinlock.h"

// ==============================================
// Paging constants
// ==============================================

#define PAGE_PRESENT       (1ULL << 0)
#define PAGE_WRITABLE      (1ULL << 1)
#define PAGE_USER          (1ULL << 2)
#define PAGE_SIZE_BIT      (1ULL << 7)

#define PAGE_ADDRESS_MASK  0x000FFFFFFFFFF000ULL

#define PAGE_2MB_MASK      0x000FFFFFFFE00000ULL
#define PAGE_1GB_MASK      0x000FFFFFC0000000ULL

#define PAGE_OFFSET_MASK   0xFFFULL

#define PAGE_2MB_SIZE      0x200000ULL
#define PAGE_1GB_SIZE      0x40000000ULL

#define PAGE_FLAGS_MASK    0x80000000000001FFULL

#define PAGE_TABLE_ENTRIES 512


// ==============================================
// VMM state
// ==============================================

static uint64_t hhdm_offset = 0;

static volatile uint64_t *pml4 = NULL;

static bool initialized = false;

/* Protects page-table operations and VMM state. */
static spinlock_t vmm_lock = SPINLOCK_INIT;


// ==============================================
// Check canonical virtual address
// ==============================================

static bool is_canonical(uint64_t address)
{
    uint64_t upper = address >> 48;

    bool sign_bit = (address & (1ULL << 47)) != 0;

    if (sign_bit)
        return upper == 0xFFFF;

    return upper == 0;
}


// ==============================================
// Convert physical address to HHDM
// ==============================================

static volatile uint64_t *physical_to_hhdm(
    uint64_t physical_address
)
{
    if (physical_address > UINT64_MAX - hhdm_offset)
        return NULL;

    uint64_t virtual_address =
        hhdm_offset + physical_address;

    if (!is_canonical(virtual_address))
        return NULL;

    return (volatile uint64_t *)(uintptr_t)virtual_address;
}


// ==============================================
// Zero a page-table page
// ==============================================

static void zero_page_table(volatile uint64_t *table)
{
    if (table == NULL)
        return;

    for (uint64_t i = 0; i < PAGE_TABLE_ENTRIES; i++)
        table[i] = 0;
}


// ==============================================
// Allocate a new page-table page
// ==============================================

static volatile uint64_t *allocate_page_table(void)
{
    uint64_t physical_address = pmm_alloc();

    if (physical_address == 0)
        return NULL;

    if (physical_address & PAGE_OFFSET_MASK)
    {
        pmm_free(physical_address);
        return NULL;
    }

    if (physical_address & ~PAGE_ADDRESS_MASK)
    {
        pmm_free(physical_address);
        return NULL;
    }

    volatile uint64_t *table =
        physical_to_hhdm(physical_address);

    if (table == NULL)
    {
        pmm_free(physical_address);
        return NULL;
    }

    zero_page_table(table);

    return table;
}


// ==============================================
// Get an existing table or create one
// ==============================================

static volatile uint64_t *get_or_create_table(
    volatile uint64_t *parent,
    uint64_t index,
    bool user_access
)
{
    uint64_t entry = parent[index];

    uint64_t required_flags =
        PAGE_PRESENT | PAGE_WRITABLE;

    if (user_access)
        required_flags |= PAGE_USER;

    // Allocate a new table if the entry is absent.
    if (!(entry & PAGE_PRESENT))
    {
        volatile uint64_t *new_table =
            allocate_page_table();

        if (new_table == NULL)
            return NULL;

        uint64_t physical_address =
            (uint64_t)(uintptr_t)new_table - hhdm_offset;

        parent[index] =
            physical_address | required_flags;

        return new_table;
    }

    // A large-page entry cannot be used as a table.
    if (entry & PAGE_SIZE_BIT)
        return NULL;

    // Ensure the parent permits the requested access.
    parent[index] |= required_flags;

    return physical_to_hhdm(
        entry & PAGE_ADDRESS_MASK
    );
}


// ==============================================
// Initialize VMM
// ==============================================

bool vmm_init(uint64_t offset)
{
    if (initialized)
        return true;

    uint64_t cr4;

    asm volatile (
        "mov %%cr4, %0"
        : "=r"(cr4)
    );

    // Reject five-level paging.
    if (cr4 & (1ULL << 12))
        return false;

    uint64_t cr3;

    asm volatile (
        "mov %%cr3, %0"
        : "=r"(cr3)
    );

    cr3 &= PAGE_ADDRESS_MASK;

    if (cr3 == 0)
        return false;

    hhdm_offset = offset;

    volatile uint64_t *root =
        physical_to_hhdm(cr3);

    if (root == NULL)
        return false;

    pml4 = root;

    initialized = true;

    return true;
}


// ==============================================
// Check initialization
// ==============================================

bool vmm_is_initialized(void)
{
    return initialized;
}


// ==============================================
// Translate virtual address to physical
// ==============================================

static bool vmm_translate_locked(
    uint64_t virtual_address,
    uint64_t *physical_address
)
{
    if (!initialized || physical_address == NULL)
        return false;

    if (!is_canonical(virtual_address))
        return false;

    uint64_t pml4_index =
        (virtual_address >> 39) & 0x1FFULL;

    uint64_t pdpt_index =
        (virtual_address >> 30) & 0x1FFULL;

    uint64_t pd_index =
        (virtual_address >> 21) & 0x1FFULL;

    uint64_t pt_index =
        (virtual_address >> 12) & 0x1FFULL;


    // PML4

    uint64_t pml4_entry = pml4[pml4_index];

    if (!(pml4_entry & PAGE_PRESENT))
        return false;

    volatile uint64_t *pdpt =
        physical_to_hhdm(
            pml4_entry & PAGE_ADDRESS_MASK
        );

    if (pdpt == NULL)
        return false;


    // PDPT

    uint64_t pdpt_entry = pdpt[pdpt_index];

    if (!(pdpt_entry & PAGE_PRESENT))
        return false;

    // 1 GiB mapping
    if (pdpt_entry & PAGE_SIZE_BIT)
    {
        uint64_t base =
            pdpt_entry & PAGE_1GB_MASK;

        *physical_address =
            base | (virtual_address & (PAGE_1GB_SIZE - 1));

        return true;
    }

    volatile uint64_t *pd =
        physical_to_hhdm(
            pdpt_entry & PAGE_ADDRESS_MASK
        );

    if (pd == NULL)
        return false;


    // Page Directory

    uint64_t pd_entry = pd[pd_index];

    if (!(pd_entry & PAGE_PRESENT))
        return false;

    // 2 MiB mapping
    if (pd_entry & PAGE_SIZE_BIT)
    {
        uint64_t base =
            pd_entry & PAGE_2MB_MASK;

        *physical_address =
            base | (virtual_address & (PAGE_2MB_SIZE - 1));

        return true;
    }

    volatile uint64_t *pt =
        physical_to_hhdm(
            pd_entry & PAGE_ADDRESS_MASK
        );

    if (pt == NULL)
        return false;


    // Page Table

    uint64_t pt_entry = pt[pt_index];

    if (!(pt_entry & PAGE_PRESENT))
        return false;

    uint64_t base =
        pt_entry & PAGE_ADDRESS_MASK;

    *physical_address =
        base | (virtual_address & PAGE_OFFSET_MASK);

    return true;
}


// ==============================================
// Map a 4 KiB virtual page
// ==============================================

static bool vmm_map_page_locked(
    uint64_t virtual_address,
    uint64_t physical_address,
    uint64_t flags
)
{
    if (!initialized)
        return false;

    // Both addresses must be page-aligned.
    if ((virtual_address & PAGE_OFFSET_MASK) != 0)
        return false;

    if ((physical_address & PAGE_OFFSET_MASK) != 0)
        return false;

    if (!is_canonical(virtual_address))
        return false;

    // Physical address must fit the supported address field.
    if (physical_address & ~PAGE_ADDRESS_MASK)
        return false;

    // Reject unsupported flag bits.
    if (flags & ~PAGE_FLAGS_MASK)
        return false;

    // PRESENT is always required for a mapping.
    flags |= PAGE_PRESENT;

    bool user_access = (flags & PAGE_USER) != 0;


    // Extract page-table indices.

    uint64_t pml4_index =
        (virtual_address >> 39) & 0x1FFULL;

    uint64_t pdpt_index =
        (virtual_address >> 30) & 0x1FFULL;

    uint64_t pd_index =
        (virtual_address >> 21) & 0x1FFULL;

    uint64_t pt_index =
        (virtual_address >> 12) & 0x1FFULL;


    // PML4 -> PDPT

    volatile uint64_t *pdpt =
        get_or_create_table(
            pml4,
            pml4_index,
            user_access
        );

    if (pdpt == NULL)
        return false;


    // PDPT -> PD

    volatile uint64_t *pd =
        get_or_create_table(
            pdpt,
            pdpt_index,
            user_access
        );

    if (pd == NULL)
        return false;


    // PD -> PT

    volatile uint64_t *pt =
        get_or_create_table(
            pd,
            pd_index,
            user_access
        );

    if (pt == NULL)
        return false;


    // The final entry must not already be mapped.

    if (pt[pt_index] & PAGE_PRESENT)
        return false;


    // Install the mapping.

    pt[pt_index] =
        physical_address | flags;


    // Invalidate this virtual address in the TLB.

    asm volatile (
        "invlpg (%0)"
        :
        : "r"(virtual_address)
        : "memory"
    );

    return true;
}


// ==============================================
// Unmap a 4 KiB virtual page
// ==============================================

static bool vmm_unmap_page_locked(uint64_t virtual_address)
{
    if (!initialized)
        return false;

    if (virtual_address & PAGE_OFFSET_MASK)
        return false;

    if (!is_canonical(virtual_address))
        return false;


    uint64_t pml4_index =
        (virtual_address >> 39) & 0x1FFULL;

    uint64_t pdpt_index =
        (virtual_address >> 30) & 0x1FFULL;

    uint64_t pd_index =
        (virtual_address >> 21) & 0x1FFULL;

    uint64_t pt_index =
        (virtual_address >> 12) & 0x1FFULL;


    // PML4

    uint64_t pml4_entry = pml4[pml4_index];

    if (!(pml4_entry & PAGE_PRESENT))
        return false;

    volatile uint64_t *pdpt =
        physical_to_hhdm(
            pml4_entry & PAGE_ADDRESS_MASK
        );

    if (pdpt == NULL)
        return false;


    // PDPT

    uint64_t pdpt_entry = pdpt[pdpt_index];

    if (!(pdpt_entry & PAGE_PRESENT))
        return false;

    if (pdpt_entry & PAGE_SIZE_BIT)
        return false;

    volatile uint64_t *pd =
        physical_to_hhdm(
            pdpt_entry & PAGE_ADDRESS_MASK
        );

    if (pd == NULL)
        return false;


    // Page Directory

    uint64_t pd_entry = pd[pd_index];

    if (!(pd_entry & PAGE_PRESENT))
        return false;

    if (pd_entry & PAGE_SIZE_BIT)
        return false;

    volatile uint64_t *pt =
        physical_to_hhdm(
            pd_entry & PAGE_ADDRESS_MASK
        );

    if (pt == NULL)
        return false;


    // Page Table

    uint64_t pt_entry = pt[pt_index];

    if (!(pt_entry & PAGE_PRESENT))
        return false;


    // Remove the mapping.

    pt[pt_index] = 0;


    // Invalidate the TLB entry.

    asm volatile (
        "invlpg (%0)"
        :
        : "r"(virtual_address)
        : "memory"
    );

    return true;
}
/*
 * Public translation API.
 */
bool vmm_translate(
    uint64_t virtual_address,
    uint64_t *physical_address
)
{
    uint64_t flags = spinlock_lock_irqsave(&vmm_lock);

    bool result = vmm_translate_locked(
        virtual_address,
        physical_address
    );

    spinlock_unlock_irqrestore(&vmm_lock, flags);

    return result;
}

/*
 * Public mapping API.
 */
bool vmm_map_page(
    uint64_t virtual_address,
    uint64_t physical_address,
    uint64_t flags
)
{
    uint64_t irq_flags = spinlock_lock_irqsave(&vmm_lock);

    bool result = vmm_map_page_locked(
        virtual_address,
        physical_address,
        flags
    );

    spinlock_unlock_irqrestore(&vmm_lock, irq_flags);

    return result;
}

/*
 * Public unmapping API.
 */
bool vmm_unmap_page(uint64_t virtual_address)
{
    uint64_t flags = spinlock_lock_irqsave(&vmm_lock);

    bool result = vmm_unmap_page_locked(virtual_address);

    spinlock_unlock_irqrestore(&vmm_lock, flags);

    return result;
}
