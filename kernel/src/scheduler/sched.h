#ifndef SCHED_H
#define SCHED_H

#include <stdbool.h>
#include <stdint.h>

#include "task.h"

bool scheduler_init(void);
bool scheduler_add_task(task_t *task);
bool scheduler_remove_task(task_t *task);

void scheduler_start(void);
void scheduler_yield(void);
void scheduler_block_current(void);
void scheduler_exit_current(void);

task_t *scheduler_get_current(void);

#endif