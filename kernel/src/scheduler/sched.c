#include "sched.h"

#include <stddef.h>

#include "context_switch.h"
#include "../drivers/lapic_timer.h"

static task_t *registered_tasks[TASK_MAX_COUNT];

static uint64_t registered_count = 0;

static task_t *current_task = NULL;

static uint64_t bootstrap_rsp = 0;

static bool initialized = false;


// ==============================================
// Initialize the scheduler
// ==============================================

bool scheduler_init(void)
{
    if (initialized)
        return true;

    if (!task_system_init())
        return false;

    for (uint64_t i = 0; i < TASK_MAX_COUNT; i++)
        registered_tasks[i] = NULL;

    registered_count = 0;
    current_task = NULL;
    bootstrap_rsp = 0;

    initialized = true;

    return true;
}


// ==============================================
// Register a newly created task
// ==============================================

bool scheduler_add_task(task_t *task)
{
    if (!initialized || task == NULL)
        return false;

    if (registered_count >= TASK_MAX_COUNT)
        return false;

    if (task->state != TASK_NEW || task->saved_rsp == 0)
        return false;

    // Prevent duplicate registration.
    for (uint64_t i = 0; i < registered_count; i++)
    {
        if (registered_tasks[i] == task)
            return false;
    }

    registered_tasks[registered_count++] = task;
    task->registered = true;

    return true;
}

// ==============================================
// Remove an inactive task from the scheduler
// ==============================================

bool scheduler_remove_task(task_t *task)
{
    if (!initialized || task == NULL)
        return false;

    // Never remove the currently executing task.
    if (task == current_task)
        return false;

    for (uint64_t i = 0; i < registered_count; i++)
    {
        if (registered_tasks[i] != task)
            continue;

        if (task->state == TASK_RUNNING)
            return false;

        // Compact the registry to preserve round-robin order.
        for (uint64_t j = i; j + 1 < registered_count; j++)
        {
            registered_tasks[j] = registered_tasks[j + 1];
        }

        registered_count--;
        task->registered = false;
        registered_tasks[registered_count] = NULL;

        return true;
    }

    return false;
}


// ==============================================
// Find the index of the current task
// ==============================================

static uint64_t current_task_index(void)
{
    for (uint64_t i = 0; i < registered_count; i++)
    {
        if (registered_tasks[i] == current_task)
            return i;
    }

    return registered_count;
}


// ==============================================
// Select the next runnable task
// ==============================================

static task_t *select_next_task(uint64_t start_index)
{
    for (uint64_t offset = 0; offset < registered_count; offset++)
    {
        task_t *candidate =
            registered_tasks[(start_index + offset) % registered_count];

        if (candidate->state == TASK_NEW ||
            candidate->state == TASK_READY)
        {
            return candidate;
        }
    }

    return NULL;
}

// Make tasks whose sleep has ended runnable.
// Returns true if any task is still sleeping.
static bool wake_sleepers(void)
{
    uint64_t now = lapic_timer_get_ticks();
    bool still_sleeping = false;

    for (uint64_t i = 0; i < registered_count; i++)
    {
        task_t *task = registered_tasks[i];

        if (task->state != TASK_SLEEPING)
            continue;

        if (now >= task->wake_tick)
            task->state = TASK_READY;
        else
            still_sleeping = true;
    }

    return still_sleeping;
}

// ==============================================
// Start scheduling from the bootstrap context
// ==============================================

void scheduler_start(void)
{
    if (!initialized || current_task != NULL)
        return;

    task_t *next = select_next_task(0);

    if (next == NULL)
        return;

    next->state = TASK_RUNNING;
    current_task = next;

    // Save the kernel's bootstrap stack and enter the first task.
    context_switch(&bootstrap_rsp, next->saved_rsp);
}


// ==============================================
// Schedule another task from the current task
// ==============================================

static void schedule_current(void)
{
    if (!initialized || current_task == NULL)
        return;

    task_t *previous = current_task;

    uint64_t previous_index = current_task_index();

    if (previous_index == registered_count)
        return;

    task_t *next;

    for (;;)
    {
        bool sleeping = wake_sleepers();

        // The search ends at the previous task, so others go first.
        next = select_next_task(previous_index + 1);

        if (next != NULL || !sleeping)
            break;

        // Idle until the next timer interrupt.
        __asm__ volatile ("sti; hlt" ::: "memory");
    }

    if (next == previous)
    {
        previous->state = TASK_RUNNING;
        return;
    }

    if (next == NULL)
    {
        // No runnable task: return to the bootstrap context.
        current_task = NULL;

        context_switch(
            &previous->saved_rsp,
            bootstrap_rsp
        );

        return;
    }

    next->state = TASK_RUNNING;
    current_task = next;

    context_switch(
        &previous->saved_rsp,
        next->saved_rsp
    );
}


// ==============================================
// Cooperatively yield the CPU
// ==============================================

void scheduler_yield(void)
{
    if (!initialized || current_task == NULL)
        return;

    current_task->state = TASK_READY;

    schedule_current();
}


// ==============================================
// Block the currently running task
// ==============================================

void scheduler_block_current(void)
{
    if (!initialized || current_task == NULL)
        return;

    current_task->state = TASK_BLOCKED;

    schedule_current();
}



void scheduler_exit_current(void)
{
    if (current_task != NULL)
    {
        current_task->state = TASK_TERMINATED;
        schedule_current();
    }

    for (;;)
        __asm__ volatile ("cli; hlt");
}


void scheduler_sleep_current(uint64_t ticks)
{
    if (!initialized || current_task == NULL)
        return;

    current_task->wake_tick = lapic_timer_get_ticks() + ticks;
    current_task->state = TASK_SLEEPING;

    schedule_current();
}

bool scheduler_unblock(task_t *task)
{
    if (!initialized || task == NULL || !task->registered ||
        task->state != TASK_BLOCKED)
    {
        return false;
    }

    task->state = TASK_READY;
    return true;
}


// ==============================================
// Get the currently running task
// ==============================================

task_t *scheduler_get_current(void)
{
    return current_task;
}
