
#include "scheduler_tests.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "scheduler/sched.h"
#include "time/timekeeping.h"
#include "drivers/serial.h"

#define SCHEDULER_BASE_TASK_COUNT 2

static volatile uint64_t task_a_counter = 0;
static volatile uint64_t task_b_counter = 0;

static volatile char execution_trace[10];
static volatile uint64_t trace_index = 0;

static volatile uint64_t stale_id_test_counter = 0;

static void stale_id_test_task(void)
{
    stale_id_test_counter++;
    scheduler_exit_current();
}


// ==============================================
// Cooperative round-robin test tasks
// ==============================================

static void scheduler_test_task_a(void)
{
    for (uint64_t i = 0; i < 5; i++)
    {
        task_a_counter++;
        execution_trace[trace_index++] = 'A';
        scheduler_yield();
    }

    scheduler_exit_current();
}

static void scheduler_test_task_b(void)
{
    for (uint64_t i = 0; i < 5; i++)
    {
        task_b_counter++;
        execution_trace[trace_index++] = 'B';
        scheduler_yield();
    }

    scheduler_exit_current();
}


// ==============================================
// Sleep and unblock tests
// ==============================================

static task_id_t waiter = TASK_INVALID_ID;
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

    wake_ok = uptime_ms() - before >= 30 &&
        scheduler_unblock(waiter);
}

static bool test_sleep_and_unblock(void)
{
    woken = false;
    wake_ok = false;

    waiter = task_create(waiter_task);
    task_id_t sleeper = task_create(sleeper_task);

    if (waiter == TASK_INVALID_ID ||
        sleeper == TASK_INVALID_ID)
    {
        if (waiter != TASK_INVALID_ID)
            task_destroy(waiter);

        if (sleeper != TASK_INVALID_ID)
            task_destroy(sleeper);

        return false;
    }

    if (!scheduler_add_task(waiter))
    {
        task_destroy(waiter);
        task_destroy(sleeper);
        return false;
    }

    if (!scheduler_add_task(sleeper))
    {
        scheduler_remove_task(waiter);
        task_destroy(waiter);
        task_destroy(sleeper);
        return false;
    }

    scheduler_start();

    // The reaper must have reclaimed both application tasks.
    bool success = woken && wake_ok &&
        scheduler_get_current() == TASK_INVALID_ID &&
        task_get_count() == SCHEDULER_BASE_TASK_COUNT;

    if (success)
        serial_print("DEBUG: Sleep and unblock test passed\r\n");

    return success;
}


// ==============================================
// Timer-based preemption tests
// ==============================================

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

    task_id_t a = task_create(spin_a);
    task_id_t b = task_create(spin_b);

    if (a == TASK_INVALID_ID || b == TASK_INVALID_ID)
    {
        if (a != TASK_INVALID_ID)
            task_destroy(a);

        if (b != TASK_INVALID_ID)
            task_destroy(b);

        return false;
    }

    if (!scheduler_add_task(a))
    {
        task_destroy(a);
        task_destroy(b);
        return false;
    }

    if (!scheduler_add_task(b))
    {
        scheduler_remove_task(a);
        task_destroy(a);
        task_destroy(b);
        return false;
    }

    scheduler_start();

    // IDs remain safe to retain after the reaper destroys their tasks.
    bool success = spin_switches[0] >= 3 &&
        spin_switches[1] >= 3 &&
        scheduler_get_current() == TASK_INVALID_ID &&
        task_get_count() == SCHEDULER_BASE_TASK_COUNT;

    if (success)
        serial_print("DEBUG: Preemption test passed\r\n");

    return success;
}

// ==============================================
// Stale task ID regression test
// ==============================================

static bool test_stale_task_id(void)
{
    stale_id_test_counter = 0;

    // Create Task A.
    task_id_t old_id = task_create(stale_id_test_task);

    if (old_id == TASK_INVALID_ID)
        return false;

    if (!scheduler_add_task(old_id))
    {
        task_destroy(old_id);
        return false;
    }

    // Run Task A and allow the reaper to reclaim it.
    scheduler_start();

    if (stale_id_test_counter != 1 ||
        task_get_count() != SCHEDULER_BASE_TASK_COUNT)
    {
        return false;
    }

    // Create Task B. Its slot may be reused, but its ID must differ.
    task_id_t new_id = task_create(stale_id_test_task);

    if (new_id == TASK_INVALID_ID)
        return false;

    if (new_id == old_id)
    {
        task_destroy(new_id);
        return false;
    }

    // Old ID must not operate on Task B.
    bool stale_rejected =
        !task_destroy(old_id) &&
        !scheduler_remove_task(old_id) &&
        !scheduler_unblock(old_id);

    if (!stale_rejected)
    {
        task_destroy(new_id);
        return false;
    }

    // Task B must still be valid and runnable.
    if (!scheduler_add_task(new_id))
    {
        task_destroy(new_id);
        return false;
    }

    scheduler_start();

    bool success =
        stale_id_test_counter == 2 &&
        scheduler_get_current() == TASK_INVALID_ID &&
        task_get_count() == SCHEDULER_BASE_TASK_COUNT;

    if (success)
        serial_print("DEBUG: Stale task ID test passed\r\n");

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

    if (task_get_count() != SCHEDULER_BASE_TASK_COUNT)
        return false;

    task_id_t task_a = task_create(scheduler_test_task_a);

    if (task_a == TASK_INVALID_ID)
        return false;

    task_id_t task_b = task_create(scheduler_test_task_b);

    if (task_b == TASK_INVALID_ID)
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

    // The reaper should have reclaimed both tasks before returning.
    bool success =
        task_a_counter == 5 &&
        task_b_counter == 5 &&
        trace_correct &&
        scheduler_get_current() == TASK_INVALID_ID &&
        task_get_count() == SCHEDULER_BASE_TASK_COUNT;

    if (!success)
        return false;

    serial_print("DEBUG: Scheduler round-robin tests passed\r\n");

    return test_sleep_and_unblock() &&
       test_preemption() &&
       test_stale_task_id();
}
