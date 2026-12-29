#ifndef NW_SHELL_H
#define NW_SHELL_H

#include <stdint.h>
#include "ui_types.h"

#define TERM_MAX_COLS 160
#define TERM_SCROLL   256
#define TERM_HIST     16
#define STR_PROMPT    "A:\\> "
#define STR_PROMPT_LEN 5
#define TERM_NCMD 36

typedef struct { const char *name; const char *desc; } Cmd;
typedef struct { char text[TERM_MAX_COLS + 1]; uint32_t color; } TermLine;

extern TermLine term_lines[TERM_SCROLL];
extern int term_line_count;
extern int term_scroll;
extern char term_input[TERM_MAX_COLS + 1];
extern int term_input_len;
extern int term_pos;
extern char term_hist[TERM_HIST][TERM_MAX_COLS + 1];
extern int term_hist_count;
extern int term_hist_idx;
extern char term_draft[TERM_MAX_COLS + 1];
extern int term_cursor_on;
extern uint32_t term_blink_ms;
extern const Cmd TERM_CMDS[TERM_NCMD];

char key_to_char(int key, char ch);
int term_cols(void);
int term_rows_for(const Window *w);
void term_push(const char *s, uint32_t color);
void term_put(const char *s, uint32_t color);
void term_clear(void);
void term_add_history(const char *cmd);
void term_open(void);
void term_exec(void);
void term_exec_str(const char *input, int from_script);
void term_handle_key(int key, char ch);
void draw_terminal(const Window *w);

#endif
