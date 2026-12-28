#include "scheduler_tests.h"

#include <stddef.h>
#include <stdint.h>

#include "scheduler/sched.h"
#include "time/timekeeping.h"

static volatile uint64_t task_a_counter = 0;
static volatile uint64_t task_b_counter = 0;

static volatile char execution_trace[10];
static volatile uint64_t trace_index = 0;


// ==============================================
// Test task A
// ==============================================

static void scheduler_test_task_a(void)
{
    for (uint64_t i = 0; i < 5; i++)
    {
        task_a_counter++;
        execution_trace[trace_index++] = 'A';
        scheduler_yield();
    }

    scheduler_block_current();

    // A blocked task must never continue executing.
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}


// ==============================================
// Test task B
// ==============================================

static void scheduler_test_task_b(void)
{
    for (uint64_t i = 0; i < 5; i++)
    {
        task_b_counter++;
        execution_trace[trace_index++] = 'B';
        scheduler_yield();
    }

    scheduler_block_current();

    // A blocked task must never continue executing.
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}


static task_t *waiter;
static volatile bool woken;
static volatile bool wake_ok;

static void waiter_task(void)
{
    scheduler_block_current();
    woken = true;
}

static void sleeper_task(void)
{
    uint64_t before = uptime_ms();
    sleep_ms(30);
    wake_ok = uptime_ms() - before >= 30 && scheduler_unblock(waiter);
}

static bool test_sleep_and_unblock(void)
{
    woken = false;
    wake_ok = false;

    waiter = task_create(waiter_task);
    task_t *sleeper = task_create(sleeper_task);

    if (!scheduler_add_task(waiter) || !scheduler_add_task(sleeper))
        return false;

    scheduler_start();

    bool success = woken && wake_ok &&
        waiter->state == TASK_TERMINATED &&
        sleeper->state == TASK_TERMINATED;

    success = scheduler_remove_task(waiter) && success;
    success = scheduler_remove_task(sleeper) && success;
    success = task_destroy(waiter) && success;
    success = task_destroy(sleeper) && success;

    return success;
}


// ==============================================
// Run cooperative scheduler tests
// ==============================================

bool scheduler_tests_run(void)
{
    task_a_counter = 0;
    task_b_counter = 0;
    trace_index = 0;

    if (!scheduler_init())
        return false;

    task_t *task_a = task_create(scheduler_test_task_a);

    if (task_a == NULL)
        return false;

    task_t *task_b = task_create(scheduler_test_task_b);

    if (task_b == NULL)
    {
        task_destroy(task_a);
        return false;
    }

    if (!scheduler_add_task(task_a))
    {
        task_destroy(task_a);
        task_destroy(task_b);
        return false;
    }

    if (!scheduler_add_task(task_b))
    {
        scheduler_remove_task(task_a);
        task_destroy(task_a);
        task_destroy(task_b);
        return false;
    }

    scheduler_start();

    static const char expected_trace[10] = {
        'A', 'B', 'A', 'B', 'A',
        'B', 'A', 'B', 'A', 'B'
    };

    bool trace_correct = (trace_index == 10);

    for (uint64_t i = 0; i < 10 && trace_correct; i++)
    {
        if (execution_trace[i] != expected_trace[i])
            trace_correct = false;
    }

    // Both tasks should have blocked and returned control here.
    bool success =
    task_a_counter == 5 &&
    task_b_counter == 5 &&
    trace_correct &&
    task_a->state == TASK_BLOCKED &&
    task_b->state == TASK_BLOCKED &&
    scheduler_get_current() == NULL;

    // Both tasks have stopped running. Remove them before freeing stacks.
    if (!scheduler_remove_task(task_a))
        success = false;

    if (!scheduler_remove_task(task_b))
        success = false;

    if (!task_destroy(task_a))
        success = false;

    if (!task_destroy(task_b))
        success = false;

    return success && test_sleep_and_unblock();
}
