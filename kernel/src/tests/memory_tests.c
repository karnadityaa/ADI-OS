#include "memory_tests.h"

#include "../memory/pmm.h"
#include "../memory/vmm.h"
#include "../drivers/serial.h"

#include <stdint.h>
#include <stdbool.h>


// --------------------------------------------------
// Physical Memory Manager Test
// --------------------------------------------------

bool memory_test_pmm(void)
{
    uint64_t free_before = pmm_get_free_pages();

    uint64_t page1 = pmm_alloc();
    uint64_t page2 = pmm_alloc();
    uint64_t page3 = pmm_alloc();

    if (page1 == 0 || page2 == 0 || page3 == 0) {
        if (page1 != 0) pmm_free(page1);
        if (page2 != 0) pmm_free(page2);
        if (page3 != 0) pmm_free(page3);

        serial_print("ERROR: PMM allocation failed\r\n");
        return false;
    }

    if (page1 % 4096 != 0 ||
        page2 % 4096 != 0 ||
        page3 % 4096 != 0) {
        pmm_free(page1);
        pmm_free(page2);
        pmm_free(page3);

        serial_print("ERROR: PMM alignment test failed\r\n");
        return false;
    }

    if (page1 == page2 ||
        page2 == page3 ||
        page1 == page3) {
        pmm_free(page1);
        pmm_free(page2);
        pmm_free(page3);

        serial_print("ERROR: PMM uniqueness test failed\r\n");
        return false;
    }

    if (!pmm_free(page2)) {
        pmm_free(page1);
        pmm_free(page3);

        serial_print("ERROR: PMM free test failed\r\n");
        return false;
    }

    if (!pmm_free(page1)) {
        pmm_free(page3);

        serial_print("ERROR: PMM free test failed\r\n");
        return false;
    }

    if (!pmm_free(page3)) {
        serial_print("ERROR: PMM free test failed\r\n");
        return false;
    }

    // Verify double-free rejection.
    if (pmm_free(page1)) {
        serial_print("ERROR: PMM accepted double-free\r\n");
        return false;
    }

    // Verify unaligned-free rejection.
    if (pmm_free(page2 + 1)) {
        serial_print("ERROR: PMM accepted unaligned free\r\n");
        return false;
    }

    // Verify that all allocated pages were returned.
    if (pmm_get_free_pages() != free_before) {
        serial_print("ERROR: PMM free-page count mismatch\r\n");
        return false;
    }

    serial_print("DEBUG: PMM allocation tests passed\r\n");

    return true;
}


// --------------------------------------------------
// VMM Address Translation Test
// --------------------------------------------------

bool memory_test_vmm_translation(
    uint64_t pml4_virtual,
    uint64_t current_cr3
)
{
    uint64_t translated_address = 0;

    if (!vmm_translate(pml4_virtual, &translated_address)) {
        serial_print("ERROR: VMM translation failed\r\n");
        return false;
    }

    if (translated_address != current_cr3) {
        serial_print("ERROR: PML4 translation mismatch\r\n");
        return false;
    }

    serial_print("DEBUG: VMM address translation passed\r\n");

    return true;
}


// --------------------------------------------------
// VMM Mapping Test
// --------------------------------------------------

bool memory_test_vmm_mapping(void)
{
    // Allocate a physical page.
    uint64_t test_physical = pmm_alloc();

    if (test_physical == 0) {
        serial_print("ERROR: VMM test allocation failed\r\n");
        return false;
    }

    // Choose an unused virtual address.
    // This must not overlap existing kernel or HHDM mappings.
    uint64_t test_virtual = 0x0000400000000000ULL;

    // Create the mapping.
    if (!vmm_map_page(
            test_virtual,
            test_physical,
            0x03ULL))
    {
        pmm_free(test_physical);
        serial_print("ERROR: VMM mapping creation failed\r\n");
        return false;
    }

    // Verify the translation.
    uint64_t test_translated = 0;

    if (!vmm_translate(test_virtual, &test_translated)) {
        vmm_unmap_page(test_virtual);
        pmm_free(test_physical);

        serial_print("ERROR: VMM mapping translation failed\r\n");
        return false;
    }

    if (test_translated != test_physical) {
        vmm_unmap_page(test_virtual);
        pmm_free(test_physical);

        serial_print("ERROR: VMM physical address mismatch\r\n");
        return false;
    }

    // Write and read a test value.
    volatile uint64_t *test_pointer =
        (volatile uint64_t *)(uintptr_t)test_virtual;

    *test_pointer = 0xAD10AD10CAFEBEEFULL;

    if (*test_pointer != 0xAD10AD10CAFEBEEFULL) {
        vmm_unmap_page(test_virtual);
        pmm_free(test_physical);

        serial_print("ERROR: VMM memory read/write test failed\r\n");
        return false;
    }

    // Remove the mapping.
    if (!vmm_unmap_page(test_virtual)) {
        serial_print("ERROR: VMM unmapping failed\r\n");
        return false;
    }

    // Verify that the mapping no longer exists.
    if (vmm_translate(test_virtual, &test_translated)) {
        serial_print("ERROR: VMM mapping still exists after unmap\r\n");
        return false;
    }

    // Free the physical page.
    if (!pmm_free(test_physical)) {
        serial_print("ERROR: VMM test page free failed\r\n");
        return false;
    }

    serial_print("DEBUG: VMM mapping test passed\r\n");

    return true;
}


// --------------------------------------------------
// Run All Memory Tests
// --------------------------------------------------

bool memory_tests_run(
    uint64_t pml4_virtual,
    uint64_t current_cr3
)
{
    if (!memory_test_vmm_translation(
            pml4_virtual,
            current_cr3))
        return false;

    if (!memory_test_vmm_mapping())
        return false;

    if (!vmm_is_initialized()) {
        serial_print("ERROR: VMM initialization check failed\r\n");
        return false;
    }

    serial_print("DEBUG: VMM initialization check passed\r\n");

    if (!memory_test_pmm())
        return false;

    return true;
}
