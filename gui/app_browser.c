#include "apps.h"
#include "nw_shell.h"
#include "nw_ui.h"
#include "nw_lib.h"
#include "nwfs.h"

#define BROWSER_MAX_LINE 200
#define BROWSER_MAX_URL 256

static char g_url_buf[BROWSER_MAX_URL] = "help";
static char g_page_buf[4000];
static uint16_t g_page_lines = 0;
static uint16_t g_scroll = 0;
static uint16_t g_cursor_y = 0;
static char g_status[128] = "Browser ready";

void draw_browser(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int i;
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    fill_rect(x0, y0, iw, 44, 0xE2E8F0);
    draw_text_t(x0 + 10, y0 + 8, "NWBrowser - Text Mode", 0x334155, 2);
    draw_text_t(x0 + 10, y0 + 30, g_status, 0x7C8BA6, 1);

    /* URL input line */
    fill_rect(x0 + 12, y0 + 44, iw - 24, 24, note_name_focus ? 0xFFFFFF : 0xF1F5F9);
    draw_rect(x0 + 12, y0 + 44, iw - 24, 24, note_name_focus ? 0x2563EB : 0x94A3B8);
    draw_text_t(x0 + 14, y0 + 46, g_url_buf, 0x0F172A, 1);

    /* Page content */
    int x = x0 + 12, y = y0 + 80;
    for (i = g_scroll; i < g_page_lines && y < y0 + ih - 20; i++) {
        char line[BROWSER_MAX_LINE + 1];
        line[0] = 0;
        if (i < (int)g_page_lines) {
            k_strcpy(line, g_page_buf + (i * BROWSER_MAX_LINE));
        }
        /* Simple link detection and rendering */
        if (line[0] && line[0] != ' ') {
            draw_text_t(x, y, line, 0xD7E0EE, 1);
        }
        y += 14;
    }

    /* Status bar */
    draw_text_t(x0 + 12, y0 + ih - 14, g_status, 0x8FA6C7, 1);
    draw_text_t(x0 + iw - 100, y0 + ih - 14,
        "Up/Down scroll  Goto  Esc=back  Enter=link", 0x64748B, 1);
}

void handle_browser_click(Window *w, int mx, int my) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    /* Check URL input area */
    if (my >= y0 + 44 && my <= y0 + 68 && mx >= x0 + 12 && mx <= x0 + iw - 12) {
        /* Parse URL from g_url_buf and load it */
        k_strcpy(g_status, "Loading...");
        /* Try to load the file from NWFS */
        uint16_t sz = 0;
        int r = nwfs_load_in(NWFS_DIR_HOME, g_url_buf, g_page_buf, sizeof(g_page_buf) - 1, &sz);
        if (r == 1) {
            g_page_buf[sz] = 0;
            g_page_lines = 1; /* Simple: just show one "page" */
            /* Count lines */
            int lines = 0;
            int j = 0;
            while (g_page_buf[j]) {
                if (g_page_buf[j] == '\n') lines++;
                j++;
            }
            g_page_lines = lines > 0 ? lines : 1;
            k_strcpy(g_status, "Loaded from NWFS");
        } else {
            /* Try as shell command help */
            k_strcpy(g_status, "Not found in NWFS - showing help");
            /* Fall back to built-in help */
        }
        note_name_focus = 0;
        return;
    }
    note_name_focus = 0;
}

int handle_browser_key(int key, char ch) {
    char c = key_to_char(key, ch);
    /* URL input handling */
    if (note_name_focus) {
        if (key == KEY_BACKSPACE) { if (note_name_len > 0) { note_name_len--; note_name[note_name_len] = 0; } return 1; }
        if (key == KEY_ENTER) { handle_browser_click(NULL, 0, 0); return 1; }
        if (c && c >= 32 && c <= 126 && note_name_len < BROWSER_MAX_URL - 1) {
            note_name[note_name_len++] = c; note_name[note_name_len] = 0;
            return 1;
        }
        return 0;
    }
    if (key == KEY_ESC) { note_name_focus = 0; k_strcpy(g_status, "Browser exit"); return 1; }
    if (key == KEY_UP) { if (g_scroll > 0) g_scroll--; return 1; }
    if (key == KEY_DOWN) { g_scroll++; return 1; }
    if (key == KEY_PGUP) { g_scroll = 0; return 1; }
    if (key == KEY_PGDN) { g_scroll = g_page_lines > 0 ? g_page_lines - 1 : 0; return 1; }
    if (key == KEY_HOME) { g_scroll = 0; return 1; }
    if (key == KEY_END) { g_scroll = g_page_lines > 0 ? g_page_lines - 1 : 0; return 1; }
    return 0;
}
void browser_open(void) { k_strcpy(g_status, "Browser ready"); note_name_focus = 0; }