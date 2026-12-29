/*
 * Aether-x86 OS - Cooperative + Quantum-Accounted Kernel Multitasking (Stage 1)
 */
#ifndef AETHER_SCHED_H
#define AETHER_SCHED_H

#include "types.h"

#define SCHED_MAX_TASKS 16

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_DEAD
} task_state_t;

typedef struct {
    int          pid;
    char         name[24];
    task_state_t state;
    uint32_t     cpu_ticks;
    uint32_t     switches;
    uint32_t     stack_size;
    bool         stack_ok;
} task_info_t;

typedef void (*task_entry_t)(void *arg);

void        sched_init(void);
int         sched_spawn(const char *name, task_entry_t entry, void *arg, uint32_t stack_size);
void        sched_yield(void);
void        sched_sleep_ms(uint32_t ms);
void        sched_exit(void);
void        sched_tick(void);
bool        sched_need_resched(void);
const char *sched_current_name(void);
int         sched_current_pid(void);
int         sched_get_count(void);
bool        sched_get_info(int idx, task_info_t *out);
uint32_t    sched_get_total_switches(void);

#endif
