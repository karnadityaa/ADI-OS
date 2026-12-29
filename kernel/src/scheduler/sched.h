#ifndef SCHED_H
#define SCHED_H

#include <stdbool.h>
#include <stdint.h>

#include "task.h"

bool scheduler_init(void);

bool scheduler_add_task(task_id_t id);
bool scheduler_remove_task(task_id_t id);

void scheduler_start(void);
void scheduler_yield(void);
void scheduler_tick(void);
void scheduler_block_current(void);
void scheduler_exit_current(void);
void scheduler_sleep_current(uint64_t ticks);

bool scheduler_unblock(task_id_t id);

task_id_t scheduler_get_current(void);

#endif