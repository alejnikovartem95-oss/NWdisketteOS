#ifndef NW_UI_H
#define NW_UI_H

#include <stdint.h>
#include "ui_types.h"

/* UI palette */
#define C_WIN_BORDER_F 0x5B8DEFu
#define C_WIN_BORDER_U 0x3A4A63u
#define C_TITLE_F      0x16233Bu
#define C_TITLE_U      0x1A2436u
#define C_CONTENT_BG   0x0F1B2Eu

#define TC_TEXT   0xD7E0EEu
#define TC_DIM    0x7C8BA6u
#define TC_GREEN  0x5CE68Au
#define TC_CYAN   0x56D4E8u
#define TC_AMBER  0xF6C177u
#define TC_RED    0xFF7B72u
#define TC_WHITE  0xFFFFFFu
#define TC_ACCENT 0x8AB4FFu
#define TC_BG     0x0A101Cu
#define TC_BAR    0x111827u
#define TC_ECHO   0xFFFFFFFEu /* special: green prompt + white command */

/* Window manager and desktop state */
extern Window g_windows[MAX_WINDOWS];
extern int g_win_count;
extern int g_focus;
extern int g_theme;
extern int g_start_open, g_start_hover;
extern int g_ctx_open, g_ctx_x, g_ctx_y, g_ctx_hover;
extern int g_drag, g_drag_off_x, g_drag_off_y;
extern int g_hover_icon, g_hover_close, g_hover_min, g_hover_max;
extern uint32_t g_last_input_tick;
extern uint8_t g_ss_mode;
extern uint16_t g_ss_timeout;
extern int g_mode_changed;
extern int g_exit_to_menu;
extern uint8_t g_speaker_on;

/* Window manager API */
int win_find_by_type(int type);
void win_refocus_top(void);
void win_focus(int idx);
void win_close(int idx);
void win_clamp(Window *w);
void win_toggle_max(Window *w);
int win_create(int type);
void open_app(int type);
int win_btn_hit(const Window *w, int mx, int my);
void draw_window_contents(const Window *w);
uint32_t app_accent(int type);
void draw_bevel_edge(int x, int y, int w, int h, uint32_t light, uint32_t dark);
void desktop_draw_scene(void);
void draw_window_frame(const Window *w, int idx);
void handle_mouse_click(int mx, int my, int dbl);
void handle_right_click(int mx, int my);
int  handle_key_event(int key, char ch);
void draw_window_frame(const Window *w, int idx);
void handle_mouse_click(int mx, int my, int dbl);
void handle_right_click(int mx, int my);
int  handle_key_event(int key, char ch);
void draw_window_frame(const Window *w, int idx);
void handle_mouse_click(int mx, int my, int dbl);
void handle_right_click(int mx, int my);
int  handle_key_event(int key, char ch);
void draw_window_frame(const Window *w, int idx);
void handle_mouse_click(int mx, int my, int dbl);
void handle_right_click(int mx, int my);
int  handle_key_event(int key, char ch);

/* Desktop loop / screensaver API */
void desktop_loop(void);
void screensaver_run(void);
int config_load(void);
int config_save(void);

/* New Year login screen */
extern int login_screen_active;
void login_draw_and_handle(void);

/* Desktop icons and menus */
#define ICON_W 88
#define ICON_H 84
#define ICON_COUNT 14

void desktop_draw_wallpaper(void);
void desktop_snow_tick(void);
void desktop_snow_draw_all(void);
void desktop_snow_redraw(void);
void desktop_draw_icons(void);
void desktop_draw_taskbar(void);
void desktop_draw_start_menu(void);
void desktop_draw_ctx_menu(void);

int  desktop_icon_hit(int mx, int my);
int  desktop_icon_app(int icon_idx);
const char *desktop_icon_label(int icon_idx);

int  start_menu_x(void);
int  start_menu_y(void);
int  start_menu_w(void);
int  start_menu_h(void);
int  start_item_at(int mx, int my);
int  handle_start_item_action(int item); /* returns 1 if consumed */

int  taskbar_tray_x(void);
void taskbar_button_rect(int i, int *bx, int *bw);
int  taskbar_tray_hit(int mx, int my);

int  ctx_menu_h(void);
int  ctx_item_at(int mx, int my);

/* start menu layout constants exposed for kernel */
#define SM_L 9
#define SM_R 5
extern const int SM_L_APP[SM_L];
extern const int SM_R_APP[SM_R];

#endif
