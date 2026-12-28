#include "scheduler_tests.h"

#include <stddef.h>
#include <stdint.h>

#include "scheduler/sched.h"
#include "time/timekeeping.h"
#include "drivers/serial.h"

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


static volatile uint64_t spin_count[2];
static volatile uint64_t spin_switches[2];

// Never yields: only the timer can take the CPU away.
static void spin(int self)
{
    uint64_t end = uptime_ms() + 500;
    uint64_t seen = spin_count[!self];

    while (uptime_ms() < end)
    {
        spin_count[self]++;

        if (spin_count[!self] != seen)
        {
            seen = spin_count[!self];
            spin_switches[self]++;
        }
    }
}

static void spin_a(void) { spin(0); }
static void spin_b(void) { spin(1); }

static bool test_preemption(void)
{
    spin_count[0] = spin_count[1] = 0;
    spin_switches[0] = spin_switches[1] = 0;

    task_t *a = task_create(spin_a);
    task_t *b = task_create(spin_b);

    if (!scheduler_add_task(a) || !scheduler_add_task(b))
        return false;

    scheduler_start();

    // Each must have seen the other make progress several times.
    bool success = spin_switches[0] >= 3 && spin_switches[1] >= 3;

    success = scheduler_remove_task(a) && success;
    success = scheduler_remove_task(b) && success;
    success = task_destroy(a) && success;
    success = task_destroy(b) && success;

    if (success)
        serial_print("DEBUG: Preemption test passed\r\n");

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

    return success && test_sleep_and_unblock() && test_preemption();
}
