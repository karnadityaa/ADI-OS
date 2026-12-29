#include "task.h"
#include "sched.h"
#include "irqlock.h"

#include <stddef.h>
#include <stdint.h>

#include "memory/pmm.h"
#include "memory/vmm.h"
#include "memory.h"

#define PAGE_SIZE 4096ULL

#define PAGE_PRESENT  (1ULL << 0)
#define PAGE_WRITABLE (1ULL << 1)

#define TASK_STACK_REGION 0x0000600000000000ULL

#define TASK_STACK_SLOT_SIZE \
    ((TASK_STACK_PAGES + 1ULL) * PAGE_SIZE)

static task_t tasks[TASK_MAX_COUNT];

static bool slot_used[TASK_MAX_COUNT];

static uint64_t next_task_id = 1;

static uint64_t task_count = 0;

static bool initialized = false;


// ==============================================
// Initialize task subsystem
// ==============================================

bool task_system_init(void)
{
    if (initialized)
        return true;

    if (!vmm_is_initialized())
        return false;

    for (uint64_t i = 0; i < TASK_MAX_COUNT; i++)
    {
        tasks[i] = (task_t){0};
        slot_used[i] = false;
    }

    next_task_id = 1;
    task_count = 0;

    initialized = true;

    return true;
}


// ==============================================
// Release a partially or fully allocated stack
// ==============================================

static bool release_stack(task_t *task)
{
    if (task == NULL)
        return false;

    bool success = true;

    for (uint64_t i = 0; i < TASK_STACK_PAGES; i++)
    {
        if (task->physical_pages[i] == 0)
            continue;

        uint64_t virtual_address =
            task->stack_base + i * PAGE_SIZE;

        if (task->mapped_pages[i])
        {
            if (!vmm_unmap_page(virtual_address))
            {
                success = false;
                continue;
            }

            task->mapped_pages[i] = false;
        }

        if (!pmm_free(task->physical_pages[i]))
        {
            success = false;
            continue;
        }

        task->physical_pages[i] = 0;
    }

    return success;
}


// ==============================================
// Allocate and map a kernel stack
// ==============================================

static bool allocate_stack(task_t *task, uint64_t slot)
{
    if (task == NULL || slot >= TASK_MAX_COUNT)
        return false;

    uint64_t slot_base =
        TASK_STACK_REGION + slot * TASK_STACK_SLOT_SIZE;

    // Leave the first page unmapped as the lower guard page.
    uint64_t stack_base = slot_base + PAGE_SIZE;

    // Verify the guard page and all four stack pages are unmapped.
    for (uint64_t i = 0; i <= TASK_STACK_PAGES; i++)
    {
        uint64_t physical_address;

        if (vmm_translate(
                slot_base + i * PAGE_SIZE,
                &physical_address))
        {
            return false;
        }
    }

    task->stack_base = stack_base;

    task->stack_top =
        stack_base + TASK_STACK_SIZE;

    // Allocate and map four physical pages.
    for (uint64_t i = 0; i < TASK_STACK_PAGES; i++)
    {
        uint64_t physical_address = pmm_alloc();

        if (physical_address == 0)
        {
            release_stack(task);
            return false;
        }

        task->physical_pages[i] = physical_address;

        uint64_t virtual_address =
            stack_base + i * PAGE_SIZE;

        if (!vmm_map_page(
                virtual_address,
                physical_address,
                PAGE_PRESENT | PAGE_WRITABLE))
        {
            release_stack(task);
            return false;
        }

        task->mapped_pages[i] = true;

        // Clear the newly allocated stack page.
        memset(
            (void *)(uintptr_t)virtual_address,
            0,
            PAGE_SIZE
        );
    }

    return true;
}


// ==============================================
// Temporary trampoline for a returning task
// ==============================================

static __attribute__((noreturn, naked))
void task_return_trampoline(void)
{
    __asm__(
        "call scheduler_exit_current\n"
    );
}


// ==============================================
// Construct the initial CPU context
// ==============================================

static void initialize_task_stack(task_t *task)
{
    uint64_t *stack =
        (uint64_t *)(uintptr_t)task->stack_top;

    // Nine entries keep the stack correctly aligned at entry.
    stack -= 9;

    stack[0] = 0x202; // RFLAGS: interrupts enabled

    // R15, R14, R13, R12, RBP, RBX
    for (int i = 1; i <= 6; i++)
        stack[i] = 0;

    // First instruction executed after context_switch().
    stack[7] = (uint64_t)(uintptr_t)task->entry;

    // Return address if the task function finishes.
    stack[8] = (uint64_t)(uintptr_t)task_return_trampoline;

    task->saved_rsp = (uint64_t)(uintptr_t)stack;
}


// ==============================================
// Create a task (internal)
// ==============================================

static task_id_t create_locked(void (*entry)(void))
{
    if (!initialized || entry == NULL)
        return TASK_INVALID_ID;

    if (task_count >= TASK_MAX_COUNT)
        return TASK_INVALID_ID;

    // Zero is permanently reserved as the invalid ID.
    // It also indicates that the ID space is exhausted.
    if (next_task_id == TASK_INVALID_ID)
        return TASK_INVALID_ID;

    uint64_t slot = TASK_MAX_COUNT;

    for (uint64_t i = 0; i < TASK_MAX_COUNT; i++)
    {
        if (!slot_used[i])
        {
            slot = i;
            break;
        }
    }

    if (slot == TASK_MAX_COUNT)
        return TASK_INVALID_ID;

    task_t *task = &tasks[slot];

    *task = (task_t){0};

    if (!allocate_stack(task, slot))
    {
        if (task->physical_pages[0] != 0 ||
            task->physical_pages[1] != 0 ||
            task->physical_pages[2] != 0 ||
            task->physical_pages[3] != 0)
        {
            // Keep the slot reserved if cleanup was incomplete.
            slot_used[slot] = true;
            task_count++;
        }
        else
        {
            *task = (task_t){0};
        }

        return TASK_INVALID_ID;
    }

    // Assign the ID only after successful stack allocation.
    task->id = next_task_id;

    // Never reuse IDs. Zero indicates permanent exhaustion.
    if (next_task_id == UINT64_MAX)
        next_task_id = TASK_INVALID_ID;
    else
        next_task_id++;

    task->state = TASK_NEW;
    task->entry = entry;

    initialize_task_stack(task);

    slot_used[slot] = true;
    task_count++;

    return task->id;
}


// ==============================================
// Look up a task by ID
// Caller must provide IRQ protection.
// ==============================================

task_t *task_lookup_locked(task_id_t id)
{
    if (!initialized || id == TASK_INVALID_ID)
        return NULL;

    for (uint64_t i = 0; i < TASK_MAX_COUNT; i++)
    {
        if (slot_used[i] && tasks[i].id == id)
            return &tasks[i];
    }

    return NULL;
}


// ==============================================
// Destroy an inactive task (internal)
// ==============================================

static bool destroy_locked(task_t *task)
{
    if (task != NULL && task->system)
    return false;

    if (!initialized || task == NULL)
        return false;

    uint64_t slot = TASK_MAX_COUNT;

    for (uint64_t i = 0; i < TASK_MAX_COUNT; i++)
    {
        if (&tasks[i] == task)
        {
            slot = i;
            break;
        }
    }

    if (slot == TASK_MAX_COUNT || !slot_used[slot])
        return false;

    // Do not release a stack while its task is running.
    if (task->state == TASK_RUNNING || task->registered)
        return false;

    if (!release_stack(task))
        return false;

    *task = (task_t){0};

    slot_used[slot] = false;
    task_count--;

    return true;
}


// ==============================================
// Public task creation API
// ==============================================

task_id_t task_create(void (*entry)(void))
{
    uint64_t flags = irq_save();

    task_id_t id = create_locked(entry);

    irq_restore(flags);

    return id;
}


// ==============================================
// Public task destruction API
// ==============================================

bool task_destroy(task_id_t id)
{
    uint64_t flags = irq_save();

    task_t *task = task_lookup_locked(id);

    bool result = destroy_locked(task);

    irq_restore(flags);

    return result;
}


// ==============================================
// Get number of allocated tasks
// ==============================================

uint64_t task_get_count(void)
{
    return task_count;
}
