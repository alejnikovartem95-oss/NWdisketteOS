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

/* Global UI theme palette. Theme 0 = Classic, 1 = Dark Night, 2 = Retro Diskette. */
typedef struct {
    /* Window frame and title bar */
    uint32_t win_frame, win_frame_i;
    uint32_t title_f0, title_f1, title_f2;
    uint32_t title_i0, title_i1, title_i2;
    uint32_t title_fg, title_fg_i;
    uint32_t title_gloss_f, title_gloss_i;
    uint32_t win_hi, win_lo, win_inset;
    uint32_t content_hi, content_lo;
    uint32_t shadow1, shadow2, shadow3, shadow_i1, shadow_i2;
    uint32_t btn_face, btn_face_hov;
    uint32_t btn_hi, btn_hi_hov;
    uint32_t btn_lo, btn_lo_hov;
    uint32_t btn_icon, btn_icon_hov;

    /* Shared content/controls */
    uint32_t content_bg, content_panel, content_panel_alt;
    uint32_t content_text, content_dim, content_accent;
    uint32_t content_border, content_line;
    uint32_t ctrl_face, ctrl_hi, ctrl_lo, ctrl_text;
    uint32_t ctrl_sel, ctrl_sel_border, ctrl_sel_text;

    /* Taskbar and tray */
    uint32_t panel_bg, panel_hi, panel_lo;
    uint32_t start_btn, start_btn_open;
    uint32_t start_btn_hi, start_btn_open_hi;
    uint32_t start_btn_lo, start_btn_open_lo;
    uint32_t start_btn_text;
    uint32_t start_dot[4];
    uint32_t task_btn, task_btn_active, task_btn_min;
    uint32_t task_hi, task_hi_active, task_hi_min;
    uint32_t task_lo, task_lo_active, task_lo_min;
    uint32_t task_fg, task_fg_active, task_fg_min;
    uint32_t task_inner_hi, task_inner_lo;
    uint32_t tray_bg, tray_hi, tray_lo, tray_fg;
    uint32_t tray_hov_bg, tray_hov_border, tray_bar_bg;
    uint32_t tray_online, tray_offline;

    /* Start menu */
    uint32_t sm_bg, sm_border;
    uint32_t sm_hdr_top, sm_hdr_bot, sm_hdr_hi, sm_hdr_lo;
    uint32_t sm_left_bg, sm_right_bg, sm_sep;
    uint32_t sm_group_text, sm_text_l, sm_text_r;
    uint32_t sm_hov, sm_hov_hi, sm_hov_border, sm_hov_accent, sm_hov_text;
    uint32_t sm_line_l, sm_line_r;
    uint32_t sm_foot_top, sm_foot_bot, sm_foot_hi, sm_foot_text;
    uint32_t sm_action, sm_action_hov, sm_action_hi, sm_action_lo;
    uint32_t sm_lock, sm_lock_hov, sm_lock_hi, sm_lock_lo;
    uint32_t sm_power, sm_power_hov, sm_power_hi, sm_power_lo;

    /* Context menu, tooltip and desktop */
    uint32_t ctx_bg, ctx_border, ctx_hi, ctx_lo, ctx_text, ctx_sel, ctx_sel_text, ctx_danger;
    uint32_t tip_bg, tip_border, tip_hi, tip_text;
    uint32_t icon_bg, icon_border, icon_hi, icon_lo, icon_text, icon_outline;
    uint32_t wall_hill, wall_hill_hi, wall_wire, wall_greet, wall_subgreet;
    uint32_t wall_tree_a, wall_tree_b, wall_snow1, wall_snow2, wall_snow3;
} WmThemePalette;

const WmThemePalette *wm_theme(void);
void wm_apply_theme(void);
void wm_set_theme(int theme);
int wm_desktop_color_count(void);
int wm_desktop_color_index(void);
uint32_t wm_desktop_swatch(int idx);
void wm_desktop_gradient(uint32_t *top, uint32_t *bottom);
void wm_set_desktop_color(int idx);
extern int g_desktop_color;

/* Window manager and desktop state */
extern Window g_windows[MAX_WINDOWS];
extern int g_win_count;
extern int g_focus;
extern int g_theme;
extern int g_start_open, g_start_hover;
extern int g_tray_hover;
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

/* Dirty-rectangle invalidation helpers */
void wm_invalidate_window(const Window *w);
void wm_invalidate_window_title(const Window *w);
void wm_invalidate_taskbar(void);
void wm_invalidate_start_menu(void);
void wm_invalidate_ctx_menu(void);
void desktop_invalidate_icon(int idx);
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
#define ICON_COUNT 15

void desktop_draw_wallpaper(void);
void desktop_snow_tick(void);
void desktop_snow_prepare_scene(void);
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
#define SM_R 6
extern const int SM_L_APP[SM_L];
extern const int SM_R_APP[SM_R];

#endif
