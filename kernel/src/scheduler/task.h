#ifndef TASK_H
#define TASK_H

#include <stdint.h>
#include <stdbool.h>

typedef uint64_t task_id_t;

#define TASK_INVALID_ID 0ULL

#define TASK_MAX_COUNT       16
#define TASK_STACK_PAGES     4
#define TASK_STACK_SIZE      (TASK_STACK_PAGES * 4096ULL)

typedef enum
{
    TASK_UNUSED = 0,
    TASK_NEW,
    TASK_READY,
    TASK_RUNNING,
    TASK_BLOCKED,
    TASK_TERMINATED,
    TASK_SLEEPING
} task_state_t;

typedef struct task
{
    uint64_t id;
    task_state_t state;
    bool registered;
    bool system;
    uint64_t wake_tick;
    void (*entry)(void);
    uint64_t stack_base;
    uint64_t stack_top;
    uint64_t saved_rsp;
    uint64_t physical_pages[TASK_STACK_PAGES];
    bool mapped_pages[TASK_STACK_PAGES];
} task_t;

bool task_system_init(void);

task_id_t task_create(void (*entry)(void));

bool task_destroy(task_id_t id);

// Internal lookup. Caller must provide IRQ protection.
task_t *task_lookup_locked(task_id_t id);

uint64_t task_get_count(void);

#endif
