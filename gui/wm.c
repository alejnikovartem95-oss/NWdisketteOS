#include <stdint.h>
#include <stddef.h>
#include "desktop.h"
#include "apps.h"
#include "font.h"
#include "drivers.h"
#include "nw_irq.h"
#include "nw_input.h"
#include "nw_io.h"
#include "nw_shell.h"
#include "nw_boot.h"
void draw_browser(const Window *w);
void browser_open(void);
void handle_browser_click(Window *w, int mx, int my);

Window g_windows[MAX_WINDOWS];
int g_win_count = 0;
int g_focus = -1;
int g_drag = 0;
int g_drag_off_x = 0;
int g_drag_off_y = 0;
int g_prev_mouse_buttons = 0;
int g_hover_icon = -1;
int g_hover_close = -1;
int g_hover_min = -1;
int g_hover_max = -1;
int g_start_open = 0;
int g_start_hover = -1;
int g_ctx_open = 0, g_ctx_x = 0, g_ctx_y = 0, g_ctx_hover = -1;
uint32_t g_last_input_tick = 0;
uint8_t g_ss_mode = 0; /* 0 stars, 1 matrix */
uint16_t g_ss_timeout = 20; /* seconds */
int g_mode_changed = 0;
int g_exit_to_menu = 0;
int g_theme = 0; /* 0 Classic Blue, 1 XP Luna, 2 Dark Hacker */
uint8_t g_speaker_on = 1; /* PC Speaker state */

int login_screen_active = 1;
static int login_selected_user = 0; /* 0=Art, 1=Guest */
static int login_first_frame = 1;

typedef uint32_t u32u __attribute__((aligned(1)));

/* raw physical pixel helpers (no UI scaling) */
static inline void raw_put_pixel(int x, int y, uint32_t color) {
    uint8_t *p;
    if ((unsigned)x >= (unsigned)g_fb_w || (unsigned)y >= (unsigned)g_fb_h) return;
    p = bb_ptr() + ((uint32_t)y * (uint32_t)g_fb_w + (uint32_t)x) * 3u;
    p[0] = (uint8_t)color; p[1] = (uint8_t)(color >> 8); p[2] = (uint8_t)(color >> 16);
}
static inline uint32_t raw_get_pixel(int x, int y) {
    const uint8_t *p;
    if ((unsigned)x >= (unsigned)g_fb_w || (unsigned)y >= (unsigned)g_fb_h) return 0;
    p = bb_ptr() + ((uint32_t)y * (uint32_t)g_fb_w + (uint32_t)x) * 3u;
    return ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
}

/* Fill count consecutive 24bpp physical pixels: 4 pixels per 3 unaligned dword stores. */
void fill_row(uint8_t *p, int count, uint32_t c) {
    uint32_t b = c & 0xFFu, g = (c >> 8) & 0xFFu, r = (c >> 16) & 0xFFu;
    uint32_t d0 = b | (g << 8) | (r << 16) | (b << 24);
    uint32_t d1 = g | (r << 8) | (b << 16) | (g << 24);
    uint32_t d2 = r | (b << 8) | (g << 16) | (r << 24);
    while (count >= 4) {
        *(u32u *)(p + 0) = d0;
        *(u32u *)(p + 4) = d1;
        *(u32u *)(p + 8) = d2;
        p += 12; count -= 4;
    }
    while (count-- > 0) { p[0] = (uint8_t)b; p[1] = (uint8_t)g; p[2] = (uint8_t)r; p += 3; }
}

/* Raw physical rectangle fill (framebuffer backbuffer is always 24bpp). */
static void fill_rect_raw(int x, int y, int w, int h, uint32_t color) {
    int x2 = x + w, y2 = y + h;
    uint8_t *row;
    if (w <= 0 || h <= 0) return;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 > g_fb_w) x2 = g_fb_w;
    if (y2 > g_fb_h) y2 = g_fb_h;
    if (x >= x2 || y >= y2) return;
    row = bb_ptr() + ((uint32_t)y * (uint32_t)g_fb_w + (uint32_t)x) * 3u;
    for (; y < y2; y++) {
        fill_row(row, x2 - x, color);
        row += (uint32_t)g_fb_w * 3u;
    }
}

/* Physical rectangle fill clipped to the active dirty-rectangle region. */
void fill_rect_px(int x, int y, int w, int h, uint32_t color) {
    int i, n;
    if (w <= 0 || h <= 0) return;
    if (!clip_active()) {
        fill_rect_raw(x, y, w, h, color);
        return;
    }
    n = clip_rect_count();
    for (i = 0; i < n; i++) {
        int cx, cy, cw, ch, x0, y0, x1, y1;
        clip_rect_get(i, &cx, &cy, &cw, &ch);
        x0 = x > cx ? x : cx;
        y0 = y > cy ? y : cy;
        x1 = x + w < cx + cw ? x + w : cx + cw;
        y1 = y + h < cy + ch ? y + h : cy + ch;
        if (x0 < x1 && y0 < y1)
            fill_rect_raw(x0, y0, x1 - x0, y1 - y0, color);
    }
}

/* Logical rectangle fill: all UI code uses logical coordinates. */
void fill_rect(int x, int y, int w, int h, uint32_t color) {
    int s = g_scale > 0 ? g_scale : 1;
    fill_rect_px(x * s, y * s, w * s, h * s, color);
}

void fill_screen(uint32_t color) { fill_rect_px(0, 0, g_fb_w, g_fb_h, color); }

void draw_rect(int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    fill_rect(x, y, w, 1, color);
    fill_rect(x, y + h - 1, w, 1, color);
    fill_rect(x, y, 1, h, color);
    fill_rect(x + w - 1, y, 1, h, color);
}

/* Beveled panel helper used by the retro BIOS screens and windows. */
void draw_bevel(int x, int y, int w, int h, uint32_t face, uint32_t light, uint32_t dark) {
    fill_rect(x, y, w, h, face);
    fill_rect(x, y, w, 2, light);
    fill_rect(x, y, 2, h, light);
    fill_rect(x, y + h - 2, w, 2, dark);
    fill_rect(x + w - 2, y, 2, h, dark);
    draw_rect(x, y, w, h, 0x000000);
}

/* Glyph blitter, clipped to the screen; transparent=1 keeps background.
 * x,y are logical, scale is in logical font units (pixels = scale*g_scale). */
void draw_char_ex(int x, int y, char ch, uint32_t fg, uint32_t bg, int scale, int transparent) {
    uint8_t c = (uint8_t)ch;
    const uint8_t *glyph;
    uint8_t f0 = (uint8_t)fg, f1 = (uint8_t)(fg >> 8), f2 = (uint8_t)(fg >> 16);
    uint8_t b0 = (uint8_t)bg, b1 = (uint8_t)(bg >> 8), b2 = (uint8_t)(bg >> 16);
    uint8_t *bb = bb_ptr();
    int stride = g_fb_w * 3;
    int pxscale = scale * g_scale;
    int px0 = x * g_scale, py0 = y * g_scale;
    int row, col;
    if (c < 32 || c == 127) c = '?';
    if (clip_active() && !clip_intersects_px(px0, py0, 8 * pxscale, 8 * pxscale))
        return;
    glyph = FONT8X8[c];
    for (row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        int py = py0 + row * pxscale;
        for (col = 0; col < 8; col++) {
            int on = (bits & (uint8_t)(0x80 >> col)) != 0;
            uint8_t p0, p1, p2;
            int px = px0 + col * pxscale;
            if (!on && transparent) continue;
            p0 = on ? f0 : b0; p1 = on ? f1 : b1; p2 = on ? f2 : b2;
            if (pxscale == 1) {
                uint8_t *p;
                if ((unsigned)px >= (unsigned)g_fb_w || (unsigned)py >= (unsigned)g_fb_h) continue;
                if (!clip_contains_px(px, py)) continue;
                p = bb + py * stride + px * 3;
                p[0] = p0; p[1] = p1; p[2] = p2;
            } else {
                int sx, sy;
                for (sy = 0; sy < pxscale; sy++) {
                    int yy = py + sy;
                    if ((unsigned)yy >= (unsigned)g_fb_h) continue;
                    for (sx = 0; sx < pxscale; sx++) {
                        int xx = px + sx;
                        uint8_t *p;
                        if ((unsigned)xx >= (unsigned)g_fb_w) continue;
                        if (!clip_contains_px(xx, yy)) continue;
                        p = bb + yy * stride + xx * 3;
                        p[0] = p0; p[1] = p1; p[2] = p2;
                    }
                }
            }
        }
    }
}

void draw_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int scale) {
    int cx = x;
    while (*s) {
        if (*s == '\n') { y += 8 * scale; cx = x; }
        else { draw_char_ex(cx, y, *s, fg, bg, scale, 0); cx += 8 * scale; }
        s++;
    }
}
void draw_text_t(int x, int y, const char *s, uint32_t fg, int scale) {
    int cx = x;
    while (*s) {
        if (*s == '\n') { y += 8 * scale; cx = x; }
        else { draw_char_ex(cx, y, *s, fg, 0, scale, 1); cx += 8 * scale; }
        s++;
    }
}
/* Draw only the first n pixels-chars of s (no newline handling). */
void draw_text_n(int x, int y, const char *s, int n, uint32_t fg, uint32_t bg, int scale, int transparent) {
    int i;
    for (i = 0; i < n && s[i]; i++)
        draw_char_ex(x + i * 8 * scale, y, s[i], fg, bg, scale, transparent);
}

void draw_progress_bar(int x, int y, int w, int h, int percent, uint32_t fg, uint32_t bg, uint32_t border) {
    int fill_w;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    fill_rect(x, y, w, h, border);
    fill_rect(x + 1, y + 1, w - 2, h - 2, bg);
    fill_w = (w - 4) * percent / 100;
    if (fill_w > 0) fill_rect(x + 2, y + 2, fill_w, h - 4, fg);
}

void draw_button(int x, int y, int w, int h, const char *label, uint32_t bg, uint32_t border, uint32_t fg) {
    fill_rect(x, y, w, h, bg);
    draw_rect(x, y, w, h, border);
    draw_text_t(x + (w - k_strlen(label) * 8) / 2, y + (h - 8) / 2, label, fg, 1);
}

void draw_bevel_button(int x, int y, int w, int h, const char *label, int active) {
    uint32_t face = active ? 0x1D4ED8 : 0xC0C0C0;
    fill_rect(x, y, w, h, face);
    if (active) {
        draw_rect(x, y, w, h, 0x93C5FD);
        draw_text_t(x + (w - k_strlen(label) * 8) / 2, y + (h - 8) / 2, label, 0xFFFFFF, 1);
    } else {
        fill_rect(x, y, w, 2, 0xFFFFFF);
        fill_rect(x, y, 2, h, 0xFFFFFF);
        fill_rect(x, y + h - 2, w, 2, 0x404040);
        fill_rect(x + w - 2, y, 2, h, 0x404040);
        draw_rect(x, y, w, h, 0x000000);
        draw_text_t(x + (w - k_strlen(label) * 8) / 2, y + (h - 8) / 2, label, 0x101010, 1);
    }
}

void draw_floppy_icon(int x, int y, int scale, uint32_t body, uint32_t label, uint32_t metal) {
    int w = 72 * scale;
    int h = 72 * scale;
    int corner = 6 * scale;
    fill_rect(x, y, w, h, body);
    fill_rect(x + w - corner, y, corner, corner, 0x000000);
    fill_rect(x + 18 * scale, y + 2 * scale, 36 * scale, 22 * scale, metal);
    fill_rect(x + 40 * scale, y + 6 * scale, 8 * scale, 14 * scale, 0x888888);
    fill_rect(x + 12 * scale, y + 34 * scale, 48 * scale, 30 * scale, label);
    draw_rect(x + 12 * scale, y + 34 * scale, 48 * scale, 30 * scale, 0x999999);
    fill_rect(x + 16 * scale, y + 40 * scale, 28 * scale, 2 * scale, 0xCC3333);
    fill_rect(x + 16 * scale, y + 46 * scale, 34 * scale, 2 * scale, 0xCCCCCC);
    fill_rect(x + 16 * scale, y + 52 * scale, 30 * scale, 2 * scale, 0xCCCCCC);
    fill_rect(x + 30 * scale, y + 58 * scale, 12 * scale, 8 * scale, 0x333333);
    draw_rect(x, y, w, h, 0x222222);
}

/* Dirty-rectangle invalidation helpers for the window manager. */
void wm_invalidate_window(const Window *w) {
    if (!w || !w->used) return;
    dirty_add_logical(w->x, w->y, w->w + 6, w->h + 6);
}

void wm_invalidate_window_title(const Window *w) {
    if (!w || !w->used) return;
    dirty_add_logical(w->x, w->y, w->w + 6, TITLE_H + 6);
}

void wm_invalidate_taskbar(void) {
    dirty_add_logical(0, g_sh - 36, g_sw, 36);
}

void wm_invalidate_start_menu(void) {
    dirty_add_logical(start_menu_x(), start_menu_y(),
                      start_menu_w() + 6, start_menu_h() + 6);
}

void wm_invalidate_ctx_menu(void) {
    dirty_add_logical(g_ctx_x, g_ctx_y, 186, ctx_menu_h() + 6);
}

int win_find_by_type(int type) {
    int i;
    for (i = 0; i < g_win_count; i++) if (g_windows[i].used && g_windows[i].type == type) return i;
    return -1;
}
void win_refocus_top(void) {
    int i, old = g_focus;
    if (g_focus >= 0 && g_focus < g_win_count && g_windows[g_focus].used && !g_windows[g_focus].minimized) return;
    g_focus = -1;
    for (i = g_win_count - 1; i >= 0; i--)
        if (g_windows[i].used && !g_windows[i].minimized) { g_focus = i; break; }
    if (old >= 0 && old < g_win_count) wm_invalidate_window(&g_windows[old]);
    if (g_focus >= 0 && g_focus < g_win_count) wm_invalidate_window(&g_windows[g_focus]);
    wm_invalidate_taskbar();
}
void win_focus(int idx) {
    Window tmp, old_top;
    if (idx < 0 || idx >= g_win_count) return;
    if (g_focus >= 0 && g_focus < g_win_count && g_focus != idx)
        wm_invalidate_window(&g_windows[g_focus]);
    old_top = g_windows[g_win_count - 1];
    wm_invalidate_window(&old_top);
    g_windows[idx].minimized = 0;
    if (idx == g_win_count - 1) {
        g_focus = idx;
        wm_invalidate_window(&g_windows[idx]);
        wm_invalidate_taskbar();
        return;
    }
    tmp = g_windows[idx];
    for (; idx < g_win_count - 1; idx++) g_windows[idx] = g_windows[idx + 1];
    g_windows[g_win_count - 1] = tmp;
    g_focus = g_win_count - 1;
    wm_invalidate_window(&g_windows[g_focus]);
    wm_invalidate_taskbar();
    g_hover_close = g_hover_min = g_hover_max = -1;
}
void win_close(int idx) {
    int i;
    Window closed;
    if (idx < 0 || idx >= g_win_count) return;
    closed = g_windows[idx];
    wm_invalidate_window(&closed);
    if (g_focus >= 0 && g_focus < g_win_count && g_focus != idx)
        wm_invalidate_window(&g_windows[g_focus]);
    for (i = idx; i < g_win_count - 1; i++) g_windows[i] = g_windows[i + 1];
    g_windows[g_win_count - 1].used = 0;
    g_win_count--;
    g_focus = g_win_count - 1;
    win_refocus_top();
    if (g_focus >= 0 && g_focus < g_win_count)
        wm_invalidate_window(&g_windows[g_focus]);
    wm_invalidate_taskbar();
    g_drag = 0;
    g_hover_close = g_hover_min = g_hover_max = -1;
}
void win_clamp(Window *w) {
    int top = g_sh - 36;
    if (w->w > g_sw - 4) w->w = g_sw - 4;
    if (w->h > top - 4) w->h = top - 4;
    if (w->w < 160) w->w = 160;
    if (w->h < 100) w->h = 100;
    if (w->x < -w->w + 48) w->x = -w->w + 48;
    if (w->x > g_sw - 48) w->x = g_sw - 48;
    if (w->y < 0) w->y = 0;
    if (w->y > top - 28) w->y = top - 28;
}
void win_toggle_max(Window *w) {
    Window old = *w;
    if (!w->maximized) {
        w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
        w->x = 0; w->y = 0; w->w = g_sw; w->h = g_sh - 36;
        w->maximized = 1;
    } else {
        w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh;
        w->maximized = 0;
        win_clamp(w);
    }
    wm_invalidate_window(&old);
    wm_invalidate_window(w);
    g_drag = 0;
}
int win_create(int type) {
    int idx, dw = 440, dh = 300, top = g_sh - 36, n;
    int old_focus, have_old_focus = 0;
    Window old_focus_win;
    Window *w;
    if (g_win_count >= MAX_WINDOWS) win_close(0);
    old_focus = g_focus;
    if (old_focus >= 0 && old_focus < g_win_count) {
        old_focus_win = g_windows[old_focus];
        have_old_focus = 1;
    }
    idx = g_win_count++;
    w = &g_windows[idx];
    memset(w, 0, sizeof(Window));
    w->used = 1; w->type = type; w->minimized = 0; w->maximized = 0;
    if (type == APP_TERMINAL) { k_strcpy(w->title, "Terminal - Winter"); dw = 700; dh = 446; }
    else if (type == APP_NOTEPAD) { k_strcpy(w->title, "Notepad - Snowfall"); dw = 560; dh = 340; }
    else if (type == APP_CALC) { k_strcpy(w->title, "Calculator - Frost"); dw = 260; dh = 310; }
    else if (type == APP_MONITOR) { k_strcpy(w->title, "Task Manager - Winter"); dw = 620; dh = 420; }
    else if (type == APP_WELCOME) { k_strcpy(w->title, "Welcome - New Year 2027"); dw = 500; dh = 270; }
    else if (type == APP_FILES) { k_strcpy(w->title, "Files - A: Winter"); dw = 520; dh = 380; }
    else if (type == APP_MINES) { k_strcpy(w->title, "Minesweeper - Snowfield"); dw = 268; dh = 330; }
    else if (type == APP_DEVICES) { k_strcpy(w->title, "Device Manager - Winter"); dw = 700; dh = 420; }
    else if (type == APP_CLOCK) { k_strcpy(w->title, "Clock - New Year"); dw = 420; dh = 340; }
    else if (type == APP_PAINT) { k_strcpy(w->title, "Paint - Snow Art"); dw = 560; dh = 420; }
    else if (type == APP_HELP) { k_strcpy(w->title, "Help - Winter"); dw = 560; dh = 420; }
    else if (type == APP_HEXVIEW) { k_strcpy(w->title, "HexView - Frost"); dw = 620; dh = 420; }
    else if (type == APP_SETTINGS) { k_strcpy(w->title, "Settings - Winter"); dw = 560; dh = 400; }
    else if (type == APP_BROWSER) { k_strcpy(w->title, "Browser - Snow"); dw = 600; dh = 400; }
    else if (type == APP_NWFS) { k_strcpy(w->title, "NWFS Explorer"); dw = 720; dh = 460; }
    if (dw > g_sw - 16) dw = g_sw - 16;
    if (dh > top - 12) dh = top - 12;
    n = idx % 4;
    w->x = (g_sw - dw) / 2 + (n - 1) * 16;
    w->y = (top - dh) / 2 + (n - 1) * 12;
    if (w->x < 4) w->x = 4;
    if (w->y < 4) w->y = 4;
    if (w->x + dw > g_sw - 2) w->x = g_sw - dw - 2;
    if (w->y + dh > top - 2) w->y = top - dh - 2;
    w->w = dw; w->h = dh;
    g_focus = idx;
    if (have_old_focus) wm_invalidate_window(&old_focus_win);
    wm_invalidate_window(w);
    wm_invalidate_taskbar();
    g_hover_close = g_hover_min = g_hover_max = -1;
    return idx;
}

void open_app(int type) {
    int idx = win_find_by_type(type);
    if (idx >= 0) { win_focus(idx); return; }
    win_create(type);
    if (type == APP_TERMINAL) term_open();
    else if (type == APP_NOTEPAD) { note_len = 0; note_buf[0] = 0; note_name_focus = 0; k_strcpy(g_note_msg, "Ready"); }
    else if (type == APP_CALC) calc_reset();
    else if (type == APP_FILES) { files_sel = -1; k_strcpy(g_files_msg, "Enter opens. Del deletes saved note."); files_refresh_saved(); }
    else if (type == APP_MINES) mines_reset();
    else if (type == APP_DISPLAY) k_strcpy(g_display_msg, "DISPI mode");
    else if (type == APP_SETTINGS) k_strcpy(g_settings_msg, g_kbd_layout ? "\203\256\342\256\242\256" : "Ready");
    else if (type == APP_BROWSER) browser_open();
    else if (type == APP_NWFS) nwfs_explorer_open();
}

void draw_window_contents(const Window *w) {
    switch (w->type) {
        case APP_TERMINAL: draw_terminal(w); break;
        case APP_NOTEPAD:  draw_notepad(w); break;
        case APP_CALC:     draw_calc(w); break;
        case APP_MONITOR:  draw_monitor(w); break;
        case APP_WELCOME:  draw_welcome(w); break;
        case APP_FILES:    draw_files(w); break;
        case APP_MINES:    draw_mines(w); break;
        case APP_DISPLAY:  draw_display(w); break;
        case APP_SETTINGS: draw_settings(w); break;
        case APP_DEVICES:  draw_devices(w); break;
        case APP_CLOCK:    draw_clock_app(w); break;
        case APP_PAINT:    draw_paint(w); break;
        case APP_HELP:     draw_help(w); break;
        case APP_HEXVIEW:  draw_hexview(w); break;
        case APP_BROWSER: draw_browser(w); break;
        case APP_NWFS: draw_nwfs_explorer(w); break;
    }
}

uint32_t app_accent(int type) {
    switch (type) {
        case APP_TERMINAL: return 0x34D399;
        case APP_FILES: return 0xF6C177;
        case APP_MINES: return 0xFF7B72;
        case APP_DISPLAY: return 0xC084FC;
        case APP_SETTINGS: return 0xFB923C;
        case APP_DEVICES: return 0x22D3EE;
        case APP_CLOCK: return 0xFBBF24;
        case APP_PAINT: return 0xFB7185;
        case APP_HELP: return 0x38BDF8;
        case APP_HEXVIEW: return 0xA78BFA;
        case APP_BROWSER: return 0xA78BFA;
        case APP_NWFS: return 0x2DD4BF;
        case APP_MONITOR: return 0x60A5FA;
        case APP_WELCOME: return 0x60A5FA;
        default: return 0x60A5FA;
    }
}

void draw_bevel_edge(int x, int y, int w, int h, uint32_t light, uint32_t dark) {
    fill_rect(x, y, w, 1, light);
    fill_rect(x, y, 1, h, light);
    fill_rect(x, y + h - 1, w, 1, dark);
    fill_rect(x + w - 1, y, 1, h, dark);
}
static int g_wm_click_latched = 0;
/* Edge-detect left press once per physical click.
 * desktop_loop updates g_prev_mouse_buttons at end of loop; draw runs before that. */
static int wm_left_press_edge(void) {
    (void)g_wm_click_latched;
    return (g_mouse_buttons & 1) && !(g_prev_mouse_buttons & 1);
}
static void wm_left_press_consume(void) { /* click consumed by fallback handler */ }

static void win_btn_rects(const Window *w, int *x_close, int *x_max, int *x_min, int *by) {
    *by = w->y + 4;
    *x_close = w->x + w->w - 24;
    *x_max = w->x + w->w - 46;
    *x_min = w->x + w->w - 68;
}
int win_btn_hit(const Window *w, int mx, int my) {
    int xc, xm, xn, by;
    win_btn_rects(w, &xc, &xm, &xn, &by);
    if (point_in_rect(mx, my, xc, by, 18, 18)) return 1;
    if (point_in_rect(mx, my, xm, by, 18, 18)) return 2;
    if (point_in_rect(mx, my, xn, by, 18, 18)) return 3;
    return 0;
}

static const char *win_display_title(const Window *w) {
    if (w->type == APP_SETTINGS && g_kbd_layout)
        return "\215\240\341\342\340\256\251\252\250";
    return w->title;
}

void draw_window_frame(const Window *w, int idx) {
    int focused = (idx == g_focus);
    uint32_t frame = focused ? (g_theme==2?0x1E4A2E:(g_theme==1?0x3A78D8:0xAEB8CA)) : (g_theme==2?0x16301E:(g_theme==1?0x7A96BE:0x9AA4B6));
    uint32_t t0 = focused ? (g_theme==2?0x0A2A14:(g_theme==1?0x1C4E9A:0x1C4E9A)) : (g_theme==2?0x102418:0x6B778B);
    uint32_t t1 = focused ? (g_theme==2?0x1E6A3A:(g_theme==1?0x5AA0F0:0x3F83D8)) : (g_theme==2?0x1A3A24:0x8A95A8);
    uint32_t title_fg = focused ? (g_theme==2?0xB7FFCF:0xFFFFFF) : (g_theme==2?0x6FAE86:0xE5E7EB);
    uint32_t accent = app_accent(w->type);
    int xc, xm, xn, by, i, tw;
    /* shadow + outer 3D frame */
    fill_rect(w->x + 4, w->y + 4, w->w, w->h, 0x09111D);
    fill_rect(w->x, w->y, w->w, w->h, frame);
    draw_bevel_edge(w->x, w->y, w->w, w->h, 0xF3F6FB, 0x5A6578);
    draw_rect(w->x + 2, w->y + 2, w->w - 4, w->h - 4, 0x7A869A);
    /* title bar with retro gradient stripes */
    fill_rect(w->x + 3, w->y + 3, w->w - 6, TITLE_H - 2, t0);
    tw = w->w - 6;
    for (i = 0; i < tw; i++) {
        uint32_t r = ((t0 >> 16) & 0xFF) + ((((t1 >> 16) & 0xFF) - ((t0 >> 16) & 0xFF)) * i) / (tw > 1 ? tw - 1 : 1);
        uint32_t g = ((t0 >> 8) & 0xFF) + ((((t1 >> 8) & 0xFF) - ((t0 >> 8) & 0xFF)) * i) / (tw > 1 ? tw - 1 : 1);
        uint32_t b = (t0 & 0xFF) + (((t1 & 0xFF) - (t0 & 0xFF)) * i) / (tw > 1 ? tw - 1 : 1);
        fill_rect(w->x + 3 + i, w->y + 3, 1, TITLE_H - 2, (r << 16) | (g << 8) | b);
    }
    fill_rect(w->x + 3, w->y + TITLE_H, w->w - 6, 1, 0xF3F6FB);
    /* app badge */
    fill_rect(w->x + 8, w->y + 7, 12, 12, accent);
    draw_bevel_edge(w->x + 8, w->y + 7, 12, 12, 0xF8FAFC, 0x334155);
    fill_rect(w->x + 11, w->y + 10, 6, 6, (focused ? t0 : 0x7A8699));
    draw_text_n(w->x + 26, w->y + 9, win_display_title(w), (w->w - 104) / 8, title_fg, 0, 1, 1);
    /* winter touch on title bar */
    {
        int sx = w->x + w->w - 90;
        int sy = w->y + 6;
        if (sx > w->x + 120) {
            fill_rect(sx, sy + 2, 2, 2, 0xFFFFFFu);
            fill_rect(sx + 6, sy + 5, 2, 2, 0xD7ECFFu);
            fill_rect(sx + 12, sy + 1, 2, 2, 0xFFFFFFu);
            fill_rect(sx + 18, sy + 6, 2, 2, 0xD7ECFFu);
            /* tiny garland dots */
            fill_rect(sx + 28, sy + 5, 3, 3, 0xFF4D6Du);
            fill_rect(sx + 34, sy + 5, 3, 3, 0xFFD166u);
            fill_rect(sx + 40, sy + 5, 3, 3, 0x4ADE80u);
            fill_rect(sx + 46, sy + 5, 3, 3, 0x60A5FAu);
        }
    }
    /* content border */
    draw_bevel_edge(w->x + 3, w->y + TITLE_H + 1, w->w - 6, w->h - TITLE_H - 4, 0x6E7A8E, 0xF3F6FB);
    /* window buttons */
    win_btn_rects(w, &xc, &xm, &xn, &by);
    for (i = 0; i < 3; i++) {
        int bx = (i == 0) ? xc : (i == 1 ? xm : xn);
        int hov = (i == 0) ? (g_hover_close == idx) : (i == 1 ? (g_hover_max == idx) : (g_hover_min == idx));
        uint32_t bg, light, dark;
        if (i == 0) {
            bg = hov ? 0xFF5A5A : 0xE04646;      /* close: always red */
            light = hov ? 0xFFB0B0 : 0xFF8A8A;
            dark = 0x7A1E1E;
        } else {
            bg = hov ? 0xC9D7EE : 0xD8DCE6;
            light = hov ? 0xFFFFFF : 0xFBFCFF;
            dark = hov ? 0x6B7280 : 0x7A869A;
        }
        fill_rect(bx, by, 18, 18, bg);
        draw_bevel_edge(bx, by, 18, 18, light, dark);
    }
    /* close icon: white X */
    {
        uint32_t xcol = 0xFFFFFF;
        int x0 = xc + 4, y0 = by + 4;
        /* two diagonal strokes forming a clear cross/X */
        fill_rect(x0,     y0,     2, 2, xcol);
        fill_rect(x0 + 2, y0 + 2, 2, 2, xcol);
        fill_rect(x0 + 4, y0 + 4, 2, 2, xcol);
        fill_rect(x0 + 6, y0 + 6, 2, 2, xcol);
        fill_rect(x0 + 8, y0 + 8, 2, 2, xcol);
        fill_rect(x0 + 8, y0,     2, 2, xcol);
        fill_rect(x0 + 6, y0 + 2, 2, 2, xcol);
        fill_rect(x0 + 2, y0 + 6, 2, 2, xcol);
        fill_rect(x0,     y0 + 8, 2, 2, xcol);
    }
    /* maximize icon */
    {
        uint32_t ic = (g_hover_max == idx) ? 0x0F172A : 0x1F2937;
        if (w->maximized) {
            draw_rect(xm + 5, by + 4, 7, 6, ic);
            draw_rect(xm + 7, by + 7, 7, 6, ic);
        } else {
            draw_rect(xm + 5, by + 5, 8, 8, ic);
            fill_rect(xm + 6, by + 6, 6, 1, ic);
        }
    }
    /* minimize icon */
    fill_rect(xn + 5, by + 12, 8, 2, (g_hover_min == idx) ? 0x0F172A : 0x1F2937);
}

/* -------------------------------------------------------------------------- */
/* Start menu and taskbar (GUI chrome)                                        */
/* -------------------------------------------------------------------------- */

const int SM_L_APP[SM_L] = { APP_TERMINAL, APP_NOTEPAD, APP_PAINT, APP_CALC, APP_MINES, APP_HEXVIEW, APP_HELP, APP_WELCOME, APP_BROWSER };
static const char *const SM_L_LBL[SM_L] = { "Terminal", "Notepad", "Paint", "Calculator", "Minesweeper", "HexView", "Help", "Welcome", "Browser" };
const int SM_R_APP[SM_R] = { APP_NWFS, APP_FILES, APP_DISPLAY, APP_SETTINGS, APP_DEVICES, APP_MONITOR };
static const char *const SM_R_LBL[SM_R] = { "NWFS Explorer", "Floppy A:", "Display", "Settings", "Devices", "Monitor" };

int start_menu_w(void) { return 400; }
int start_menu_h(void) { return 44 + 8 + SM_L * 28 + 10 + 34; }
int start_menu_x(void) { return 6; }
int start_menu_y(void) { return g_sh - 36 - 4 - start_menu_h(); }

static void wm_start_activate(int item) {
    if (item >= 0 && item < SM_L) {
        g_start_open = 0; g_start_hover = -1;
        open_app(SM_L_APP[item]);
        return;
    }
    if (item >= SM_L && item < SM_L + SM_R) {
        g_start_open = 0; g_start_hover = -1;
        open_app(SM_R_APP[item - SM_L]);
        return;
    }
    if (item == SM_L + SM_R) { /* Reboot */
        outb(0x64, 0xFE);
        for (;;) __asm__ __volatile__("cli; hlt");
    }
    if (item == SM_L + SM_R + 2) { /* Lock: return to New Year login screen */
        g_start_open = 0; g_start_hover = -1;
        g_drag = 0;
        login_first_frame = 1;
        g_last_key = KEY_NONE;
        g_last_char = 0;
        login_screen_active = 1;
    }
    if (item == SM_L + SM_R + 1) { /* Shutdown */
        g_start_open = 0; g_start_hover = -1;
        system_poweroff();
    }
}

int start_item_at(int mx, int my) {
    int x = start_menu_x(), y = start_menu_y(), w = start_menu_w(), h = start_menu_h();
    int iy, i, lw, rw, rx, by;
    if (!g_start_open) return -1;
    if (!point_in_rect(mx, my, x, y, w, h)) return -1;
    lw = 200; rw = w - lw; rx = x + lw; iy = y + 44 + 8;
    for (i = 0; i < SM_L; i++) { if (point_in_rect(mx, my, x + 6, iy, lw - 12, 26)) return i; iy += 28; }
    iy = y + 44 + 8;
    for (i = 0; i < SM_R; i++) { if (point_in_rect(mx, my, rx + 6, iy, rw - 12, 26)) return SM_L + i; iy += 28; }
    by = y + h - 30;
    if (point_in_rect(mx, my, x + w - 252, by, 66, 24)) return SM_L + SM_R + 2; /* Lock */
    if (point_in_rect(mx, my, x + w - 180, by, 72, 24)) return SM_L + SM_R; /* Reboot */
    if (point_in_rect(mx, my, x + w - 100, by, 86, 24)) return SM_L + SM_R + 1; /* Shutdown */
    return -2;
}

void desktop_draw_start_menu(void) {
    int x = start_menu_x(), y = start_menu_y(), w = start_menu_w(), h = start_menu_h();
    int lw = 200, rw = w - lw, rx = x + lw, i, iy, by;
    fill_rect(x + 4, y + 4, w, h, 0x08101A);
    fill_rect(x, y, w, h, 0x1F4F9A);
    draw_rect(x, y, w, h, 0x0B2E66);
    for (i = 0; i < 44; i++) {
        uint32_t c = (i < 22) ? (0x2E6FD6 - i * 0x000203) : (0x1E56B8 - (i-22) * 0x000102);
        fill_rect(x + 1, y + 1 + i, w - 2, 1, c);
    }
    fill_rect(x + 10, y + 8, 28, 28, 0xF3F6FB);
    draw_rect(x + 10, y + 8, 28, 28, 0x0B2E66);
    fill_rect(x + 13, y + 11, 9, 9, 0xD94A3A);
    fill_rect(x + 23, y + 11, 9, 9, 0x4DAA4A);
    fill_rect(x + 13, y + 21, 9, 9, 0x3B82F6);
    fill_rect(x + 23, y + 21, 9, 9, 0xF2C14E);
    draw_text_t(x + 46, y + 14, "NWdisketteOS v1.0", 0xFFFFFF, 1);
    draw_text_t(x + 46, y + 26, "Floppy OS", 0xD7E8FF, 1);
    fill_rect(x + 1, y + 44, lw, h - 44 - 34, 0xF6F8FC);
    fill_rect(rx, y + 44, rw - 1, h - 44 - 34, 0xD7E6F8);
    fill_rect(rx, y + 44, 1, h - 44 - 34, 0x9CB7DD);
    draw_text_t(x + 12, y + 48, "Programs", 0x1F3F6A, 1);
    fill_rect(x + 10, y + 58, lw - 20, 1, 0xC7D5EA);
    iy = y + 44 + 8;
    for (i = 0; i < SM_L; i++) {
        int hov = (g_start_hover == i);
        if (hov) { fill_rect(x + 6, iy, lw - 12, 26, 0x2E62B8); draw_rect(x + 6, iy, lw - 12, 26, 0x8FB5F2); }
        fill_rect(x + 12, iy + 5, 16, 16, 0xE6EDF8);
        draw_rect(x + 12, iy + 5, 16, 16, hov ? 0xD7E8FF : 0x8AA3C7);
        draw_text_t(x + 16, iy + 9, ">", hov ? 0x1F4F9A : 0x3B6FB6, 1);
        draw_text_t(x + 34, iy + 9, SM_L_LBL[i], hov ? 0xFFFFFF : 0x111827, 1);
        iy += 28;
    }
    draw_text_t(rx + 12, y + 48, "System", 0x1F3F6A, 1);
    fill_rect(rx + 10, y + 58, rw - 20, 1, 0xAFC6E4);
    iy = y + 44 + 8;
    for (i = 0; i < SM_R; i++) {
        int idx = SM_L + i;
        int hov = (g_start_hover == idx);
        if (hov) { fill_rect(rx + 6, iy, rw - 12, 26, 0x3A7AD6); draw_rect(rx + 6, iy, rw - 12, 26, 0xB7D6FF); }
        fill_rect(rx + 12, iy + 5, 16, 16, 0xEEF4FC);
        draw_rect(rx + 12, iy + 5, 16, 16, hov ? 0xD7E8FF : 0x7FA2CC);
        draw_text_t(rx + 16, iy + 9, "*", hov ? 0xFFFFFF : 0x1F4F9A, 1);
        draw_text_t(rx + 34, iy + 9, SM_R_LBL[i], hov ? 0xFFFFFF : 0x163A66, 1);
        iy += 28;
    }
    by = y + h - 34;
    for (i = 0; i < 34; i++) {
        uint32_t c = (i < 17) ? (0x2D6BD0 - i * 0x000202) : (0x1A4FA8 - (i-17) * 0x000101);
        fill_rect(x + 1, by + i, w - 2, 1, c);
    }
    fill_rect(x + 1, by, w - 2, 1, 0x6FA3E8);
    {
        int lb = x + w - 252;
        int rb = x + w - 180;
        int sb = x + w - 100;
        int hovl = (g_start_hover == SM_L + SM_R + 2);
        int hovr = (g_start_hover == SM_L + SM_R);
        int hovs = (g_start_hover == SM_L + SM_R + 1);
        fill_rect(lb, by + 5, 66, 24, hovl ? 0x2FA8C8 : 0x247894);
        draw_bevel_edge(lb, by + 5, 66, 24, 0xC8F2FF, 0x0B3D4E);
        draw_text_t(lb + 17, by + 13, "Lock", 0xFFFFFF, 1);
        fill_rect(rb, by + 5, 72, 24, hovr ? 0x3F86E3 : 0x2E67C5);
        draw_bevel_edge(rb, by + 5, 72, 24, 0xB8D6FF, 0x0F3E86);
        draw_text_t(rb + 12, by + 13, "Reboot", 0xFFFFFF, 1);
        fill_rect(sb, by + 5, 86, 24, hovs ? 0xD85A4A : 0xC84A3A);
        draw_bevel_edge(sb, by + 5, 86, 24, 0xFFD0C8, 0x7A1F16);
        draw_text_t(sb + 11, by + 13, "Shutdown", 0xFFFFFF, 1);
    }
}

static void draw_tray_icon(int kind, int x, int y) {
    if (kind == 0) {
        fill_rect(x + 2, y + 11, 16, 6, 0x334155);
        fill_rect(x + 4, y + 6, 3, 5, 0x60A5FA);
        fill_rect(x + 9, y + 3, 3, 8, 0x60A5FA);
        fill_rect(x + 14, y + 6, 3, 5, 0x60A5FA);
        fill_rect(x + 8, y + 13, 4, 3, 0x22D3EE);
    } else if (kind == 1) {
        fill_rect(x + 3, y + 3, 14, 14, 0x3B82F6);
        fill_rect(x + 13, y + 3, 4, 4, 0x1E3A8A);
        fill_rect(x + 6, y + 4, 6, 4, 0xE5E7EB);
        fill_rect(x + 6, y + 11, 8, 5, 0xF8FAFC);
        draw_rect(x + 3, y + 3, 14, 14, 0x93C5FD);
    } else if (kind == 2) {
        fill_rect(x + 2, y + 5, 16, 10, 0x1F2937);
        draw_rect(x + 2, y + 5, 16, 10, 0x94A3B8);
        fill_rect(x + 4, y + 7, 2, 2, 0xCBD5E1);
        fill_rect(x + 7, y + 7, 2, 2, 0xCBD5E1);
        fill_rect(x + 10, y + 7, 2, 2, 0xCBD5E1);
        fill_rect(x + 13, y + 7, 2, 2, 0xCBD5E1);
        fill_rect(x + 5, y + 11, 10, 2, 0xCBD5E1);
    } else {
        fill_rect(x + 3, y + 3, 14, 14, 0x0F172A);
        draw_rect(x + 3, y + 3, 14, 14, 0x60A5FA);
        fill_rect(x + 10, y + 5, 1, 5, 0x93C5FD);
        fill_rect(x + 10, y + 10, 4, 1, 0x34D399);
        fill_rect(x + 10, y + 10, 1, 1, 0xF8FAFC);
    }
}

int taskbar_tray_x(void) { return g_sw - 198; }

int taskbar_tray_hit(int mx, int my) {
    int ty = g_sh - 36;
    int tx = taskbar_tray_x() + 6;
    int i;
    if (my < ty + 8 || my > ty + 27) return -1;
    for (i = 0; i < 4; i++) {
        int ix = tx + i * 22;
        int iw = (i == 3) ? 96 : 20;
        if (mx >= ix && mx < ix + iw) return i;
    }
    return -1;
}

void taskbar_button_rect(int i, int *bx, int *bw) {
    int avail = taskbar_tray_x() - 8 - 68;
    int n = g_win_count > 0 ? g_win_count : 1;
    int slot = avail / n;
    if (slot < 38) slot = 38;
    if (slot > 150) slot = 150;
    *bx = 68 + i * slot;
    *bw = slot - 2;
}

/* Main left-click dispatcher (called from desktop_loop before rendering). */
void handle_mouse_click(int mx, int my, int dbl) {
    int top, i;

    /* Desktop context menu open: it is drawn on top of everything. */
    if (g_ctx_open) {
        int item = ctx_item_at(mx, my);
        if (item >= 0) {
            wm_invalidate_ctx_menu();
            if (item == 3) dirty_add_full(); /* screensaver repainted the whole screen */
            handle_ctx_item(item);
            return;
        }
        if (item == -2) return; /* padding inside menu: swallow click */
        wm_invalidate_ctx_menu();
        g_ctx_open = 0;
        g_ctx_hover = -1;
        /* fall through to normal hit-testing */
    }

    /* Start menu open */
    if (g_start_open) {
        int item = start_item_at(mx, my);
        wm_invalidate_start_menu();
        wm_invalidate_taskbar();
        wm_left_press_consume();
        if (item >= 0) {
            wm_start_activate(item);
        } else if (point_in_rect(mx, my, 8, g_sh - 30, 54, 24)) {
            g_start_open = 0;
            g_start_hover = -1;
        } else if (item == -2) {
            /* inside menu but not on actionable row: keep menu open */
        } else {
            g_start_open = 0;
            g_start_hover = -1;
        }
        return;
    }

    /* Start button */
    if (point_in_rect(mx, my, 8, g_sh - 30, 54, 24)) {
        wm_left_press_consume();
        wm_invalidate_start_menu();
        wm_invalidate_taskbar();
        g_start_open = !g_start_open;
        g_start_hover = -1;
        g_ctx_open = 0;
        return;
    }

    /* Taskbar tray */
    {
        int tray = taskbar_tray_hit(mx, my);
        if (tray >= 0) wm_invalidate_taskbar();
        if (tray == 0) { wm_left_press_consume(); open_app(APP_MONITOR); return; }
        if (tray == 1) { wm_left_press_consume(); open_app(APP_FILES); return; }
        if (tray == 2) {
            int si;
            wm_left_press_consume();
            g_kbd_layout = !g_kbd_layout;
            k_strcpy(g_settings_msg, g_kbd_layout ? "\203\256\342\256\242\256" : "Ready");
            si = win_find_by_type(APP_SETTINGS);
            if (si >= 0) wm_invalidate_window(&g_windows[si]);
            return;
        }
        if (tray == 3) { wm_left_press_consume(); open_app(APP_CLOCK); return; }
    }

    /* Taskbar window buttons */
    if (my >= g_sh - 36) {
        wm_invalidate_taskbar();
        for (i = 0; i < g_win_count; i++) {
            int bx, bw;
            if (!g_windows[i].used) continue;
            taskbar_button_rect(i, &bx, &bw);
            if (point_in_rect(mx, my, bx, g_sh - 30, bw, 24)) {
                wm_left_press_consume();
                if (g_focus == i && !g_windows[i].minimized) {
                    g_windows[i].minimized = 1;
                    win_refocus_top();
                } else {
                    win_focus(i);
                }
                g_drag = 0;
                return;
            }
        }
        wm_left_press_consume();
        return;
    }

    /* Window area */
    top = window_top_at(mx, my);
    if (top >= 0) {
        Window *w;
        Window clicked = g_windows[top];
        wm_invalidate_window(&clicked);
        wm_left_press_consume();
        win_focus(top);
        if (g_focus < 0 || g_focus >= g_win_count) return;
        w = &g_windows[g_focus];

        /* [X] close button: only at start of active-window branch, no other clicks blocked */
        if (w->used == 1) {
            int xc, xm2, xn2, by2;
            win_btn_rects(w, &xc, &xm2, &xn2, &by2);
            if (point_in_rect(mx, my, xc, by2, 18, 18)) {
                win_close(g_focus);
                g_drag = 0;
                return;
            }
            if (point_in_rect(mx, my, xm2, by2, 18, 18)) {
                win_toggle_max(&g_windows[g_focus]);
                g_drag = 0;
                return;
            }
            if (point_in_rect(mx, my, xn2, by2, 18, 18)) {
                g_windows[g_focus].minimized = 1;
                win_refocus_top();
                g_drag = 0;
                return;
            }
        }

        /* title bar: start drag */
        if (point_in_rect(mx, my, w->x, w->y, w->w, TITLE_H)) {
            if (!w->maximized) {
                g_drag = 1;
                g_drag_off_x = mx - w->x;
                g_drag_off_y = my - w->y;
            }
            return;
        }

        /* content dispatch */
        switch (w->type) {
            case APP_CALC:     handle_calc_click(w, mx, my); break;
            case APP_MINES:    handle_mines_click(w, mx, my, 0); break;
            case APP_PAINT:    handle_paint_click(w, mx, my, 0); break;
            case APP_HELP:     handle_help_click(w, mx, my); break;
            case APP_HEXVIEW:  handle_hexview_click(w, mx, my); break;
            case APP_NOTEPAD:  handle_notepad_click(w, mx, my); break;
            case APP_FILES:    handle_files_click(w, mx, my, dbl); break;
            case APP_DISPLAY:  handle_display_click(w, mx, my); break;
            case APP_SETTINGS: handle_settings_click(w, mx, my); break;
            case APP_MONITOR:  handle_monitor_click(w, mx, my); break;
            case APP_BROWSER:  handle_browser_click(w, mx, my); break;
            case APP_NWFS:     handle_nwfs_click(w, mx, my, dbl); break;
            default: break;
        }
        return;
    }

    /* Desktop icon double-click */
    {
        int icon = desktop_icon_hit(mx, my);
        if (icon >= 0 && dbl) {
            wm_left_press_consume();
            open_app(desktop_icon_app(icon));
            return;
        }
    }

    /* click on empty desktop */
    wm_left_press_consume();
}

/* ---- Login screen + festive desktop (snow/garland) ---- */
#define SNOW_N 48
static uint16_t snow_x[SNOW_N];
static uint16_t snow_yfp[SNOW_N]; /* fixed point y*8 */
static uint8_t snow_speed[SNOW_N];
static uint8_t snow_phase[SNOW_N];
static uint8_t snow_inited = 0;
static uint32_t snow_frame = 0;

static uint32_t login_rnd(uint32_t *s) { *s = (*s * 1664525u) + 1013904223u; return *s; }

static void snow_init(void) {
    uint32_t seed = g_ticks ^ 0xC0FFEEu ^ (uint32_t)(g_sw > 0 ? g_sw : 800);
    int i;
    for (i = 0; i < SNOW_N; i++) {
        snow_x[i] = (uint16_t)(login_rnd(&seed) % (g_sw > 0 ? (uint32_t)g_sw : 800u));
        snow_yfp[i] = (uint16_t)((login_rnd(&seed) % (g_sh > 0 ? (uint32_t)g_sh : 600u)) * 8u);
        snow_speed[i] = (uint8_t)(4 + (login_rnd(&seed) % 5)); /* 4..8 */
        snow_phase[i] = (uint8_t)(login_rnd(&seed) & 15u);
    }
    snow_inited = 1;
}

static void snow_step_and_draw(int x0, int y0, int w, int h, int allow_sway) {
    int i;
    if (!snow_inited) snow_init();
    snow_frame++;
    for (i = 0; i < SNOW_N; i++) {
        int x, y;
        snow_yfp[i] = (uint16_t)(snow_yfp[i] + snow_speed[i]);
        y = (int)(snow_yfp[i] >> 3);
        x = (int)snow_x[i];
        if (allow_sway && (snow_frame % 12u) == (uint32_t)(i % 12)) {
            if ((i & 1) == 0) x += ((snow_phase[i] & 1u) ? 1 : -1);
            else x += ((snow_phase[i] & 2u) ? 1 : 0);
            if (x < x0) x = x0 + w - 2;
            if (x >= x0 + w) x = x0 + 1;
            snow_x[i] = (uint16_t)x;
        }
        if (y >= y0 + h) {
            uint32_t seed = g_ticks ^ (uint32_t)i * 1103515245u;
            snow_yfp[i] = (uint16_t)(y0 * 8);
            snow_x[i] = (uint16_t)(x0 + (int)(login_rnd(&seed) % (uint32_t)(w > 2 ? w - 2 : 2)));
            snow_speed[i] = (uint8_t)(4 + (login_rnd(&seed) % 5));
        }
        y = (int)(snow_yfp[i] >> 3);
        x = (int)snow_x[i];
        if (x >= x0 && x < x0 + w && y >= y0 && y < y0 + h) {
            uint32_t c = (i % 3 == 0) ? 0xFFFFFFu : ((i % 3 == 1) ? 0xD7ECFFu : 0xA9D4FFu);
            fill_rect(x, y, 2, 2, c);
            if (snow_speed[i] > 6) fill_rect(x + 1, y, 1, 1, 0xFFFFFFu);
        }
    }
}

static void draw_garland(int y) {
    int x;
    int sw = g_sw > 0 ? g_sw : 800;
    fill_rect(0, y + 6, sw, 2, 0x35516Bu);
    for (x = 8; x < sw - 8; x += 22) {
        uint32_t colors[5] = { 0xFF4D6Du, 0xFFD166u, 0x4ADE80u, 0x60A5FAu, 0xF472B6u };
        uint32_t c = colors[((x / 22) + (int)(snow_frame / 10u)) % 5];
        if (((x / 22) + (int)(snow_frame / 6u)) % 7 == 0) c = 0xFFF7CCu;
        fill_rect(x, y + 4, 8, 10, c);
        fill_rect(x + 1, y + 5, 6, 8, c);
        fill_rect(x + 2, y + 6, 2, 2, 0xFFFFFFu);
        draw_rect(x, y + 4, 8, 10, 0x1F2937u);
        fill_rect(x + 2, y + 2, 4, 3, 0x6B7280u);
    }
}

void login_draw_and_handle(void) {
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int card_w = 420, card_h = 280;
    int card_x = (sw - card_w) / 2;
    int card_y = (sh - card_h) / 2 + 40;
    int mx = g_mouse_x / (g_scale > 0 ? g_scale : 1);
    int my = g_mouse_y / (g_scale > 0 ? g_scale : 1);
    int left_press = wm_left_press_edge();
    static uint32_t last_enter_ms = 0;

    if (!snow_inited) snow_init();

    fill_screen(0x0A2747u);
    fill_rect(0, 0, sw, 90, 0x0F3A66u);
    fill_rect(0, 90, sw, 2, 0x5FA8E6u);
    draw_garland(0);
    /* snow hills */
    fill_rect(0, sh - 70, sw, 70, 0xEAF6FFu);
    fill_rect(0, sh - 70, sw, 6, 0xFFFFFFu);
    fill_rect(40, sh - 92, 180, 30, 0xEAF6FFu);
    fill_rect(180, sh - 104, 220, 42, 0xF5FBFFu);
    fill_rect(sw - 260, sh - 98, 220, 36, 0xF2F9FFu);
    snow_step_and_draw(0, 0, sw, sh, 1);

    /* big RTC clock */
    {
        int cs = 3;
        int cw = k_strlen(g_clock_str) * 8 * cs;
        draw_text_t((sw - cw) / 2, 28, g_clock_str, 0xFFFFFFu, cs);
    }
    {
        const char *title = "NWdisketteOS v1.0 - Happy New Year 2027!";
        int tw = k_strlen(title) * 8;
        draw_text_t((sw - tw) / 2, 86, title, 0xFFE38Au, 1);
    }

    /* card */
    fill_rect(card_x + 6, card_y + 6, card_w, card_h, 0x08182Cu);
    fill_rect(card_x, card_y, card_w, card_h, 0x123A63u);
    draw_rect(card_x, card_y, card_w, card_h, 0x7DD3FCu);
    fill_rect(card_x + 1, card_y + 1, card_w - 2, 2, 0xA7E4FFu);
    draw_text_t(card_x + 24, card_y + 24, "Welcome", 0xFFFFFFu, 2);
    draw_text_t(card_x + 24, card_y + 48, "Select profile to sign in", 0xB9D7F2u, 1);
    draw_floppy_icon(card_x + card_w - 110, card_y + 26, 1, 0x2E6FE8u, 0xF2F6FCu, 0xC0C8D8u);

    /* profiles */
    {
        int ux = card_x + 24, uy = card_y + 90, uw = card_w - 48, uh = 40;
        fill_rect(ux, uy, uw, uh, (login_selected_user == 0) ? 0x1D5FA8u : 0x184A7Au);
        draw_rect(ux, uy, uw, uh, (login_selected_user == 0) ? 0xA7E4FFu : 0x5A8DB8u);
        fill_rect(ux + 10, uy + 8, 24, 24, 0xF59E0Bu); draw_rect(ux + 10, uy + 8, 24, 24, 0xFFE8A3u);
        draw_text_t(ux + 18, uy + 16, "A", 0x3B2A00u, 1);
        draw_text_t(ux + 44, uy + 12, "Art", 0xFFFFFFu, 1);
        draw_text_t(ux + 44, uy + 24, "Administrator", 0xB9D7F2u, 1);
        uy += 52;
        fill_rect(ux, uy, uw, uh, (login_selected_user == 1) ? 0x1D5FA8u : 0x184A7Au);
        draw_rect(ux, uy, uw, uh, (login_selected_user == 1) ? 0xA7E4FFu : 0x5A8DB8u);
        fill_rect(ux + 10, uy + 8, 24, 24, 0x60A5FAu); draw_rect(ux + 10, uy + 8, 24, 24, 0xD7ECFFu);
        draw_text_t(ux + 18, uy + 16, "G", 0x102A43u, 1);
        draw_text_t(ux + 44, uy + 12, "Guest", 0xFFFFFFu, 1);
        draw_text_t(ux + 44, uy + 24, "Limited profile", 0xB9D7F2u, 1);
    }
    /* Sign In button */
    {
        int bx = card_x + card_w - 140;
        int by = card_y + card_h - 52;
        fill_rect(bx, by, 116, 32, 0x22A35Au);
        draw_rect(bx, by, 116, 32, 0xD7FFE7u);
        fill_rect(bx + 1, by + 1, 114, 2, 0x86EFACu);
        draw_text_t(bx + 24, by + 12, "Sign In", 0xFFFFFFu, 1);
        draw_text_t(card_x + 24, card_y + card_h - 40, "Enter or click Sign In", 0xB9D7F2u, 1);

        if (left_press) {
            int ux = card_x + 24, uy = card_y + 90, uw = card_w - 48, uh = 40;
            if (point_in_rect(mx, my, ux, uy, uw, uh)) {
                login_selected_user = 0;
                wm_left_press_consume(); g_prev_mouse_buttons = g_mouse_buttons; g_last_key = KEY_NONE; g_last_char = 0;
            } else if (point_in_rect(mx, my, ux, uy + 52, uw, uh)) {
                login_selected_user = 1;
                wm_left_press_consume(); g_prev_mouse_buttons = g_mouse_buttons; g_last_key = KEY_NONE; g_last_char = 0;
            } else if (point_in_rect(mx, my, bx, by, 116, 32)) {
                login_screen_active = 0;
                wm_left_press_consume(); g_prev_mouse_buttons = g_mouse_buttons; g_last_key = KEY_NONE; g_last_char = 0;
            } else {
                wm_left_press_consume(); g_prev_mouse_buttons = g_mouse_buttons;
            }
        }
    }

    if (g_last_key == KEY_ENTER || g_last_char == '\n' || g_last_char == '\r') {
        uint32_t now = ms_now();
        if ((uint32_t)(now - last_enter_ms) > 250u) {
            login_screen_active = 0;
            last_enter_ms = now;
        }
        g_last_key = KEY_NONE; g_last_char = 0;
    }

    g_start_open = 0; g_ctx_open = 0; g_drag = 0; g_focus = -1;
    g_hover_close = g_hover_min = g_hover_max = -1;
}

void desktop_draw_taskbar(void) {
    int w = g_sw, h = g_sh, ty = h - 36, i;
    int tray_x = taskbar_tray_x();
    uint32_t panel = (g_theme==2)?0x0A1410:(g_theme==1?0x245DCC:0xC8CEDA);
    uint32_t p_hi = (g_theme==2)?0x1E3A28:(g_theme==1?0x4D8AF0:0xF6F8FC);
    uint32_t p_lo = (g_theme==2)?0x06100A:(g_theme==1?0x153A8A:0x6B7688);
    /* full-width panel to right edge */
    fill_rect(0, ty, w, 36, panel);
    fill_rect(0, ty, w, 1, p_hi);
    fill_rect(0, ty + 1, w, 1, panel);
    fill_rect(0, h - 1, w, 1, p_lo);
    {
        uint32_t bg = g_start_open ? ((g_theme==2)?0x12301C:(g_theme==1?0x2E8B3A:0xBFC7D8)) : ((g_theme==2)?0x163A22:(g_theme==1?0x3FA84A:0xD6DBE6));
        uint32_t light = g_start_open ? ((g_theme==2)?0x0A1A10:(g_theme==1?0x1E6A2A:0x7A869B)) : ((g_theme==2)?0x2E6A3A:(g_theme==1?0x8BE08A:0xFBFCFF));
        uint32_t dark = g_start_open ? ((g_theme==2)?0x2A5A36:(g_theme==1?0x8BE08A:0xF4F7FB)) : ((g_theme==2)?0x08120C:(g_theme==1?0x1E5A28:0x6E7A8E));
        fill_rect(8, ty + 6, 54, 24, bg);
        draw_bevel_edge(8, ty + 6, 54, 24, light, dark);
        draw_bevel_edge(9, ty + 7, 52, 22, g_start_open ? dark : light, g_start_open ? light : dark);
        fill_rect(12, ty + 11, 4, 4, (g_theme==2)?0x00CC66:0x1E40AF);
        fill_rect(17, ty + 11, 4, 4, (g_theme==2)?0x00AA55:0x3B82F6);
        fill_rect(12, ty + 16, 4, 4, (g_theme==2)?0x55FF99:0x60A5FA);
        fill_rect(17, ty + 16, 4, 4, (g_theme==2)?0x00FF88:0x1D4ED8);
        draw_text_t(24, ty + 14, "Start", (g_theme==0)?0x111827:0xFFFFFF, 1);
    }
    for (i = 0; i < g_win_count; i++) {
        int bx, bw, active, minimized, maxc;
        uint32_t bg, fg, light, dark;
        char tbuf[24];
        if (!g_windows[i].used) continue;
        taskbar_button_rect(i, &bx, &bw);
        if (bx + bw > tray_x - 6) continue;
        active = (i == g_focus) && !g_windows[i].minimized;
        minimized = g_windows[i].minimized;
        if (g_theme==2) {
            if (active) { bg=0x163822; light=0x08120C; dark=0x2E6A3A; }
            else if (minimized) { bg=0x0E1E16; light=0x1E3A28; dark=0x08120C; }
            else { bg=0x12261A; light=0x1E3A28; dark=0x08120C; }
            fg = active ? 0xB7FFCF : (minimized ? 0x4F8A66 : 0x7FE0A8);
        } else if (g_theme==1) {
            if (active) { bg=0x2F6FE0; light=0x174A9A; dark=0x8FC0FF; }
            else if (minimized) { bg=0x3A73C8; light=0x8FC0FF; dark=0x174A9A; }
            else { bg=0x2D66C8; light=0x7FB5FF; dark=0x174A9A; }
            fg = 0xFFFFFF;
        } else {
            if (active) { bg = 0xB9C4D8; light = 0x6E7A8E; dark = 0xF4F7FB; }
            else if (minimized) { bg = 0xD3D9E5; light = 0xFBFCFF; dark = 0x8A95A8; }
            else { bg = 0xDDE3EE; light = 0xFBFCFF; dark = 0x7C889C; }
            fg = active ? 0x0F172A : (minimized ? 0x5B6678 : 0x1F2937);
        }
        maxc = (bw - 22) / 8; if (maxc > 16) maxc = 16; if (maxc < 1) maxc = 1;
        k_strncpy(tbuf, win_display_title(&g_windows[i]), maxc + 1);
        fill_rect(bx, ty + 6, bw, 24, bg);
        draw_bevel_edge(bx, ty + 6, bw, 24, light, dark);
        if (active) {
            draw_bevel_edge(bx + 1, ty + 7, bw - 2, 22, 0x8A95A8, 0xE8EDF6);
            fill_rect(bx + 3, ty + 8, 3, 20, app_accent(g_windows[i].type));
        } else {
            fill_rect(bx + 3, ty + 9, 3, 18, minimized ? 0x8A95A8 : app_accent(g_windows[i].type));
        }
        if (minimized) { fill_rect(bx + bw - 10, ty + 24, 4, 2, 0x6B7280); }
        draw_text_t(bx + 10, ty + 14, tbuf, fg, 1);
    }
    {
        int tx = tray_x;
        uint32_t tbg = (g_theme==2)?0x0E1E16:(g_theme==1?0x1D57B8:0xC4CBD8);
        uint32_t tfg = (g_theme==2)?0x7FE0A8:(g_theme==1?0xFFFFFF:0x111827);
        int tray_w = w - tx; /* extend to right edge */
        fill_rect(tx, ty + 4, tray_w, 28, tbg);
        draw_bevel_edge(tx, ty + 4, tray_w, 28, (g_theme==0)?0x7A869B:0x0A1A2A, (g_theme==0)?0xF4F7FB:0x6FA8FF);
        draw_tray_icon(0, tx + 6, ty + 8);
        draw_tray_icon(1, tx + 28, ty + 8);
        draw_tray_icon(2, tx + 50, ty + 8);
        fill_rect(tx + 72, ty + 8, tray_w - 76, 20, (g_theme==2)?0x08120C:(g_theme==1?0x1A4FA8:0xB8C2D2));
        draw_bevel_edge(tx + 72, ty + 8, tray_w - 76, 20, (g_theme==0)?0x7A869B:0x0A1A2A, (g_theme==0)?0xEEF2F8:0x8FC0FF);
        draw_tray_icon(3, tx + 74, ty + 9);
        draw_text_t(tx + 96, ty + 14, g_clock_str, tfg, 1);
        draw_text_t(tx + 170, ty + 14, g_kbd_layout ? "RU" : "EN", tfg, 1);
    }
}

void draw_welcome(const Window *w)
{
    int x0 = w->x + 1, y0 = w->y + TITLE_H;
    int iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int i, r;

    /* winter gradient backdrop inside the window */
    for (i = 0; i < 8; i++) {
        int band_y = y0 + (ih * i) / 8;
        int band_h = (ih * (i + 1)) / 8 - (ih * i) / 8;
        uint32_t c = 0x0A2444u + ((uint32_t)i * 0x000405u);
        fill_rect(x0, band_y, iw, band_h, c);
    }
    /* snow hills at the bottom */
    fill_rect(x0, y0 + ih - 34, iw, 34, 0xEAF6FFu);
    fill_rect(x0, y0 + ih - 34, iw, 2, 0xFFFFFFu);
    /* falling snow */
    {
        uint32_t seed = 0x57454C43u ^ (uint32_t)w->w;
        for (i = 0; i < 26; i++) {
            int sx, sy;
            seed = seed * 1664525u + 1013904223u; sx = (int)(seed % (uint32_t)(iw > 2 ? iw - 2 : 2));
            seed = seed * 1664525u + 1013904223u; sy = (int)(seed % (uint32_t)(ih > 2 ? ih - 2 : 2));
            fill_rect(x0 + sx, y0 + sy, 2, 2, (i & 1) ? 0xFFFFFFu : 0xA9D4FFu);
        }
    }
    /* Christmas tree on the left */
    {
        int tx = x0 + 62, by = y0 + ih - 34;
        int s = (ih > 230) ? 2 : 1;
        fill_rect(tx - 3 * s, by - 6 * s, 6 * s, 8 * s, 0x7A4A1Eu);
        for (i = 0; i < 3; i++) {
            int h = 16 * s;
            int bottom = by - (6 + i * 10) * s;
            int top = bottom - h;
            int half = (18 - i * 4) * s;
            for (r = 0; r < h; r++) {
                int ww = (half * r) / (h > 1 ? h - 1 : 1);
                fill_rect(tx - ww, top + r, ww * 2 + 1, 1, ((r + i) & 1) ? 0x15803Du : 0x1EA354u);
            }
        }
        fill_rect(tx - 10 * s, by - 14 * s, 2 * s, 2 * s, 0xEF4444u);
        fill_rect(tx + 6 * s,  by - 16 * s, 2 * s, 2 * s, 0xFACC15u);
        fill_rect(tx - 2 * s,  by - 26 * s, 2 * s, 2 * s, 0x60A5FAu);
        fill_rect(tx - 2 * s,  by - 43 * s, 4 * s, 3 * s, 0xFFD166u);
        fill_rect(tx - 1 * s,  by - 46 * s, 2 * s, 8 * s, 0xFFE38Au);
    }
    /* greeting text */
    draw_text_t(x0 + iw - 12 - 21 * 8, y0 + 18, "Happy New Year 2027!", 0xFFE38Au, 1);
    draw_text_t(x0 + iw - 12 - 26 * 8, y0 + 36, "May your floppies never fail!", 0xD7ECFFu, 1);
    draw_text_t(x0 + iw / 2 - k_strlen("NWdisketteOS v1.0") * 4, y0 + 62, "NWdisketteOS v1.0", 0xFFFFFFu, 1);
    draw_text_t(x0 + iw / 2 - k_strlen("Winter Edition - 1.44 MB of joy") * 4, y0 + 80, "Winter Edition - 1.44 MB of joy", 0xB9D7F2u, 1);
    draw_text_t(x0 + 12, y0 + ih - 16, "Press Enter or Esc to close", 0x1E3A5Fu, 1);
}
