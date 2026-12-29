#include "task.h"
#include "mem.h"
#include "nw_lib.h"

static task_t g_tasks[TASK_MAX];
static int g_current = 0;
static int g_task_ready = 0;
static int g_next_pid = 1;

typedef struct {
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax; /* pusha */
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
} task_frame_t;

static void task_entry_wrapper(void) {
    void (*e)(void) = 0;
    if (g_current >= 0 && g_current < TASK_MAX) e = g_tasks[g_current].entry;
    if (e) e();
    task_exit();
}

const char *task_state_name(task_state_t s) {
    switch (s) {
        case TASK_UNUSED: return "UNUSED";
        case TASK_RUNNING: return "RUNNING";
        case TASK_READY: return "READY";
        case TASK_SLEEPING: return "SLEEP";
        case TASK_DEAD: return "DEAD";
        default: return "?";
    }
}

void task_init(void) {
    int i;
    for (i = 0; i < TASK_MAX; i++) {
        g_tasks[i].id = -1;
        g_tasks[i].name[0] = 0;
        g_tasks[i].state = TASK_UNUSED;
        g_tasks[i].esp = 0;
        g_tasks[i].stack_base = 0;
        g_tasks[i].ticks = 0;
        g_tasks[i].entry = 0;
    }
    g_current = 0;
    g_tasks[0].id = 0;
    k_strcpy(g_tasks[0].name, "kernel_main");
    g_tasks[0].state = TASK_RUNNING;
    g_tasks[0].esp = 0; /* set on first schedule */
    g_tasks[0].stack_base = 0;
    g_tasks[0].ticks = 0;
    g_next_pid = 1;
    g_task_ready = 1;
}

int task_create(const char *name, void (*entry)(void)) {
    int slot = -1;
    int i;
    uint8_t *stk;
    uint32_t top;
    task_frame_t *f;

    if (!entry) return -1;
    for (i = 1; i < TASK_MAX; i++) {
        if (g_tasks[i].state == TASK_UNUSED || g_tasks[i].state == TASK_DEAD) { slot = i; break; }
    }
    if (slot < 0) return -1;

    stk = (uint8_t *)kmalloc(TASK_STACK_SIZE);
    if (!stk) return -1;
    for (i = 0; i < TASK_STACK_SIZE; i++) stk[i] = 0;

    top = ((uint32_t)(uintptr_t)stk + TASK_STACK_SIZE) & ~0xFu;
    top -= sizeof(task_frame_t);
    f = (task_frame_t *)top;
    f->edi = 0; f->esi = 0; f->ebp = 0; f->esp_dummy = 0;
    f->ebx = 0; f->edx = 0; f->ecx = 0; f->eax = 0;
    f->eip = (uint32_t)(uintptr_t)task_entry_wrapper;
    f->cs = 0x08;
    f->eflags = 0x202; /* IF=1 */

    g_tasks[slot].id = g_next_pid++;
    g_tasks[slot].state = TASK_READY;
    g_tasks[slot].esp = top;
    g_tasks[slot].stack_base = (uint32_t)(uintptr_t)stk;
    g_tasks[slot].ticks = 0;
    g_tasks[slot].entry = entry;
    g_tasks[slot].name[0] = 0;
    if (name) k_strncpy(g_tasks[slot].name, name, TASK_NAME_MAX - 1);
    g_tasks[slot].name[TASK_NAME_MAX - 1] = 0;
    return g_tasks[slot].id;
}

uint32_t task_schedule(uint32_t current_esp) {
    int i, next;
    task_state_t cur_state;

    if (!g_task_ready) return current_esp;
    if (g_current < 0 || g_current >= TASK_MAX) return current_esp;

    cur_state = g_tasks[g_current].state;
    if (cur_state == TASK_UNUSED || cur_state == TASK_DEAD) {
        /* Current slot is not runnable; keep running on current stack. */
        return current_esp;
    }

    /* Save current task context (PID 0 included). */
    g_tasks[g_current].esp = current_esp;
    g_tasks[g_current].ticks++;
    if (cur_state == TASK_RUNNING) g_tasks[g_current].state = TASK_READY;

    next = -1;
    for (i = 1; i <= TASK_MAX; i++) {
        int idx = (g_current + i) % TASK_MAX;
        if (idx == g_current) continue;
        if (g_tasks[idx].state == TASK_READY) { next = idx; break; }
    }

    if (next < 0) {
        /* No other runnable task: keep PID 0/current task on its own stack. */
        g_tasks[g_current].state = TASK_RUNNING;
        return current_esp;
    }

    g_current = next;
    g_tasks[g_current].state = TASK_RUNNING;
    return (g_tasks[g_current].esp != 0) ? g_tasks[g_current].esp : current_esp;
}

void task_yield(void) {
    __asm__ __volatile__("int $0x80" : : "a"(1) : "memory");
}

int task_kill(int pid) {
    int i;
    if (pid == 0) return -1;
    for (i = 0; i < TASK_MAX; i++) {
        if (g_tasks[i].id == pid && g_tasks[i].state != TASK_UNUSED && g_tasks[i].state != TASK_DEAD) {
            g_tasks[i].state = TASK_DEAD;
            return 0;
        }
    }
    return -1;
}

int task_getpid(void) {
    if (g_current < 0 || g_current >= TASK_MAX) return -1;
    return g_tasks[g_current].id;
}

void task_exit(void) {
    if (g_current > 0 && g_current < TASK_MAX) g_tasks[g_current].state = TASK_DEAD;
    for (;;) {
        __asm__ __volatile__("int $0x80" : : "a"(1) : "memory");
        __asm__ __volatile__("hlt");
    }
}

int task_count(void) { return TASK_MAX; }
const task_t *task_get(int index) {
    if (index < 0 || index >= TASK_MAX) return 0;
    return &g_tasks[index];
}
