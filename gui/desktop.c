#include "desktop.h"
#include "nw_irq.h"

#define ICON_COLS 3
#define ICON_PIC_W 40
#define ICON_PIC_H 40
#define ICON_TXT_Y_OFFSET 46
#define ICON_XMARGIN 20
#define ICON_YMARGIN 18

static const char *const ICON_LABELS[ICON_COUNT] = { "Floppy A:", "Terminal", "Notepad", "Paint", "Calc", "Mines", "HexView", "Devices", "Monitor", "Display", "Settings", "Help", "Welcome", "Browser" };
static const int ICON_APP[ICON_COUNT] = { APP_FILES, APP_TERMINAL, APP_NOTEPAD, APP_PAINT, APP_CALC, APP_MINES, APP_HEXVIEW, APP_DEVICES, APP_MONITOR, APP_DISPLAY, APP_SETTINGS, APP_HELP, APP_WELCOME, APP_BROWSER };

static void icon_rect(int i, int *x, int *y) {
    int col = i / 6;
    int row = i % 6;
    *x = ICON_XMARGIN + col * 96;
    *y = ICON_YMARGIN + row * 86;
}

int desktop_icon_hit(int mx, int my) {
    int i, x, y;
    for (i = 0; i < ICON_COUNT; i++) {
        icon_rect(i, &x, &y);
        if (mx >= x && mx < x + ICON_W && my >= y && my < y + ICON_H) return i;
    }
    return -1;
}

int desktop_icon_app(int icon_idx) {
    if (icon_idx < 0 || icon_idx >= ICON_COUNT) return -1;
    return ICON_APP[icon_idx];
}

const char *desktop_icon_label(int icon_idx) {
    if (icon_idx < 0 || icon_idx >= ICON_COUNT) return "";
    return ICON_LABELS[icon_idx];
}

static void draw_icon_label_crisp(int tx, int ty, const char *label) {
    int lx = tx + (ICON_W - k_strlen(label) * 8) / 2;
    int ly = ty + ICON_TXT_Y_OFFSET;
    /* subtle dark outline for readability */
    draw_text_t(lx - 1, ly, label, 0x06101E, 1);
    draw_text_t(lx + 1, ly, label, 0x06101E, 1);
    draw_text_t(lx, ly - 1, label, 0x06101E, 1);
    draw_text_t(lx, ly + 1, label, 0x06101E, 1);
    draw_text_t(lx + 1, ly + 1, label, 0x06101E, 1);
    draw_text_t(lx, ly, label, 0xF5F8FC, 1);
}

void desktop_draw_icons(void) {
    int i;
    for (i = 0; i < ICON_COUNT; i++) {
        int tx, ty, px, py;
        icon_rect(i, &tx, &ty);
        if (tx + ICON_W > g_sw) continue;
        fill_rect(tx, ty, ICON_W, ICON_H, 0x0F1B2E);
        draw_rect(tx, ty, ICON_W, ICON_H, 0x334A6E);
        fill_rect(tx + 1, ty + 1, ICON_W - 2, 1, 0xFFFFFF);
        fill_rect(tx + 1, ty + 1, 1, ICON_H - 2, 0xFFFFFF);
        fill_rect(tx + 1, ty + ICON_H - 2, ICON_W - 2, 1, 0x000000);
        fill_rect(tx + ICON_W - 2, ty + 1, 1, ICON_H - 2, 0x000000);
        px = tx + (ICON_W - ICON_PIC_W) / 2;
        py = ty + 8;
        fill_rect(px, py, ICON_PIC_W, ICON_PIC_H, 0x1E2435);
        draw_rect(px, py, ICON_PIC_W, ICON_PIC_H, 0x5A7A9E);
        if (i == 0) { /* Floppy A: */
            fill_rect(px + 6, py + 6, 28, 28, 0x2563EB);
            fill_rect(px + 20, py + 10, 6, 6, 0x14406B);
            fill_rect(px + 32, py + 12, 2, 4, 0x64748B);
            fill_rect(px + 10, py + 20, 20, 2, 0xCBD5E1);
            fill_rect(px + 10, py + 30, 20, 2, 0xCBD5E1);
            fill_rect(px + 10, py + 40, 20, 2, 0xCBD5E1);
            fill_rect(px + 19, py + 5, 2, 14, 0x64748B);
            fill_rect(px + 27, py + 5, 2, 14, 0x64748B);
        } else if (i == 1) { /* Terminal */
            fill_rect(px + 2, py + 2, 36, 36, 0x0B1220);
            draw_rect(px + 2, py + 2, 36, 36, 0x475569);
            fill_rect(px + 3, py + 5, 34, 8, 0x1D4ED8);
            draw_text_t(px + 12, py + 22, ">_", 0x5CE68A, 2);
        } else if (i == 2) { /* Notepad */
            fill_rect(px + 4, py + 4, 32, 32, 0xFFF1E8);
            draw_rect(px + 4, py + 4, 32, 32, 0x94A3B8);
            fill_rect(px + 5, py + 5, 2, 22, 0x64748B);
            fill_rect(px + 38, py + 5, 2, 22, 0x64748B);
            fill_rect(px + 5, py + 5, 32, 2, 0x64748B);
            fill_rect(px + 5, py + 31, 32, 2, 0x64748B);
            fill_rect(px + 7, py + 8, 26, 1, 0x64748B);
            fill_rect(px + 7, py + 14, 26, 1, 0x64748B);
            fill_rect(px + 7, py + 20, 26, 1, 0x64748B);
            fill_rect(px + 7, py + 26, 26, 1, 0x64748B);
        } else if (i == 3) { /* Paint */
            fill_rect(px + 4, py + 4, 32, 32, 0xFFF1E8);
            draw_rect(px + 4, py + 4, 32, 32, 0x94A3B8);
            fill_rect(px + 5, py + 5, 8, 8, 0xFF004D);
            fill_rect(px + 17, py + 5, 8, 8, 0x29ADFF);
            fill_rect(px + 5, py + 15, 8, 8, 0x00E436);
            fill_rect(px + 17, py + 15, 8, 8, 0xFFEC27);
            fill_rect(px + 7, py + 19, 26, 2, 0xAB5236);
        } else if (i == 4) { /* Calc */
            fill_rect(px + 4, py + 4, 32, 20, 0x0F1B2E);
            draw_rect(px + 4, py + 4, 32, 20, 0x334A6E);
            draw_text_t(px + 5, py + 6, "789", 0xE5EAF3, 1);
            draw_text_t(px + 5, py + 12, "456", 0xE5EAF3, 1);
            draw_text_t(px + 5, py + 18, "123", 0xE5EAF3, 1);
            fill_rect(px + 4, py + 24, 20, 6, 0x1B2A44);
            fill_rect(px + 26, py + 24, 20, 6, 0x1B2A44);
            fill_rect(px + 4, py + 32, 20, 6, 0x1B2A44);
            fill_rect(px + 26, py + 32, 20, 6, 0x1B2A44);
            fill_rect(px + 4, py + 40, 20, 6, 0x1B2A44);
            fill_rect(px + 26, py + 40, 20, 6, 0x1B2A44);
        } else if (i == 5) { /* Mines */
            fill_rect(px + 4, py + 4, 32, 32, 0xF3E8FF);
            draw_rect(px + 4, py + 4, 32, 32, 0x93C5FD);
            fill_rect(px + 6, py + 6, 4, 4, 0xEF4444); fill_rect(px + 12, py + 6, 4, 4, 0xEF4444); fill_rect(px + 22, py + 6, 4, 4, 0xEF4444);
            fill_rect(px + 6, py + 12, 4, 4, 0xEF4444); fill_rect(px + 18, py + 12, 4, 4, 0xEF4444); fill_rect(px + 24, py + 12, 4, 4, 0xEF4444);
            fill_rect(px + 6, py + 18, 4, 4, 0xEF4444); fill_rect(px + 18, py + 18, 4, 4, 0xEF4444);
            fill_rect(px + 6, py + 24, 4, 4, 0xEF4444); fill_rect(px + 12, py + 24, 4, 4, 0xEF4444);
        } else if (i == 6) { /* HexView */
            fill_rect(px + 4, py + 4, 32, 32, 0x111827);
            draw_rect(px + 4, py + 4, 32, 32, 0xA78BFA);
            draw_text_t(px + 8, py + 8, "00", 0xA78BFA, 1);
            draw_text_t(px + 8, py + 16, "FF", 0x5CE68A, 1);
        } else if (i == 7) { /* Devices */
            fill_rect(px + 6, py + 6, 28, 28, 0x1E3A8A);
            draw_rect(px + 6, py + 6, 28, 28, 0x93C5FD);
            fill_rect(px + 8, py + 8, 4, 4, 0x60A5FA); fill_rect(px + 16, py + 8, 4, 4, 0x60A5FA);
            fill_rect(px + 8, py + 16, 4, 4, 0x60A5FA); fill_rect(px + 16, py + 16, 4, 4, 0x60A5FA);
            fill_rect(px + 8, py + 24, 4, 4, 0x60A5FA); fill_rect(px + 16, py + 24, 4, 4, 0x60A5FA);
            fill_rect(px + 8, py + 16, 4, 4, 0x60A5FA);
        } else if (i == 8) { /* Monitor */
            fill_rect(px + 4, py + 4, 32, 20, 0x0F1B2E);
            draw_rect(px + 4, py + 4, 32, 20, 0x60A5FA);
            fill_rect(px + 5, py + 5, 4, 12, 0x34D399);
            fill_rect(px + 11, py + 5, 4, 12, 0x34D399);
            fill_rect(px + 17, py + 5, 4, 12, 0x34D399);
            fill_rect(px + 23, py + 5, 4, 12, 0x34D399);
            fill_rect(px + 5, py + 26, 24, 4, 0x60A5FA);
        } else if (i == 9) { /* Display */
            fill_rect(px + 4, py + 4, 32, 20, 0x0F1B2E);
            draw_rect(px + 4, py + 4, 32, 20, 0xC084FC);
            fill_rect(px + 5, py + 7, 24, 3, 0xF87171);
            fill_rect(px + 5, py + 12, 24, 3, 0x34D399);
            fill_rect(px + 8, py + 17, 4, 4, 0x60A5FA);
            fill_rect(px + 14, py + 17, 4, 4, 0x60A5FA);
            fill_rect(px + 20, py + 17, 4, 4, 0x60A5FA);
        } else if (i == 10) { /* Settings */
            fill_rect(px + 5, py + 5, 30, 30, 0x1E3A8A);
            draw_rect(px + 5, py + 5, 30, 30, 0x93C5FD);
            fill_rect(px + 7, py + 9, 4, 10, 0x93C5FD); fill_rect(px + 31, py + 9, 4, 10, 0x93C5FD);
            fill_rect(px + 9, py + 7, 10, 4, 0x93C5FD); fill_rect(px + 9, py + 19, 10, 4, 0x93C5FD);
            fill_rect(px + 9, py + 13, 16, 4, 0x93C5FD);
            fill_rect(px + 18, py + 16, 6, 6, 0x60A5FA);
        } else if (i == 11) { /* Help */
            fill_rect(px + 6, py + 6, 28, 28, 0x1E3A8A);
            draw_rect(px + 6, py + 6, 28, 28, 0x93C5FD);
            draw_text_t(px + 14, py + 16, "?", 0xFFFFFF, 2);
        } else if (i == 12) { /* Welcome */
            fill_rect(px + 3, py + 3, 34, 34, 0x0F1B2E);
            draw_rect(px + 3, py + 3, 34, 34, 0x93C5FD);
            draw_text_t(px + 8, py + 10, "NW", 0x93C5FD, 2);
            draw_text_t(px + 8, py + 24, "OS", 0x93C5FD, 1);
        } else if (i == 13) { /* Browser */
            fill_rect(px + 3, py + 3, 34, 34, 0x0F172A);
            draw_rect(px + 3, py + 3, 34, 34, 0x60A5FA);
            fill_rect(px + 5, py + 5, 30, 6, 0x1E3A8A);
            draw_text_t(px + 7, py + 6, "http", 0x93C5FD, 1);
            fill_rect(px + 6, py + 14, 28, 18, 0x111827);
            draw_rect(px + 6, py + 14, 28, 18, 0x38BDF8);
            draw_text_t(px + 10, py + 18, "WWW", 0xD7E0EE, 1);
        }
        draw_icon_label_crisp(tx, ty, ICON_LABELS[i]);
    }
}

void desktop_draw_wallpaper(void) {
    int y;
    uint32_t r0, g0, b0, r1, g1, b1;
    uint32_t d = (uint32_t)(g_fb_h - 1);
    uint8_t *row = bb_ptr();
    if (g_theme == 2) { r0 = 0x02; g0 = 0x08; b0 = 0x04; r1 = 0x00; g1 = 0x22; b1 = 0x10; }
    else if (g_theme == 1) { r0 = 0x2A; g0 = 0x6A; b0 = 0x3A; r1 = 0x6F; g1 = 0xB8; b1 = 0x5A; }
    else { r0 = 0x0B; g0 = 0x1B; b0 = 0x36; r1 = 0x13; g1 = 0x45; b1 = 0x66; }
    if (d == 0) d = 1;
    for (y = 0; y < g_fb_h; y++) {
        uint32_t r = r0 + (r1 - r0) * (uint32_t)y / d;
        uint32_t g = g0 + (g1 - g0) * (uint32_t)y / d;
        uint32_t b = b0 + (b1 - b0) * (uint32_t)y / d;
        fill_row(row, g_fb_w, (r << 16) | (g << 8) | b);
        row += (uint32_t)g_fb_w * 3u;
    }
    {
        uint32_t wc = (g_theme==2)?0x0A5A2A:((g_theme==1)?0x2E6B3A:0x2E6B93);
        draw_text_t(g_sw - 12 - 12 * 8, g_sh - 36 - 22, "NWdisketteOS", wc, 1);
        draw_text_t(g_sw - 12 - 4 * 8, g_sh - 36 - 34, "v1.9", wc, 1);
    }
}

#define CTX_N 6
static const char *const CTX_LBL[CTX_N] = { "Terminal", "Floppy A:", "Display Settings", "Screensaver", "Reboot", "Shut Down" };
int ctx_menu_h(void) { return 8 + 4*24 + 8 + 2*24 + 8; }
int ctx_item_at(int mx, int my) {
    int x=g_ctx_x, y=g_ctx_y, w=180, h=ctx_menu_h(), iy=y+8, i;
    if (!g_ctx_open) return -1;
    if (!point_in_rect(mx,my,x,y,w,h)) return -1;
    for (i=0;i<4;i++){ if (point_in_rect(mx,my,x+4,iy,w-8,24)) return i; iy+=24; }
    iy+=8;
    for (i=4;i<6;i++){ if (point_in_rect(mx,my,x+4,iy,w-8,24)) return i; iy+=24; }
    return -2;
}

void desktop_draw_ctx_menu(void) {
    int x,y,w,h,iy,i;
    if (!g_ctx_open) return;
    x=g_ctx_x; y=g_ctx_y; w=180; h=ctx_menu_h(); iy=y+8;
    fill_rect(x+3,y+3,w,h,0x08101A);
    fill_rect(x,y,w,h,0xF3F5F9);
    draw_rect(x,y,w,h,0x334155);
    draw_bevel_edge(x+1,y+1,w-2,h-2,0xFFFFFF,0x8A95A8);
    for(i=0;i<4;i++){
        int hov=(g_ctx_hover==i);
        if(hov){ fill_rect(x+4,iy,w-8,24,0x2E62B8); }
        draw_text_t(x+12,iy+8,CTX_LBL[i],hov?0xFFFFFF:0x111827,1);
        iy+=24;
    }
    fill_rect(x+8,iy+3,w-16,1,0xA8B4C6); fill_rect(x+8,iy+4,w-16,1,0xFFFFFF); iy+=8;
    for(i=4;i<6;i++){
        int hov=(g_ctx_hover==i);
        if(hov){ fill_rect(x+4,iy,w-8,24,(i==5)?0xC84A3A:0x2E62B8); }
        draw_text_t(x+12,iy+8,CTX_LBL[i],hov?0xFFFFFF:((i==5)?0x7A1F2E:0x111827),1);
        iy+=24;
    }
}

void desktop_draw_scene(void) {
    int i;
    desktop_draw_wallpaper();
    desktop_draw_icons();
    for (i = 0; i < g_win_count; i++) {
        if (!g_windows[i].used || g_windows[i].minimized) continue;
        draw_window_frame(&g_windows[i], i);
        draw_window_contents(&g_windows[i]);
    }
    desktop_draw_taskbar();
    if (g_start_open) desktop_draw_start_menu();
    desktop_draw_ctx_menu();
}
