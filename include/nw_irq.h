#ifndef NW_IRQ_H
#define NW_IRQ_H

#include <stdint.h>

extern volatile uint32_t g_ticks;
extern char g_clock_str[9];

void irq_install(void);
uint32_t ms_now(void);
void sleep_ms(uint32_t ms);
void wait_ms(uint32_t ms);
void floppy_io_delay(uint32_t bytes, int write);
void rtc_read(int *hh, int *mm, int *ss, int *day, int *mon, int *year, int *wday);
int clock_update(int force);

#endif
