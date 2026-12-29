#ifndef NWOS_H
#define NWOS_H

#include <stdint.h>

/* Core kernel types and constants */
typedef int8_t  int8;
typedef int16_t int16;
typedef int32_t int32;
typedef uint8_t  uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;

/* Boot sector geometry */
#define SECTOR_SIZE 512
#define MAX_SECTORS 2880

/* Kernel entry points */
typedef void (*isr_t)(uint32_t);
typedef void (*irq_handler_t)(uint32_t);

/* Global kernel state */
extern uint32_t g_ticks;
extern uint32_t g_kernel_loaded_size;
extern bool8  g_panic_occurred;

/* System timer (PIT) */
void pit_install(void);
void pit_set_frequency(uint32_t hz);

/* IDT management */
void idt_set_gate(uint8_t index, uint32_t handler_addr);
void idt_init(void);

/* Keyboard controller */
void kbd_init(void);
uint8_t kbd_get_scancode(void);

/* Panic procedure */
__attribute__((noreturn))
void kernel_panic(const char *msg, uint32_t err_code);

#endif /* NWOS_H */