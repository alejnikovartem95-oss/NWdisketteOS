#ifndef SHELL_H
#define SHELL_H

#include <stdint.h>

/* Terminal dimensions */
#define TERM_MAX_COLS 160
#define TERM_ROWS     25
#define TERM_SCROLL   256
#define TERM_HIST     16
#define TERM_DRAFT_SZ (TERM_MAX_COLS + 1)

/* Command descriptor */
typedef struct {
    const char *name;
    const char *desc;
} Cmd;

/* Terminal line buffer */
typedef struct {
    char text[TERM_MAX_COLS + 1];
    uint32_t color;
} TermLine;

/* Terminal screen state */
extern TermLine term_lines[TERM_SCROLL];
extern int  term_line_count;
extern int  term_scroll;

/* Input buffer */
extern char term_input[TERM_MAX_COLS + 1];
extern int  term_input_len;
extern int  term_pos;

/* History buffer */
extern char term_hist[TERM_HIST][TERM_MAX_COLS + 1];
extern int  term_hist_count;
extern int  term_hist_idx;

/* Draft/input buffer */
extern char term_draft[TERM_DRAFT_SZ];
extern int  term_draft_len;

/* Terminal state */
extern int  term_cursor_on;
extern uint32_t term_blink_ms;

/* Built-in commands */
extern const Cmd TERM_CMDS[31];

/* Terminal API */
void term_open(void);
void term_close(void);
void term_clear(void);
void term_putc(char c);
void term_puts(const char *s);
void term_draw(void);
void term_scroll_down(void);
void term_set_color(uint32_t color);
int  term_keyhit(void);
int  term_read_char(void);
void term_exec_line(void);
void term_handle_key(int key, char ch);
void term_add_history(const char *cmd);
void term_refresh(void);

#endif /* SHELL_H */