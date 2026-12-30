#ifndef WM_H
#define WM_H

#include <stdint.h>

/* Maximum number of windows */
#define MAX_WINDOWS 32

/* Window state */
typedef struct {
    int16_t x, y;
    int16_t w, h;
    uint8_t  visible;
    uint8_t  focusable;
    uint8_t  maximized;
    uint8_t  minimized;
    uint32_t color_bg;
    uint32_t color_fg;
    uint32_t color_title;
    uint8_t  title[40];
} Window;

/* Global window manager state */
extern Window g_windows[MAX_WINDOWS];
extern int  g_win_count;
extern int  g_focus;
extern int  g_theme;

/* Theme constants */
#define THEME_DEFAULT 0
#define THEME_DARK    1
#define THEME_LIGHT   2

/* Color palette */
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

/* Window finder */
int win_find_by_type(int type);

/* Window focus management */
void win_refocus_top(void);
void win_focus(int idx);

/* Window operations */
void win_close(int idx);
int  win_create(int type);
void open_app(int type);

/* Window hit testing */
int win_btn_hit(const Window *w, int mx, int my);

/* Window drawing */
void draw_window_contents(const Window *w);
void draw_window_frame(const Window *w, int idx);
void draw_bevel_edge(int x, int y, int w, int h, uint32_t light, uint32_t dark);

/* Desktop scene */
void desktop_draw_scene(void);

/* Input handling */
void handle_mouse_click(int mx, int my, int dbl);
void handle_right_click(int mx, int my);
int  handle_key_event(int key, char ch);

/* Window clamping and toggling */
void win_clamp(Window *w);
void win_toggle_max(Window *w);

/* Desktop icons and menus */
#define ICON_W 88
#define ICON_H 84
#define ICON_COUNT 15

void desktop_draw_wallpaper(void);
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

int  taskbar_tray_hit(int mx, int my);

/* Context menu */
int  ctx_menu_h(void);
int  ctx_item_at(int mx, int my);

/* Speaker */
extern uint8_t g_speaker_on;

/* Screensaver */
void desktop_loop(void);
void screensaver_run(void);

/* Configuration */
int config_load(void);
int config_save(void);

#endif /* WM_H */