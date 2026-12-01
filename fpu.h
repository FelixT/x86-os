#ifndef FPU_H
#define FPU_H

#include "stdbool.h"
#include "tasks.h"

void fpu_enable();
void fpu_task_switch(task_state_t *task);
bool fpu_handler();
void fpu_cleanup(task_state_t *task);
void fpu_init();
void fpu_save(task_state_t *task);
void fpu_restore(task_state_t *task);
void fpu_save_routine(task_state_t *task);
void fpu_restore_routine(task_state_t *task);

#endif