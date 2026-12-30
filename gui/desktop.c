#include "desktop.h"
#include "nw_irq.h"

#define ICON_COLS 3
#define ICON_PIC_W 40
#define ICON_PIC_H 40
#define ICON_TXT_Y_OFFSET 46
#define ICON_XMARGIN 20
#define ICON_YMARGIN 18

static const char *const ICON_LABELS[ICON_COUNT] = { "Floppy A:", "Terminal", "Notepad", "Paint", "Calc", "Mines", "HexView", "Devices", "Monitor", "Display", "Settings", "Help", "Welcome", "Browser", "NWFS" };
static const int ICON_APP[ICON_COUNT] = { APP_FILES, APP_TERMINAL, APP_NOTEPAD, APP_PAINT, APP_CALC, APP_MINES, APP_HEXVIEW, APP_DEVICES, APP_MONITOR, APP_DISPLAY, APP_SETTINGS, APP_HELP, APP_WELCOME, APP_BROWSER, APP_NWFS };

static void icon_rect(int i, int *x, int *y) {
    int col = i / 6;
    int row = i % 6;
    *x = ICON_XMARGIN + col * 96;
    *y = ICON_YMARGIN + row * 86;
}

void desktop_invalidate_icon(int idx) {
    int x, y;
    if (idx < 0 || idx >= ICON_COUNT) return;
    icon_rect(idx, &x, &y);
    dirty_add_logical(x - 1, y - 1, ICON_W + 2, ICON_H + 2);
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
    const WmThemePalette *t = wm_theme();
    int lx = tx + (ICON_W - k_strlen(label) * 8) / 2;
    int ly = ty + ICON_TXT_Y_OFFSET;
    /* subtle outline for readability */
    draw_text_t(lx - 1, ly, label, t->icon_outline, 1);
    draw_text_t(lx + 1, ly, label, t->icon_outline, 1);
    draw_text_t(lx, ly - 1, label, t->icon_outline, 1);
    draw_text_t(lx, ly + 1, label, t->icon_outline, 1);
    draw_text_t(lx + 1, ly + 1, label, t->icon_outline, 1);
    draw_text_t(lx, ly, label, t->icon_text, 1);
}

void desktop_draw_icons(void) {
    const WmThemePalette *t = wm_theme();
    int i;
    for (i = 0; i < ICON_COUNT; i++) {
        int tx, ty, px, py;
        icon_rect(i, &tx, &ty);
        if (tx + ICON_W > g_sw) continue;
        if (clip_active() && !clip_intersects_logical(tx, ty, ICON_W, ICON_H)) continue;
        fill_rect(tx, ty, ICON_W, ICON_H, t->icon_bg);
        draw_rect(tx, ty, ICON_W, ICON_H, t->icon_border);
        fill_rect(tx + 1, ty + 1, ICON_W - 2, 1, t->icon_hi);
        fill_rect(tx + 1, ty + 1, 1, ICON_H - 2, t->icon_hi);
        fill_rect(tx + 1, ty + ICON_H - 2, ICON_W - 2, 1, t->icon_lo);
        fill_rect(tx + ICON_W - 2, ty + 1, 1, ICON_H - 2, t->icon_lo);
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
        } else if (i == 14) { /* NWFS Explorer */
            fill_rect(px + 4, py + 4, 15, 7, 0x2563EB);
            fill_rect(px + 4, py + 9, 32, 27, 0x1D4ED8);
            draw_rect(px + 4, py + 4, 15, 7, 0x93C5FD);
            draw_rect(px + 4, py + 9, 32, 27, 0x93C5FD);
            fill_rect(px + 9, py + 16, 22, 2, 0xBFDBFE);
            fill_rect(px + 9, py + 22, 22, 2, 0xBFDBFE);
            fill_rect(px + 9, py + 28, 14, 2, 0xBFDBFE);
            fill_rect(px + 27, py + 14, 3, 11, 0x34D399);
        }
        draw_icon_label_crisp(tx, ty, ICON_LABELS[i]);
    }
}

static void wallpaper_draw_tree(int cx, int base_y, int s)
{
    const WmThemePalette *t = wm_theme();
    int i, r;
    uint32_t greens[2] = { t->wall_tree_a, t->wall_tree_b };
    fill_rect(cx - 3 * s, base_y - 7 * s, 6 * s, 9 * s, 0x7A4A1Eu);
    for (i = 0; i < 3; i++) {
        int h = 18 * s;
        int bottom = base_y - (7 + i * 12) * s;
        int top = bottom - h;
        int half = (20 - i * 5) * s;
        for (r = 0; r < h; r++) {
            int w = (half * r) / (h > 1 ? h - 1 : 1);
            fill_rect(cx - w, top + r, w * 2 + 1, 1, greens[(r + i) & 1]);
        }
    }
    fill_rect(cx - 11 * s, base_y - 16 * s, 2 * s, 2 * s, 0xEF4444u);
    fill_rect(cx + 8 * s,  base_y - 18 * s, 2 * s, 2 * s, 0xFACC15u);
    fill_rect(cx - 2 * s,  base_y - 28 * s, 2 * s, 2 * s, 0x60A5FAu);
    fill_rect(cx - 14 * s, base_y - 26 * s, 2 * s, 2 * s, 0xF472B6u);
    fill_rect(cx - 6 * s,  base_y - 39 * s, 2 * s, 2 * s, 0xFACC15u);
    fill_rect(cx - 3 * s, base_y - 49 * s, 6 * s, 3 * s, 0xFFD166u);
    fill_rect(cx - 2 * s, base_y - 52 * s, 4 * s, 9 * s, 0xFFE38Au);
}

void desktop_draw_wallpaper(void) {
    const WmThemePalette *t = wm_theme();
    int y;
    uint32_t top, bot;
    uint32_t r0, g0, b0, r1, g1, b1;
    uint32_t d = (uint32_t)(g_fb_h - 1);
    wm_desktop_gradient(&top, &bot);
    r0 = (top >> 16) & 0xFFu; g0 = (top >> 8) & 0xFFu; b0 = top & 0xFFu;
    r1 = (bot >> 16) & 0xFFu; g1 = (bot >> 8) & 0xFFu; b1 = bot & 0xFFu;
    if (d == 0) d = 1;
    for (y = 0; y < g_fb_h; y++) {
        uint32_t r = r0 + (r1 - r0) * (uint32_t)y / d;
        uint32_t g = g0 + (g1 - g0) * (uint32_t)y / d;
        uint32_t b = b0 + (b1 - b0) * (uint32_t)y / d;
        if (!clip_active() || clip_intersects_px(0, y, g_fb_w, 1))
            fill_rect_px(0, y, g_fb_w, 1, (r << 16) | (g << 8) | b);
    }

    /* New Year wallpaper: string of lights, snow hills and a tree (snow is animated separately) */
    {
        int sw = g_sw > 0 ? g_sw : 800;
        int sh = g_sh > 0 ? g_sh : 600;
        int task_top = sh - 36;
        int i;
        uint32_t hill_c = t->wall_hill;
        uint32_t hill_hi = t->wall_hill_hi;

        /* garland wire + coloured bulbs along the top edge */
        fill_rect(0, 7, sw, 1, t->wall_wire);
        for (i = 10; i < sw - 10; i += 26) {
            uint32_t lc = ((i / 26) % 5 == 0) ? 0xFF4D6Du :
                          ((i / 26) % 5 == 1) ? 0xFFD166u :
                          ((i / 26) % 5 == 2) ? 0x4ADE80u :
                          ((i / 26) % 5 == 3) ? 0x60A5FAu : 0xF472B6u;
            fill_rect(i, 6, 5, 6, lc);
            fill_rect(i + 1, 7, 2, 2, 0xFFFFFFu);
        }

        /* snow hills just above the taskbar */
        if (task_top > 30) {
            fill_rect(0, task_top - 18, sw, 18, hill_c);
            fill_rect(0, task_top - 18, sw, 2, hill_hi);
            fill_rect(30, task_top - 30, sw / 4, 14, hill_c);
            fill_rect(sw - 30 - sw / 4, task_top - 26, sw / 4, 10, hill_c);
        }

        /* pixel Christmas tree on the right side */
        if (sw >= 560 && task_top > 200) {
            wallpaper_draw_tree(sw - 140, task_top - 22, 2);
        }

        /* greeting in the top-right corner */
        {
            const char *greet = "Happy New Year 2027!";
            int gx = sw - 12 - k_strlen(greet) * 8;
            draw_text_t(gx, 14, greet, t->wall_greet, 1);
            draw_text_t(gx + 32, 30, "NWdisketteOS v1.0", t->wall_subgreet, 1);
        }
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
    const WmThemePalette *t = wm_theme();
    int x,y,w,h,iy,i;
    if (!g_ctx_open) return;
    x=g_ctx_x; y=g_ctx_y; w=180; h=ctx_menu_h(); iy=y+8;
    fill_rect(x+3,y+3,w,h,t->shadow1);
    fill_rect(x,y,w,h,t->ctx_bg);
    draw_rect(x,y,w,h,t->ctx_border);
    draw_bevel_edge(x+1,y+1,w-2,h-2,t->ctx_hi,t->ctx_lo);
    for(i=0;i<4;i++){
        int hov=(g_ctx_hover==i);
        if(hov){ fill_rect(x+4,iy,w-8,24,t->ctx_sel); }
        draw_text_t(x+12,iy+8,CTX_LBL[i],hov?t->ctx_sel_text:t->ctx_text,1);
        iy+=24;
    }
    fill_rect(x+8,iy+3,w-16,1,t->content_line); fill_rect(x+8,iy+4,w-16,1,t->ctx_hi); iy+=8;
    for(i=4;i<6;i++){
        int hov=(g_ctx_hover==i);
        if(hov){ fill_rect(x+4,iy,w-8,24,(i==5)?t->ctx_danger:t->ctx_sel); }
        draw_text_t(x+12,iy+8,CTX_LBL[i],hov?t->ctx_sel_text:((i==5)?t->ctx_danger:t->ctx_text),1);
        iy+=24;
    }
}

/* ---- Animated desktop snow (sprite overlay on the backbuffer) ---- */
#define DSNOW_N 64
#define DSNOW_TOP 14
#define DSNOW_MAX_PX 6 /* 2 logical px at max UI scale 3 */
static uint16_t dsnow_x[DSNOW_N];
static uint16_t dsnow_yfp[DSNOW_N]; /* fixed point y*8 */
static uint8_t dsnow_speed[DSNOW_N]; /* 1/8 px per tick */
static uint8_t dsnow_phase[DSNOW_N];
static uint32_t dsnow_rng = 0x4E574F53u;
static uint8_t dsnow_inited = 0;
static uint32_t dsnow_frame = 0;
static int dsnow_w = 0, dsnow_h = 0;
/* Saved background under each drawn flake so animation does not redraw the scene. */
static uint8_t dsnow_bg[DSNOW_N][DSNOW_MAX_PX * DSNOW_MAX_PX * 3];
static uint8_t dsnow_drawn[DSNOW_N];
static uint8_t dsnow_rw[DSNOW_N], dsnow_rh[DSNOW_N];
static uint16_t dsnow_px[DSNOW_N], dsnow_py[DSNOW_N];

static uint32_t dsnow_rand(void) {
    dsnow_rng = dsnow_rng * 1664525u + 1013904223u;
    return dsnow_rng;
}

static int dsnow_bottom(int h) {
    int b = h - 36 - 18; /* just above the snow hills / taskbar */
    return b > DSNOW_TOP + 16 ? b : h - 40;
}

static void dsnow_reset_flake(int i, int sw, int h, int random_y) {
    int top = DSNOW_TOP, bottom = dsnow_bottom(h);
    int span = sw > 8 ? sw - 6 : 4;
    dsnow_x[i] = (uint16_t)(2 + (int)(dsnow_rand() % (uint32_t)span));
    if (random_y) {
        int yrange = bottom - top - 2;
        dsnow_yfp[i] = (uint16_t)((top + (int)(dsnow_rand() % (uint32_t)(yrange > 1 ? yrange : 1))) * 8);
    } else {
        dsnow_yfp[i] = (uint16_t)(top * 8);
    }
    dsnow_speed[i] = (uint8_t)(10 + (dsnow_rand() % 13)); /* 10..22 => 1.25..2.75 px/tick */
    dsnow_phase[i] = (uint8_t)(dsnow_rand() & 63u);
}

static void desktop_snow_init(int sw, int h) {
    int i;
    dsnow_rng = 0x4E574F53u ^ (uint32_t)sw ^ ((uint32_t)h << 8);
    for (i = 0; i < DSNOW_N; i++) {
        dsnow_reset_flake(i, sw, h, 1);
        dsnow_drawn[i] = 0;
    }
    dsnow_frame = 0;
    dsnow_w = sw; dsnow_h = h;
    dsnow_inited = 1;
}

static void dsnow_ensure_init(int sw, int h) {
    if (!dsnow_inited || dsnow_w != sw || dsnow_h != h) desktop_snow_init(sw, h);
}

void desktop_snow_tick(void) {
    int sw = g_sw > 0 ? g_sw : 800;
    int h = g_sh > 0 ? g_sh : 600;
    int i, bottom;
    dsnow_ensure_init(sw, h);
    bottom = dsnow_bottom(h);
    dsnow_frame++;
    for (i = 0; i < DSNOW_N; i++) {
        int y;
        dsnow_yfp[i] = (uint16_t)(dsnow_yfp[i] + dsnow_speed[i]);
        y = (int)(dsnow_yfp[i] >> 3);
        if (y >= bottom) dsnow_reset_flake(i, sw, h, 0);
    }
}

/* Foreground regions that snow must not paint over. */
static int dsnow_blocked(int x, int y, int sw, int h) {
    int task_top = h - 36;
    int i;
    if (y < DSNOW_TOP || y >= dsnow_bottom(h)) return 1;
    /* garland and greeting along the top edge */
    if (y < 48 && x >= sw - 196) return 1;
    /* Christmas tree in the lower-right corner */
    if (sw >= 560 && task_top > 200) {
        int cx = sw - 140;
        int base = task_top - 22;
        if (x + 2 > cx - 44 && x < cx + 44 && y + 2 > base - 108 && y < base + 8) return 1;
    }
    /* desktop icons (and their labels) */
    for (i = 0; i < ICON_COUNT; i++) {
        int ix, iy;
        icon_rect(i, &ix, &iy);
        if (ix + ICON_W > sw) continue;
        if (x + 2 > ix && x < ix + ICON_W && y + 2 > iy && y < iy + ICON_H) return 1;
    }
    /* open windows (including their drop shadows) */
    for (i = 0; i < g_win_count; i++) {
        Window *w = &g_windows[i];
        if (!w->used || w->minimized) continue;
        if (x + 2 > w->x - 4 && x < w->x + w->w + 4 &&
            y + 2 > w->y - 4 && y < w->y + w->h + 4) return 1;
    }
    /* start and context menus */
    if (g_start_open) {
        int sx = start_menu_x(), sy = start_menu_y();
        int sww = start_menu_w(), shh = start_menu_h();
        if (x + 2 > sx && x < sx + sww && y + 2 > sy && y < sy + shh) return 1;
    }
    if (g_ctx_open) {
        if (x + 2 > g_ctx_x && x < g_ctx_x + 180 &&
            y + 2 > g_ctx_y && y < g_ctx_y + ctx_menu_h()) return 1;
    }
    return 0;
}

static void dsnow_save_rect(int i, int x, int y) {
    int s = g_scale > 0 ? g_scale : 1;
    int px = x * s, py = y * s;
    int w = 2 * s, h = 2 * s;
    int row;
    uint8_t *bb = bb_ptr();
    if (px < 0) { w += px; px = 0; }
    if (py < 0) { h += py; py = 0; }
    if (px + w > g_fb_w) w = g_fb_w - px;
    if (py + h > g_fb_h) h = g_fb_h - py;
    if (w <= 0 || h <= 0 || w > DSNOW_MAX_PX || h > DSNOW_MAX_PX) return;
    dsnow_px[i] = (uint16_t)px;
    dsnow_py[i] = (uint16_t)py;
    dsnow_rw[i] = (uint8_t)w;
    dsnow_rh[i] = (uint8_t)h;
    for (row = 0; row < h; row++) {
        const uint8_t *src = bb + ((uint32_t)(py + row) * (uint32_t)g_fb_w + (uint32_t)px) * 3u;
        uint8_t *dst = &dsnow_bg[i][(uint32_t)row * (uint32_t)DSNOW_MAX_PX * 3u];
        int k;
        for (k = 0; k < w * 3; k++) dst[k] = src[k];
    }
    dsnow_drawn[i] = 1;
}

static void dsnow_restore_one(int i) {
    int row;
    uint8_t *bb;
    if (!dsnow_drawn[i]) return;
    bb = bb_ptr();
    for (row = 0; row < dsnow_rh[i]; row++) {
        uint8_t *dst = bb + ((uint32_t)(dsnow_py[i] + row) * (uint32_t)g_fb_w + (uint32_t)dsnow_px[i]) * 3u;
        const uint8_t *src = &dsnow_bg[i][(uint32_t)row * (uint32_t)DSNOW_MAX_PX * 3u];
        int k;
        for (k = 0; k < dsnow_rw[i] * 3; k++) dst[k] = src[k];
    }
    dsnow_drawn[i] = 0;
}

static void dsnow_draw_one(int i, int sw, int h) {
    int y = (int)(dsnow_yfp[i] >> 3);
    int x = (int)dsnow_x[i];
    int ph, sway;
    uint32_t c;
    if (y < DSNOW_TOP || y >= dsnow_bottom(h)) return;
    /* gentle left/right sway (triangle wave, +-3 px) */
    ph = (int)((dsnow_frame + (uint32_t)dsnow_phase[i] * 3u) & 63u);
    sway = (ph < 32) ? ((ph * 6) / 32 - 3) : (((64 - ph) * 6) / 32 - 3);
    x += sway;
    if (x < 1 || x >= sw - 2) return;
    if (dsnow_blocked(x, y, sw, h)) return;
    if (clip_active() && !clip_intersects_logical(x, y, 2, 2)) return;
    dsnow_save_rect(i, x, y);
    if (!dsnow_drawn[i]) return;
    {
        const WmThemePalette *t = wm_theme();
        c = (i % 3 == 0) ? t->wall_snow1 : ((i % 3 == 1) ? t->wall_snow2 : t->wall_snow3);
        fill_rect(x, y, 2, 2, c);
        if (dsnow_speed[i] > 16) fill_rect(x + 1, y, 1, 1, t->wall_snow1);
    }
}

static void dsnow_render_all(void) {
    int sw = g_sw > 0 ? g_sw : 800;
    int h = g_sh > 0 ? g_sh : 600;
    int i;
    for (i = 0; i < DSNOW_N; i++) dsnow_draw_one(i, sw, h);
}

/* Expand the dirty region to cover whole snow flakes that intersect it, so a
 * partial scene redraw never clips a 2x2 flake in half. */
void desktop_snow_prepare_scene(void) {
    int sw = g_sw > 0 ? g_sw : 800;
    int h = g_sh > 0 ? g_sh : 600;
    int i, changed;
    dsnow_ensure_init(sw, h);
    do {
        changed = 0;
        for (i = 0; i < DSNOW_N; i++) {
            if (!dsnow_drawn[i]) continue;
            if (dirty_intersects_px(dsnow_px[i], dsnow_py[i], dsnow_rw[i], dsnow_rh[i])) {
                int x = dsnow_px[i], y = dsnow_py[i];
                int w = dsnow_rw[i], hh = dsnow_rh[i];
                dsnow_drawn[i] = 0;
                dirty_add_px(x, y, w, hh);
                changed = 1;
            }
        }
    } while (changed);
}

/* Called after a full scene redraw: old saved pixels are already overwritten. */
void desktop_snow_draw_all(void) {
    int sw = g_sw > 0 ? g_sw : 800;
    int h = g_sh > 0 ? g_sh : 600;
    int i;
    dsnow_ensure_init(sw, h);
    if (clip_active()) {
        /* Only flakes intersecting the dirty region were erased by the redraw. */
        for (i = 0; i < DSNOW_N; i++) {
            if (dsnow_drawn[i] &&
                clip_intersects_px(dsnow_px[i], dsnow_py[i], dsnow_rw[i], dsnow_rh[i]))
                dsnow_drawn[i] = 0;
        }
    } else {
        for (i = 0; i < DSNOW_N; i++) dsnow_drawn[i] = 0;
    }
    dsnow_render_all();
}

/* Animated frame: restore old flakes, draw at new positions, blit dirty rects. */
void desktop_snow_redraw(void) {
    int sw = g_sw > 0 ? g_sw : 800;
    int h = g_sh > 0 ? g_sh : 600;
    int i;
    uint8_t old_drawn[DSNOW_N];
    uint8_t old_w[DSNOW_N], old_h[DSNOW_N];
    uint16_t old_x[DSNOW_N], old_y[DSNOW_N];
    dsnow_ensure_init(sw, h);
    for (i = 0; i < DSNOW_N; i++) {
        old_drawn[i] = dsnow_drawn[i];
        old_x[i] = dsnow_px[i]; old_y[i] = dsnow_py[i];
        old_w[i] = dsnow_rw[i]; old_h[i] = dsnow_rh[i];
    }
    for (i = DSNOW_N - 1; i >= 0; i--) dsnow_restore_one(i);
    dsnow_render_all();
    for (i = 0; i < DSNOW_N; i++) {
        int x0, y0, x1, y1, have = 0;
        if (old_drawn[i]) {
            x0 = old_x[i]; y0 = old_y[i];
            x1 = x0 + old_w[i]; y1 = y0 + old_h[i];
            have = 1;
        }
        if (dsnow_drawn[i]) {
            int nx0 = dsnow_px[i], ny0 = dsnow_py[i];
            int nx1 = nx0 + dsnow_rw[i], ny1 = ny0 + dsnow_rh[i];
            if (!have) { x0 = nx0; y0 = ny0; x1 = nx1; y1 = ny1; have = 1; }
            else {
                if (nx0 < x0) x0 = nx0;
                if (ny0 < y0) y0 = ny0;
                if (nx1 > x1) x1 = nx1;
                if (ny1 > y1) y1 = ny1;
            }
        }
        if (have) blit_rect_fb(x0, y0, x1 - x0, y1 - y0);
    }
}

void desktop_draw_scene(void) {
    int i;
    desktop_draw_wallpaper();
    desktop_draw_icons();
    for (i = 0; i < g_win_count; i++) {
        Window *w = &g_windows[i];
        if (!w->used || w->minimized) continue;
        if (clip_active() && !clip_intersects_logical(w->x, w->y, w->w + 5, w->h + 5))
            continue;
        draw_window_frame(w, i);
        draw_window_contents(w);
    }
    if (!clip_active() || clip_intersects_logical(0, g_sh - 36, g_sw, 36))
        desktop_draw_taskbar();
    if (g_start_open &&
        (!clip_active() || clip_intersects_logical(start_menu_x(), start_menu_y(),
                                                    start_menu_w() + 5, start_menu_h() + 5)))
        desktop_draw_start_menu();
    if (g_ctx_open &&
        (!clip_active() || clip_intersects_logical(g_ctx_x, g_ctx_y, 185, ctx_menu_h() + 5)))
        desktop_draw_ctx_menu();
    /* Animated snow overlay goes last, clipped around icons/windows/menus. */
    desktop_snow_draw_all();
}
