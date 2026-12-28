#ifndef MEMORY_TESTS_H
#define MEMORY_TESTS_H

#include <stdint.h>
#include <stdbool.h>

bool memory_test_pmm(void);

bool memory_test_vmm_translation(
    uint64_t pml4_virtual,
    uint64_t current_cr3
);

bool memory_test_vmm_mapping(void);

bool memory_tests_run(
    uint64_t pml4_virtual,
    uint64_t current_cr3
);

#endif
