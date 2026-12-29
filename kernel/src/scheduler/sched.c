#include "sched.h"

#include <stddef.h>

#include "context_switch.h"
#include "irqlock.h"
#include "../drivers/lapic_timer.h"

static task_t *registered_tasks[TASK_MAX_COUNT];

static uint64_t registered_count = 0;

static task_t *current_task = NULL;

static uint64_t bootstrap_rsp = 0;

static bool initialized = false;

// Runs when every application task is waiting. Not in the registry.
static task_t *idle_task = NULL;

// Cleans up terminated tasks on its own stack.
static task_t *reaper_task = NULL;

// Indicates that terminated tasks need cleanup.
static bool reaper_pending = false;

#define TIME_SLICE_TICKS 5   // 50 ms at 100 Hz
static uint64_t slice_ticks = 0;
static uint64_t next_slot = 0;
static void reaper_loop(void);
static bool add_task_locked(task_t *task);
static bool remove_task_locked(task_t *task);
static bool has_live_tasks(void);
static void schedule_current(void);

static void idle_loop(void)
{
    for (;;)
        __asm__ volatile ("sti; hlt" ::: "memory");
}

static void reaper_loop(void)
{
    for (;;)
    {
        uint64_t flags = irq_save();

        if (!reaper_pending)
        {
            reaper_task->state = TASK_BLOCKED;
            schedule_current();
            irq_restore(flags);
            continue;
        }

        reaper_pending = false;

        uint64_t i = 0;

        while (i < registered_count)
        {
            task_t *task = registered_tasks[i];

            if (task != reaper_task &&
                task->state == TASK_TERMINATED)
            {
                if (remove_task_locked(task))
                {
                    if (!task_destroy(task->id))
                    {
                        // Restore the task at its original registry position.
                        for (uint64_t j = registered_count; j > i; j--)
                            registered_tasks[j] = registered_tasks[j - 1];

                        registered_tasks[i] = task;
                        registered_count++;
                        task->registered = true;

                        // Skip this failed task and continue with the next one.
                        i++;
                    }
                }
                else
                {
                    i++;
                }
            }
            else
            {
                i++;
            }
        }

        irq_restore(flags);
    }
}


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
    next_slot = 0;
    slice_ticks = 0;

    task_id_t idle_id = task_create(idle_loop);

    if (idle_id == TASK_INVALID_ID)
        return false;

    uint64_t flags = irq_save();
    idle_task = task_lookup_locked(idle_id);
    irq_restore(flags);

    if (idle_task == NULL)
    {
        task_destroy(idle_id);
        return false;
    }

    task_id_t reaper_id = task_create(reaper_loop);

    if (reaper_id == TASK_INVALID_ID)
    {
        task_destroy(idle_id);
        idle_task = NULL;
        return false;
    }

    flags = irq_save();
    reaper_task = task_lookup_locked(reaper_id);
    irq_restore(flags);

    if (reaper_task == NULL)
    {
        task_destroy(reaper_id);
        task_destroy(idle_id);

        idle_task = NULL;
        return false;
    }

    reaper_pending = false;
    initialized = true;

    if (!add_task_locked(reaper_task))
    {
        initialized = false;

        task_destroy(reaper_task->id);
        task_destroy(idle_task->id);

        reaper_task = NULL;
        idle_task = NULL;

        return false;
    }

    // The reaper sleeps until terminated tasks need cleanup.
    reaper_task->state = TASK_BLOCKED;

    // Callers must not remove or destroy these.
    idle_task->system = true;
    reaper_task->system = true;

    return true;

    // Callers must not remove or destroy these.
    idle_task->system = true;
    reaper_task->system = true;
}


// ==============================================
// Register a newly created task
// ==============================================

static bool add_task_locked(task_t *task)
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

static bool remove_task_locked(task_t *task)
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
// Select the next runnable task (round robin)
// ==============================================

static task_t *select_next_task(void)
{
    for (uint64_t offset = 0; offset < registered_count; offset++)
    {
        uint64_t index = (next_slot + offset) % registered_count;
        task_t *candidate = registered_tasks[index];

        if (candidate->state == TASK_NEW ||
            candidate->state == TASK_READY)
        {
            next_slot = index + 1;
            return candidate;
        }
    }

    return NULL;
}

// Make tasks whose sleep period has ended runnable.

static void wake_sleepers(void)
{
    uint64_t now = lapic_timer_get_ticks();

    for (uint64_t i = 0; i < registered_count; i++)
    {
        task_t *task = registered_tasks[i];

        if (task->state != TASK_SLEEPING)
            continue;

        if (now >= task->wake_tick)
            task->state = TASK_READY;
    }
}

// Check whether any registered task is still alive.
static bool has_live_tasks(void)
{
    for (uint64_t i = 0; i < registered_count; i++)
    {
        task_t *task = registered_tasks[i];

        if (task == reaper_task)
            continue;

        if (task->state != TASK_TERMINATED &&
            task->state != TASK_UNUSED)
        {
            return true;
        }
    }

    return false;
}

// ==============================================
// Public entry points. Interrupts stay off while
// scheduler data changes. context_switch() saves
// RFLAGS, so each task gets its own state back.
// ==============================================

bool scheduler_add_task(task_id_t id)
{
    uint64_t flags = irq_save();

    task_t *task = task_lookup_locked(id);
    bool result = add_task_locked(task);

    irq_restore(flags);

    return result;
}

bool scheduler_remove_task(task_id_t id)
{
    uint64_t flags = irq_save();

    task_t *task = task_lookup_locked(id);
    bool result = task != NULL && !task->system &&
        remove_task_locked(task);

    irq_restore(flags);

    return result;
}

// Call with interrupts disabled.
static void switch_to(task_t *next)
{
    task_t *previous = current_task;

    slice_ticks = 0;
    next->state = TASK_RUNNING;
    current_task = next;

    if (next != previous)
        context_switch(&previous->saved_rsp, next->saved_rsp);
}

// ==============================================
// Schedule the next runnable task
// ==============================================

static void schedule_current(void)
{
    task_t *previous = current_task;

    wake_sleepers();

    task_t *next = select_next_task();

    if (next == NULL)
    {
        if (previous != idle_task &&
            previous->state == TASK_READY)
        {
            next = previous;
        }
        else if (has_live_tasks())
        {
            next = idle_task;
        }
    }

    if (next != NULL)
    {
        switch_to(next);
        return;
    }

    // All registered tasks have terminated.
    current_task = NULL;
    context_switch(&previous->saved_rsp, bootstrap_rsp);
}


void scheduler_start(void)
{
    uint64_t flags = irq_save();

    if (initialized && current_task == NULL)
    {
        next_slot = 0;
        task_t *next = select_next_task();

        if (next != NULL)
        {
            slice_ticks = 0;
            next->state = TASK_RUNNING;
            current_task = next;
            context_switch(&bootstrap_rsp, next->saved_rsp);
        }
    }

    irq_restore(flags);
}

// Called by the timer interrupt, after the EOI.
void scheduler_tick(void)
{
    if (!initialized || current_task == NULL)
        return;

    if (current_task != idle_task)
    {
        if (++slice_ticks < TIME_SLICE_TICKS)
            return;

        current_task->state = TASK_READY;
    }

    schedule_current();
}

static void leave_current(task_state_t state)
{
    uint64_t flags = irq_save();

    if (initialized && current_task != NULL && current_task != idle_task)
    {
        current_task->state = state;

        // Wake the reaper when an application task terminates.
        if (state == TASK_TERMINATED && reaper_task != NULL)
        {
            reaper_pending = true;

            if (reaper_task->state == TASK_BLOCKED)
                reaper_task->state = TASK_READY;
        }

        schedule_current();
    }

    irq_restore(flags);
}

void scheduler_yield(void)
{
    leave_current(TASK_READY);
}

void scheduler_block_current(void)
{
    leave_current(TASK_BLOCKED);
}

void scheduler_exit_current(void)
{
    leave_current(TASK_TERMINATED);

    for (;;)
        __asm__ volatile ("cli; hlt");
}

void scheduler_sleep_current(uint64_t ticks)
{
    uint64_t flags = irq_save();

    if (initialized && current_task != NULL && current_task != idle_task)
    {
        current_task->wake_tick = lapic_timer_get_ticks() + ticks;
        current_task->state = TASK_SLEEPING;
        schedule_current();
    }

    irq_restore(flags);
}

bool scheduler_unblock(task_id_t id)
{
    uint64_t flags = irq_save();

    task_t *task = task_lookup_locked(id);

    bool result = initialized &&
        task != NULL &&
        task->registered &&
        task->state == TASK_BLOCKED;

    if (result)
        task->state = TASK_READY;

    irq_restore(flags);

    return result;
}


// ==============================================
// Get the currently running task
// ==============================================

task_id_t scheduler_get_current(void)
{
    uint64_t flags = irq_save();

    task_id_t id = current_task != NULL
        ? current_task->id
        : TASK_INVALID_ID;

    irq_restore(flags);

    return id;
}
