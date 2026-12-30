#ifndef NW_APPS_H
#define NW_APPS_H

#include <stdint.h>
#include "ui_types.h"
#include "nwfs.h"

#define NOTE_MAX 1200
#define NOTE_NAME_MAX 12

/* Calculator */
void calc_reset(void);
void calc_press(const char *label);
void draw_calc(const Window *w);
void handle_calc_click(Window *w, int mx, int my);

/* Minesweeper */
void mines_reset(void);
void handle_mines_click(Window *w, int mx, int my, int right);
void draw_mines(const Window *w);

/* Paint */
void paint_init_state(void);
void handle_paint_click(Window *w, int mx, int my, int drag);
void draw_paint(const Window *w);
void paint_stroke_end(void);

/* Help */
void draw_help(const Window *w);
void handle_help_click(Window *w, int mx, int my);

/* HexView */
void hexview_open(void);
void draw_hexview(const Window *w);
void handle_hexview_click(Window *w, int mx, int my);
void hexview_scroll(int delta);
void hexview_set(int lba);

/* Notepad */
extern char note_buf[NOTE_MAX];
extern int note_len;
extern char note_name[NOTE_NAME_MAX];
extern int note_name_len;
extern int note_name_focus;
extern char g_note_msg[48];
void note_set_text(const char *t);
void note_set_dir(uint8_t dir);
void draw_notepad(const Window *w);
void handle_notepad_click(Window *w, int mx, int my);
int  handle_notepad_key(int key, char ch);

/* System Monitor */
void draw_monitor(const Window *w);
void handle_monitor_click(Window *w, int mx, int my);

/* Welcome + Files */
void draw_welcome(const Window *w);
void draw_files(const Window *w);
void handle_files_click(Window *w, int mx, int my, int dbl);
int  handle_files_key(int key, char ch);
extern char g_files_msg[96];
extern int files_sel;
void files_refresh_saved(void);

/* NWFS Explorer (dedicated NWFS file manager) */
void nwfs_explorer_open(void);
void nwfs_explorer_refresh(void);
int  nwfs_explorer_esc(void);
void draw_nwfs_explorer(const Window *w);
void handle_nwfs_click(Window *w, int mx, int my, int dbl);
int  handle_nwfs_key(int key, char ch);

/* Display settings */
int  config_save(void);
int  config_load(void);
void draw_display(const Window *w);
void handle_display_click(Window *w, int mx, int my);
extern char g_display_msg[72];

/* Settings control center */
void draw_settings(const Window *w);
void handle_settings_click(Window *w, int mx, int my);
extern char g_settings_msg[72];

/* Devices + Clock */
void draw_devices(const Window *w);
void draw_clock_app(const Window *w);

#endif
