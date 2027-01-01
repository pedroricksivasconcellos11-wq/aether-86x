/*
 * Aether-x86 OS - Kernel Task Scheduler (Stage 1)
 *
 * Real kernel threads with independent heap-allocated stacks, stack canary
 * verification, real x86 ctx_switch(), sleep timers, and PIT tick accounting.
 */
#include "sched.h"
#include "kheap.h"
#include "timer.h"
#include "io.h"
#include "string.h"

#define STACK_CANARY    0xDEADC0DEU
#define QUANTUM_TICKS   (PIT_HZ / 20U) /* ~50 ms quantum */

typedef struct {
    int          pid;
    char         name[24];
    task_state_t state;
    uint32_t     esp;
    uint32_t    *stack_base;
    uint32_t     stack_size;
    task_entry_t entry;
    void        *arg;
    uint32_t     wake_tick;
    uint32_t     cpu_ticks;
    uint32_t     switches;
} tcb_t;

extern void ctx_switch(uint32_t *old_esp, uint32_t new_esp);

static tcb_t            g_tasks[SCHED_MAX_TASKS];
static int              g_current = 0;
static int              g_next_pid = 1;
static volatile uint32_t g_quantum = QUANTUM_TICKS;
static volatile bool    g_need_resched = false;
static uint32_t         g_total_switches = 0;
static bool             g_initialized = false;

static void task_trampoline(void) {
    cpu_sti();
    tcb_t *t = &g_tasks[g_current];
    if (t->entry) {
        t->entry(t->arg);
    }
    sched_exit();
}

void sched_init(void) {
    uint32_t irq = irq_save();
    memset(g_tasks, 0, sizeof(g_tasks));

    /* Task 0 represents the live boot/GUI kernel thread */
    g_tasks[0].pid        = g_next_pid++;
    k_strcpy(g_tasks[0].name, "kernel_main");
    g_tasks[0].state      = TASK_RUNNING;
    g_tasks[0].stack_base = NULL; /* Uses boot stack at 0x003E0000 */
    g_tasks[0].stack_size = 0;
    g_current             = 0;
    g_quantum             = QUANTUM_TICKS;
    g_need_resched        = false;
    g_total_switches      = 0;
    g_initialized         = true;
    irq_restore(irq);
}

int sched_spawn(const char *name, task_entry_t entry, void *arg, uint32_t stack_size) {
    if (!g_initialized || !entry) return -1;
    if (stack_size < 4096U) stack_size = 8192U;
    stack_size = (stack_size + 15U) & ~15U;

    uint32_t *stk = (uint32_t *)kzalloc(stack_size);
    if (!stk) return -1;

    uint32_t irq = irq_save();
    int slot = -1;
    for (int i = 1; i < SCHED_MAX_TASKS; i++) {
        if (g_tasks[i].state == TASK_UNUSED || g_tasks[i].state == TASK_DEAD) {
            if (g_tasks[i].state == TASK_DEAD && g_tasks[i].stack_base) {
                kfree(g_tasks[i].stack_base);
                g_tasks[i].stack_base = NULL;
            }
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        irq_restore(irq);
        kfree(stk);
        return -1;
    }

    stk[0] = STACK_CANARY;
    uint32_t *sp = (uint32_t *)((uint8_t *)stk + stack_size);

    /* Initial frame matching switch.s pop order */
    *--sp = (uint32_t)(uintptr_t)task_trampoline; /* EIP returned by ret */
    *--sp = 0U;          /* EBP */
    *--sp = 0U;          /* EBX */
    *--sp = 0U;          /* ESI */
    *--sp = 0U;          /* EDI */
    *--sp = 0x00000202U; /* EFLAGS (IF=1) */

    tcb_t *t = &g_tasks[slot];
    memset(t, 0, sizeof(*t));
    t->pid        = g_next_pid++;
    k_strncpy(t->name, name ? name : "worker", sizeof(t->name) - 1U);
    t->state      = TASK_READY;
    t->esp        = (uint32_t)(uintptr_t)sp;
    t->stack_base = stk;
    t->stack_size = stack_size;
    t->entry      = entry;
    t->arg        = arg;

    irq_restore(irq);
    return t->pid;
}

static void wake_sleepers_locked(uint32_t now_tick) {
    for (int i = 0; i < SCHED_MAX_TASKS; i++) {
        if (g_tasks[i].state == TASK_SLEEPING) {
            if ((int32_t)(now_tick - g_tasks[i].wake_tick) >= 0) {
                g_tasks[i].state = TASK_READY;
            }
        }
    }
}

void sched_yield(void) {
    if (!g_initialized) return;
    uint32_t irq = irq_save();
    uint32_t now = timer_get_ticks();
    wake_sleepers_locked(now);

    int prev = g_current;
    int next = -1;
    for (int off = 1; off <= SCHED_MAX_TASKS; off++) {
        int cand = (prev + off) % SCHED_MAX_TASKS;
        if (g_tasks[cand].state == TASK_READY) {
            next = cand;
            break;
        }
    }

    g_need_resched = false;
    g_quantum      = QUANTUM_TICKS;

    if (next < 0 || next == prev) {
        irq_restore(irq);
        return;
    }

    if (g_tasks[prev].state == TASK_RUNNING) {
        g_tasks[prev].state = TASK_READY;
    }
    g_tasks[next].state = TASK_RUNNING;
    g_tasks[next].switches++;
    g_total_switches++;
    g_current = next;

    ctx_switch(&g_tasks[prev].esp, g_tasks[next].esp);
    irq_restore(irq);
}

void sched_sleep_ms(uint32_t ms) {
    if (!g_initialized || ms == 0) return;
    uint32_t wait_ticks = (ms + (1000U / PIT_HZ) - 1U) / (1000U / PIT_HZ);
    if (wait_ticks == 0) wait_ticks = 1U;
    uint32_t target = timer_get_ticks() + wait_ticks;

    uint32_t irq = irq_save();
    g_tasks[g_current].wake_tick = target;
    g_tasks[g_current].state     = TASK_SLEEPING;
    irq_restore(irq);

    while ((int32_t)(target - timer_get_ticks()) > 0) {
        sched_yield();
        if ((int32_t)(target - timer_get_ticks()) > 0) {
            cpu_hlt();
        }
    }
}

void sched_exit(void) {
    uint32_t irq = irq_save();
    g_tasks[g_current].state = TASK_DEAD;
    irq_restore(irq);
    for (;;) {
        sched_yield();
        cpu_hlt();
    }
}

void sched_tick(void) {
    if (!g_initialized) return;
    g_tasks[g_current].cpu_ticks++;
    if (g_quantum > 0) g_quantum--;
    if (g_quantum == 0) {
        g_need_resched = true;
    }
}

bool sched_need_resched(void) {
    return g_need_resched;
}

const char *sched_current_name(void) {
    if (!g_initialized) return "early_boot";
    return g_tasks[g_current].name;
}

int sched_current_pid(void) {
    if (!g_initialized) return 0;
    return g_tasks[g_current].pid;
}

int sched_get_count(void) {
    int c = 0;
    for (int i = 0; i < SCHED_MAX_TASKS; i++) {
        if (g_tasks[i].state != TASK_UNUSED && g_tasks[i].state != TASK_DEAD) c++;
    }
    return c;
}

bool sched_get_info(int idx, task_info_t *out) {
    if (!out || idx < 0 || idx >= SCHED_MAX_TASKS) return false;
    uint32_t irq = irq_save();
    int seen = 0;
    for (int i = 0; i < SCHED_MAX_TASKS; i++) {
        if (g_tasks[i].state == TASK_UNUSED || g_tasks[i].state == TASK_DEAD) continue;
        if (seen == idx) {
            out->pid        = g_tasks[i].pid;
            k_strncpy(out->name, g_tasks[i].name, sizeof(out->name));
            out->state      = g_tasks[i].state;
            out->cpu_ticks  = g_tasks[i].cpu_ticks;
            out->switches   = g_tasks[i].switches;
            out->stack_size = g_tasks[i].stack_size;
            out->stack_ok   = (g_tasks[i].stack_base == NULL) || (g_tasks[i].stack_base[0] == STACK_CANARY);
            irq_restore(irq);
            return true;
        }
        seen++;
    }
    irq_restore(irq);
    return false;
}

uint32_t sched_get_total_switches(void) {
    return g_total_switches;
}
