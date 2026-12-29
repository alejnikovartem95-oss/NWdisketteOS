#ifndef NW_TASK_H
#define NW_TASK_H

#include <stdint.h>

#define TASK_MAX 16
#define TASK_NAME_MAX 32
#define TASK_STACK_SIZE 4096

typedef enum {
    TASK_UNUSED = 0,
    TASK_RUNNING = 1,
    TASK_READY = 2,
    TASK_SLEEPING = 3,
    TASK_DEAD = 4
} task_state_t;

typedef struct {
    int id;
    char name[TASK_NAME_MAX];
    task_state_t state;
    uint32_t esp;
    uint32_t stack_base;
    uint32_t ticks;
    void (*entry)(void);
} task_t;

void task_init(void);
int task_create(const char *name, void (*entry)(void));
uint32_t task_schedule(uint32_t current_esp);
void task_yield(void);
int task_kill(int pid);
int task_getpid(void);
void task_exit(void);
int task_count(void);
const task_t *task_get(int index);
const char *task_state_name(task_state_t s);

#endif
