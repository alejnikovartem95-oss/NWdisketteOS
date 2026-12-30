#ifndef NW_INPUT_H
#define NW_INPUT_H

#include <stdint.h>

enum {
    KEY_NONE = 0, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_ENTER, KEY_ESC,
    KEY_BACKSPACE, KEY_CHAR, KEY_1, KEY_2, KEY_3, KEY_TAB, KEY_PGUP, KEY_PGDN,
    KEY_HOME, KEY_END, KEY_DELETE, KEY_CTRL_L, KEY_CTRL_C, KEY_CTRL_U
};

extern int g_mouse_x;
extern int g_mouse_y;
extern uint8_t g_mouse_buttons;
extern int g_mouse_wheel;
extern int g_mouse_cycle;
extern int g_prev_mouse_buttons;
extern int g_last_key;
extern char g_last_char;
extern int g_kbd_layout; /* 0 = EN, 1 = RU (CP866) */

void kbd_ring_push(uint8_t b);
int kbd_ring_pop(uint8_t *b);
void mouse_ring_push(uint8_t b);
int mouse_ring_pop(uint8_t *b);
int keyq_pop(int *key, char *ch);
void keyq_reset(void);

void mouse_init(void);
void mouse_hw_init(void);
void mouse_poll(void);
void input_poll(void);
void kbd_flush(void);
uint32_t nwos_ticks(void);
void nwos_usb_kbd_report(const uint8_t *r, int len);
void nwos_usb_mouse_report(const uint8_t *r, int len);

#endif
