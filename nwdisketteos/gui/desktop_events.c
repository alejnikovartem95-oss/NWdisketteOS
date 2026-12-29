#include "desktop.h"
#include "apps.h"
#include "nw_shell.h"
#include "nw_io.h"
#include "nw_lib.h"
#include "nw_irq.h"
#include "nw_input.h"

/* Browser function prototypes */
int handle_browser_key(int key, char ch);
void handle_browser_click(Window *w, int mx, int my);

int handle_key_event(int key, char ch) {
    Window *w;
    char c;
    if (key == KEY_NONE) return 0;
    if (g_focus < 0 || g_focus >= g_win_count) return 0;
    w = &g_windows[g_focus];
    c = key_to_char(key, ch);
    if (w->type == APP_TERMINAL) {
        term_handle_key(key, ch);
        return 1;
    } else if (w->type == APP_NOTEPAD) {
        return handle_notepad_key(key, ch);
    } else if (w->type == APP_CALC) {
        if (c) {
            char s2[2];
            s2[0] = c; s2[1] = 0;
            if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '*' || c == '/' || c == '=') calc_press(s2);
            if (c == 'c' || c == 'C') calc_press("C");
            return 1;
        }
        if (key == KEY_ENTER) { calc_press("="); return 1; }
        if (key == KEY_BACKSPACE) { calc_press("C"); return 1; }
        return 0;
    } else if (w->type == APP_MINES) {
        if (c == 'r' || c == 'R') { mines_reset(); return 1; }
        return 0;
    } else if (w->type == APP_FILES) {
        return handle_files_key(key, ch);
    } else if (w->type == APP_HEXVIEW) {
        if (key == KEY_LEFT || key == KEY_UP) { hexview_scroll(-1); return 1; }
        if (key == KEY_RIGHT || key == KEY_DOWN || key == KEY_ENTER) { hexview_scroll(1); return 1; }
        if (key == KEY_PGUP) { hexview_scroll(-16); return 1; }
        if (key == KEY_PGDN) { hexview_scroll(16); return 1; }
        if (key == KEY_HOME) { hexview_set(0); return 1; }
        if (key == KEY_END) { hexview_set(2879); return 1; }
        return 0;
    } else if (w->type == APP_BROWSER) {
        return handle_browser_key(key, ch);
    } else if (w->type == APP_WELCOME) {
        if (key == KEY_ENTER) { win_close(g_focus); return 1; }
        return 0;
    }
    return 0;
}

void handle_right_click(int mx, int my) {
    int top;
    if (g_start_open) { g_start_open = 0; g_start_hover = -1; return; }
    if (g_ctx_open) { g_ctx_open = 0; g_ctx_hover = -1; return; }
    top = window_top_at(mx, my);
    if (top >= 0) {
        Window *w;
        win_focus(top);
        w = &g_windows[g_focus];
        if (w->type == APP_MINES) handle_mines_click(w, mx, my, 1);
        else if (w->type == APP_BROWSER) handle_browser_click(w, mx, my);
        return;
    }
    /* desktop context menu */
    g_ctx_open = 1; g_ctx_x = mx; g_ctx_y = my; g_ctx_hover = -1;
    if (g_ctx_x + 180 > g_sw) g_ctx_x = g_sw - 184;
    if (g_ctx_y + ctx_menu_h() > g_sh - 40) g_ctx_y = g_sh - 40 - ctx_menu_h();
    if (g_ctx_x < 0) g_ctx_x = 0;
    if (g_ctx_y < 0) g_ctx_y = 0;
}

int window_top_at(int mx, int my) {
    int i;
    for (i = g_win_count - 1; i >= 0; i--) {
        Window *w = &g_windows[i];
        if (w->used && !w->minimized && point_in_rect(mx, my, w->x, w->y, w->w, w->h)) return i;
    }
    return -1;
}

static int handle_start_item(int item) {
    if (item >= 0 && item < SM_L) {
        g_start_open = 0; g_start_hover = -1;
        open_app(SM_L_APP[item]);
        return 0;
    }
    if (item >= SM_L && item < SM_L + SM_R) {
        g_start_open = 0; g_start_hover = -1;
        open_app(SM_R_APP[item - SM_L]);
        return 0;
    }
    if (item == SM_L + SM_R) { /* Reboot (keyboard controller) */
        outb(0x64, 0xFE);
        for (;;) __asm__ __volatile__("cli; hlt");
    }
    if (item == SM_L + SM_R + 1) { /* Shutdown (ACPI/QEMU) */
        g_start_open = 0; g_start_hover = -1;
        system_poweroff();
    }
    return 0;
}

static void handle_ctx_item(int item) {
    g_ctx_open = 0; g_ctx_hover = -1;
    switch (item) {
        case 0: open_app(APP_TERMINAL); break;
        case 1: open_app(APP_FILES); break;
        case 2: open_app(APP_DISPLAY); break;
        case 3: screensaver_run(); cursor_forget(); break;
        case 4: outb(0x64, 0xFE); for (;;) __asm__ __volatile__("cli; hlt"); break;
        case 5: system_poweroff(); break;
        default: break;
    }
}

void screensaver_run(void);