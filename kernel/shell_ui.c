#include <stdint.h>
#include "nw_shell.h"
#include "nw_input.h"
#include "nw_irq.h"
#include "nw_ui.h"
#include "nw_video.h"
#include "nw_lib.h"

TermLine term_lines[TERM_SCROLL];
int term_line_count = 0;
int term_scroll = 0;
char term_input[TERM_MAX_COLS + 1];
int term_input_len = 0;
int term_pos = 0;
char term_hist[TERM_HIST][TERM_MAX_COLS + 1];
int term_hist_count = 0;
int term_hist_idx = -1;
char term_draft[TERM_MAX_COLS + 1];
int term_cursor_on = 1;
uint32_t term_blink_ms = 0;

char key_to_char(int key, char ch) {
    if (key == KEY_CHAR) return ch;
    if (key >= KEY_1 && key <= KEY_3) return ch;
    return 0;
}


int term_cols(void) {
    int idx = win_find_by_type(APP_TERMINAL), ww = 660, cols;
    Window *tw = (idx >= 0) ? &g_windows[idx] : 0;
    if (tw) ww = tw->w;
    cols = (ww - 2 - 12 - 22) / 8;
    if (cols < 24) cols = 24;
    if (cols > TERM_MAX_COLS) cols = TERM_MAX_COLS;
    return cols;
}
int term_rows_for(const Window *w) {
    int inner_h, rows;
    if (!w) return 26;
    inner_h = w->h - TITLE_H - 1;
    rows = (inner_h - 22 - 28) / 14;
    if (rows < 4) rows = 4;
    if (rows > 60) rows = 60;
    return rows;
}
static int term_input_max(void) { return term_cols() - STR_PROMPT_LEN; }

void term_push(const char *s, uint32_t color) {
    int i, n = k_strlen(s), cols = term_cols();
    char tmp[TERM_MAX_COLS + 1];
    if (n > cols) n = cols;
    for (i = 0; i < n; i++) tmp[i] = s[i];
    tmp[n] = 0;
    if (term_line_count < TERM_SCROLL) {
        k_strcpy(term_lines[term_line_count].text, tmp);
        term_lines[term_line_count].color = color;
        term_line_count++;
    } else {
        for (i = 1; i < TERM_SCROLL; i++) term_lines[i - 1] = term_lines[i];
        k_strcpy(term_lines[TERM_SCROLL - 1].text, tmp);
        term_lines[TERM_SCROLL - 1].color = color;
    }
}

void term_put(const char *s, uint32_t color) {
    int n = k_strlen(s), cols = term_cols();
    if (n == 0) { term_push("", color); return; }
    while (n > 0) {
        char tmp[TERM_MAX_COLS + 1];
        int chunk = n > cols ? cols : n, i;
        for (i = 0; i < chunk; i++) tmp[i] = s[i];
        tmp[chunk] = 0;
        term_push(tmp, color);
        s += chunk; n -= chunk;
    }
    term_scroll = 0;
}

void term_clear(void) {
    int i;
    for (i = 0; i < TERM_SCROLL; i++) term_lines[i].text[0] = 0;
    term_line_count = 0;
    term_scroll = 0;
    term_input_len = 0;
    term_pos = 0;
    term_input[0] = 0;
    term_hist_idx = -1;
}

void term_add_history(const char *cmd) {
    int i;
    if (cmd[0] == 0) return;
    if (term_hist_count > 0 && k_streq(term_hist[term_hist_count - 1], cmd)) return;
    if (term_hist_count < TERM_HIST) {
        k_strcpy(term_hist[term_hist_count], cmd);
        term_hist_count++;
    } else {
        for (i = 1; i < TERM_HIST; i++) k_strcpy(term_hist[i - 1], term_hist[i]);
        k_strcpy(term_hist[TERM_HIST - 1], cmd);
    }
}

static void term_banner(void) {
    term_put("+-------------------------------------------------------+", TC_ACCENT);
    term_put("|  NWdisketteOS v1.0 -  nwsh terminal                   |", TC_CYAN);
    term_put("+-------------------------------------------------------+", TC_ACCENT);
    term_put("Type 'help' for commands. TAB completes, Up/Down = history.", TC_DIM);
    term_put("", TC_TEXT);
}

void term_open(void) {
    term_clear();
    term_cursor_on = 1;
    term_blink_ms = ms_now();
    term_banner();
}

static void term_complete(void) {
    int len = term_input_len, k, count = 0, only = -1, i, cols = term_cols();
    if (len == 0) return;
    for (i = 0; i < len; i++) if (term_input[i] == ' ') return;
    for (k = 0; k < TERM_NCMD; k++)
        if (k_strbeg(TERM_CMDS[k].name, term_input)) { count++; only = k; }
    if (count == 1) {
        int n = k_strlen(TERM_CMDS[only].name);
        k_strcpy(term_input, TERM_CMDS[only].name);
        term_input_len = n; term_pos = n;
        if (term_input_len < term_input_max()) {
            term_input[term_input_len++] = ' '; term_input[term_input_len] = 0; term_pos = term_input_len;
        }
    } else if (count > 1) {
        char out[TERM_MAX_COLS + 1];
        out[0] = 0;
        for (k = 0; k < TERM_NCMD; k++) {
            if (k_strbeg(TERM_CMDS[k].name, term_input)) {
                int need = k_strlen(TERM_CMDS[k].name) + 1;
                if (k_strlen(out) + need > cols) { term_put(out, TC_CYAN); out[0] = 0; }
                k_append(out, TERM_CMDS[k].name); k_append_ch(out, ' ');
            }
        }
        if (out[0]) term_put(out, TC_CYAN);
    }
}

void term_handle_key(int key, char ch) {
    char c = key_to_char(key, ch);
    int rows = 26;
    { int idx = win_find_by_type(APP_TERMINAL); if (idx >= 0) rows = term_rows_for(&g_windows[idx]); }
    term_blink_ms = ms_now();
    term_cursor_on = 1;
    if (c) {
        if (term_input_len < term_input_max() && (uint8_t)c >= 32 && (uint8_t)c != 127) {
            int i;
            for (i = term_input_len; i > term_pos; i--) term_input[i] = term_input[i - 1];
            term_input[term_pos] = c;
            term_input_len++;
            term_pos++;
            term_input[term_input_len] = 0;
        }
        return;
    }
    switch (key) {
    case KEY_ENTER:
        term_exec();
        break;
    case KEY_BACKSPACE:
        if (term_pos > 0) {
            int i;
            for (i = term_pos - 1; i < term_input_len - 1; i++) term_input[i] = term_input[i + 1];
            term_input_len--; term_pos--;
            term_input[term_input_len] = 0;
        }
        break;
    case KEY_DELETE:
        if (term_pos < term_input_len) {
            int i;
            for (i = term_pos; i < term_input_len - 1; i++) term_input[i] = term_input[i + 1];
            term_input_len--;
            term_input[term_input_len] = 0;
        }
        break;
    case KEY_LEFT:  if (term_pos > 0) term_pos--; break;
    case KEY_RIGHT: if (term_pos < term_input_len) term_pos++; break;
    case KEY_HOME:  term_pos = 0; break;
    case KEY_END:   term_pos = term_input_len; break;
    case KEY_TAB:   term_complete(); break;
    case KEY_PGUP:
        if (term_line_count > rows) {
            int maxs = term_line_count - rows;
            term_scroll += rows - 2;
            if (term_scroll > maxs) term_scroll = maxs;
        }
        break;
    case KEY_PGDN:
        if (term_scroll > 0) {
            term_scroll -= rows - 2;
            if (term_scroll < 0) term_scroll = 0;
        }
        break;
    case KEY_UP:
        if (term_hist_count == 0) break;
        if (term_hist_idx == -1) { k_strcpy(term_draft, term_input); term_hist_idx = term_hist_count - 1; }
        else if (term_hist_idx > 0) term_hist_idx--;
        else break;
        k_strncpy(term_input, term_hist[term_hist_idx], TERM_MAX_COLS + 1);
        term_input_len = k_strlen(term_input); term_pos = term_input_len;
        break;
    case KEY_DOWN:
        if (term_hist_idx == -1) break;
        if (term_hist_idx < term_hist_count - 1) {
            term_hist_idx++;
            k_strncpy(term_input, term_hist[term_hist_idx], TERM_MAX_COLS + 1);
        } else {
            term_hist_idx = -1;
            k_strncpy(term_input, term_draft, TERM_MAX_COLS + 1);
        }
        term_input_len = k_strlen(term_input); term_pos = term_input_len;
        break;
    case KEY_CTRL_L:
        term_clear();
        break;
    case KEY_CTRL_C: {
        char line[TERM_MAX_COLS + 1];
        line[0] = 0; k_strcpy(line, STR_PROMPT); k_append(line, term_input); k_append(line, "^C");
        term_push(line, TC_ECHO);
        term_scroll = 0;
        term_input_len = 0; term_pos = 0; term_input[0] = 0; term_hist_idx = -1;
        break;
    }
    case KEY_CTRL_U:
        term_input_len = 0; term_pos = 0; term_input[0] = 0;
        break;
    default:
        break;
    }
}

void draw_terminal(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H;
    int inner_w = w->w - 2, inner_h = w->h - TITLE_H - 1;
    int rows = term_rows_for(w);
    int vp_y, vp_h, input_y, focused, i;

    /* tab strip */
    fill_rect(x0, y0, inner_w, 22, 0x101A2E);
    fill_rect(x0, y0 + 21, inner_w, 1, 0x22314E);
    fill_rect(x0 + 12, y0 + 8, 6, 6, 0x34D399);
    draw_text_t(x0 + 24, y0 + 7, "nwsh  -  floppy shell", 0xC7D2E5, 1);
    {
        const char *hint = "TAB complete | Up/Down history";
        int hx = x0 + inner_w - 12 - k_strlen(hint) * 8;
        if (hx > x0 + 210) draw_text_t(hx, y0 + 7, hint, 0x5B708F, 1);
    }

    /* output viewport and bottom input bar */
    vp_y = y0 + 22;
    input_y = y0 + inner_h - 28;
    vp_h = input_y - vp_y;
    fill_rect(x0, vp_y, inner_w, vp_h, TC_BG);
    {
        int start = 0, visible = term_line_count;
        if (visible > rows) {
            start = term_line_count - rows - term_scroll;
            if (start < 0) start = 0;
            if (start + rows > term_line_count) start = term_line_count - rows;
            visible = rows;
        }
        for (i = 0; i < visible; i++) {
            TermLine *ln = &term_lines[start + i];
            int ty = vp_y + 6 + i * 14;
            if (ln->color == TC_ECHO) {
                draw_text_t(x0 + 12, ty, STR_PROMPT, TC_GREEN, 1);
                draw_text_t(x0 + 12 + STR_PROMPT_LEN * 8, ty, ln->text + STR_PROMPT_LEN, TC_TEXT, 1);
            } else if (ln->text[0]) {
                draw_text_t(x0 + 12, ty, ln->text, ln->color, 1);
            }
        }
        /* scrollbar */
        if (inner_w > 40) {
            int sb_x = x0 + inner_w - 13, sb_y = vp_y + 6, sb_h = vp_h - 12;
            fill_rect(sb_x, sb_y, 6, sb_h, 0x162238);
            if (term_line_count > rows) {
                int maxs = term_line_count - rows;
                int thumb_h = sb_h * rows / term_line_count;
                int thumb_y;
                if (thumb_h < 18) thumb_h = 18;
                thumb_y = sb_y + (sb_h - thumb_h) * start / (maxs ? maxs : 1);
                fill_rect(sb_x, thumb_y, 6, thumb_h, term_scroll ? 0x60A5FA : 0x3B5378);
            }
        }
    }

    /* input bar */
    {
        int tx = x0 + 12, ty = input_y + 10;
        int blink;
        focused = (g_focus >= 0 && g_focus < g_win_count && &g_windows[g_focus] == w);
        blink = (!focused) || term_cursor_on;
        fill_rect(x0, input_y, inner_w, 28, TC_BAR);
        fill_rect(x0, input_y, inner_w, 1, 0x2A3A5C);
        draw_text_t(tx, ty, STR_PROMPT, TC_GREEN, 1);
        tx += STR_PROMPT_LEN * 8;
        if (blink) {
            int after = term_pos < term_input_len ? 1 : 0;
            draw_text_n(tx, ty, term_input, term_pos, TC_TEXT, 0, 1, 1);
            fill_rect(tx + term_pos * 8, input_y + 6, 8, 14, 0x34D399);
            if (after) draw_char_ex(tx + term_pos * 8, ty, term_input[term_pos], 0x0B1220, 0, 1, 0);
            draw_text_n(tx + (term_pos + 1) * 8, ty, term_input + term_pos + after,
                        term_input_len - term_pos - after, TC_TEXT, 0, 1, 1);
        } else {
            draw_text_n(tx, ty, term_input, term_input_len, TC_TEXT, 0, 1, 1);
        }
    }
}
