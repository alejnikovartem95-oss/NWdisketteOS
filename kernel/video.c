#include <stdint.h>
#include "nw_video.h"
#include "nw_input.h"
#include "nw_io.h"
#include "font.h"

int g_fb_w = 800, g_fb_h = 600;
int g_scale = 1, g_sw = 800, g_sh = 600;
int g_native_w = 800, g_native_h = 600;
uint8_t g_video_flags = 0;

static uint32_t g_fb_addr = 0;
uint16_t g_fb_pitch = 0;
uint8_t  g_fb_bpp_bytes = 3;

typedef uint32_t u32u __attribute__((aligned(1)));

uint8_t *bb_ptr(void) { return (uint8_t *)(uintptr_t)BB_ADDR; }

/* -------------------------------------------------------------------------- */
/* Dirty rectangles and render clipping                                       */
/* -------------------------------------------------------------------------- */

#define DIRTY_MAX 16

typedef struct {
    int x, y, w, h;
} DirtyRect;

static DirtyRect g_dirty_rects[DIRTY_MAX];
static int g_dirty_count = 0;
static int g_dirty_full = 0;
static DirtyRect g_clip_rects[DIRTY_MAX];
static int g_clip_count = 0;
static int g_clip_on = 0;

static int rect_intersects(int ax, int ay, int aw, int ah,
                           int bx, int by, int bw, int bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static int rect_touch(int ax, int ay, int aw, int ah,
                      int bx, int by, int bw, int bh) {
    return ax <= bx + bw && bx <= ax + aw &&
           ay <= by + bh && by <= ay + ah;
}

void dirty_clear(void) {
    g_dirty_count = 0;
    g_dirty_full = 0;
    g_clip_count = 0;
    g_clip_on = 0;
}

void dirty_add_px(int x, int y, int w, int h) {
    int x2, y2, i;
    DirtyRect r;
    if (w <= 0 || h <= 0) return;
    if (g_dirty_full) return;
    x2 = x + w;
    y2 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 > g_fb_w) x2 = g_fb_w;
    if (y2 > g_fb_h) y2 = g_fb_h;
    if (x >= x2 || y >= y2) return;
    r.x = x; r.y = y; r.w = x2 - x; r.h = y2 - y;
    /* Nearly full-screen changes are cheaper as a full frame redraw. */
    if ((int64_t)r.w * r.h >= (int64_t)g_fb_w * g_fb_h * 3 / 4) {
        g_dirty_full = 1;
        g_dirty_count = 0;
        return;
    }
    /* Merge touching/overlapping rects into their bounding box. */
    for (i = 0; i < g_dirty_count; ) {
        DirtyRect *d = &g_dirty_rects[i];
        if (rect_touch(d->x, d->y, d->w, d->h, r.x, r.y, r.w, r.h)) {
            int nx0 = d->x < r.x ? d->x : r.x;
            int ny0 = d->y < r.y ? d->y : r.y;
            int nx1 = d->x + d->w > r.x + r.w ? d->x + d->w : r.x + r.w;
            int ny1 = d->y + d->h > r.y + r.h ? d->y + d->h : r.y + r.h;
            r.x = nx0; r.y = ny0; r.w = nx1 - nx0; r.h = ny1 - ny0;
            g_dirty_rects[i] = g_dirty_rects[--g_dirty_count];
            i = 0;
            continue;
        }
        i++;
    }
    if (g_dirty_count >= DIRTY_MAX) {
        g_dirty_full = 1;
        g_dirty_count = 0;
        return;
    }
    g_dirty_rects[g_dirty_count++] = r;
}

void dirty_add_logical(int x, int y, int w, int h) {
    int s = g_scale > 0 ? g_scale : 1;
    dirty_add_px(x * s, y * s, w * s, h * s);
}

void dirty_add_full(void) {
    g_dirty_full = 1;
    g_dirty_count = 0;
}

int dirty_is_empty(void) {
    return !g_dirty_full && g_dirty_count == 0;
}

int dirty_is_full(void) {
    return g_dirty_full;
}

int dirty_intersects_px(int x, int y, int w, int h) {
    int i;
    if (g_dirty_full) return 1;
    for (i = 0; i < g_dirty_count; i++) {
        DirtyRect *r = &g_dirty_rects[i];
        if (rect_intersects(x, y, w, h, r->x, r->y, r->w, r->h))
            return 1;
    }
    return 0;
}

void dirty_begin_clip(void) {
    int i;
    if (g_dirty_full) {
        g_clip_count = 0;
        g_clip_on = 0;
        return;
    }
    g_clip_count = g_dirty_count;
    for (i = 0; i < g_clip_count; i++)
        g_clip_rects[i] = g_dirty_rects[i];
    g_clip_on = 1;
}

void dirty_end_clip(void) {
    g_clip_on = 0;
    g_clip_count = 0;
}

int clip_active(void) {
    return g_clip_on;
}

int clip_rect_count(void) {
    return g_clip_on ? g_clip_count : 0;
}

void clip_rect_get(int i, int *x, int *y, int *w, int *h) {
    if (i < 0 || i >= g_clip_count) {
        *x = *y = *w = *h = 0;
        return;
    }
    *x = g_clip_rects[i].x;
    *y = g_clip_rects[i].y;
    *w = g_clip_rects[i].w;
    *h = g_clip_rects[i].h;
}

int clip_intersects_px(int x, int y, int w, int h) {
    int i;
    if (!g_clip_on) return 1;
    for (i = 0; i < g_clip_count; i++) {
        DirtyRect *r = &g_clip_rects[i];
        if (rect_intersects(x, y, w, h, r->x, r->y, r->w, r->h))
            return 1;
    }
    return 0;
}

int clip_intersects_logical(int x, int y, int w, int h) {
    int s = g_scale > 0 ? g_scale : 1;
    return clip_intersects_px(x * s, y * s, w * s, h * s);
}

int clip_contains_px(int x, int y) {
    int i;
    if (!g_clip_on) return 1;
    for (i = 0; i < g_clip_count; i++) {
        DirtyRect *r = &g_clip_rects[i];
        if (x >= r->x && x < r->x + r->w &&
            y >= r->y && y < r->y + r->h)
            return 1;
    }
    return 0;
}

static void ui_recalc_geometry(void) {
    int s, sx, sy;
    if (g_fb_w < 1) g_fb_w = 800;
    if (g_fb_h < 1) g_fb_h = 600;
    /* 100% UI at 1080p, 200% at 4K. Keeps text crisp and never "zoomed". */
    sx = g_fb_w / 1920;
    sy = g_fb_h / 1080;
    s = sx < sy ? sx : sy;
    if (s < 1) s = 1;
    if (s > 3) s = 3;
    g_scale = s;
    g_sw = (g_fb_w + s - 1) / s;
    g_sh = (g_fb_h + s - 1) / s;
}

/* -------------------------------------------------------------------------- */
/* Framebuffer blits                                                          */
/* -------------------------------------------------------------------------- */

static void fast_copy_dwords(void *dst, const void *src, uint32_t dwords) {
    __asm__ __volatile__("cld; rep movsl" : "+D"(dst), "+S"(src), "+c"(dwords) : : "memory");
}
static void fast_copy_bytes(void *dst, const void *src, uint32_t bytes) {
    uint32_t d = bytes >> 2, r = bytes & 3u;
    fast_copy_dwords(dst, src, d);
    if (r) {
        uint8_t *dd = (uint8_t *)dst + (d << 2);
        const uint8_t *ss = (const uint8_t *)src + (d << 2);
        while (r--) *dd++ = *ss++;
    }
}

/* Copy a rectangle from the 24bpp backbuffer to the VESA framebuffer. */
void blit_rect_fb(int x, int y, int w, int h) {
    int x2 = x + w, y2 = y + h, row, yy;
    const uint8_t *bb = bb_ptr();
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 > (int)g_fb_w) x2 = g_fb_w;
    if (y2 > (int)g_fb_h) y2 = g_fb_h;
    if (x >= x2 || y >= y2) return;
    w = x2 - x; h = y2 - y;
    if (g_fb_bpp_bytes == 3) {
        for (row = 0; row < h; row++) {
            yy = y + row;
            fast_copy_bytes((uint8_t *)(uintptr_t)g_fb_addr + (uint32_t)yy * g_fb_pitch + (uint32_t)x * 3u,
                            bb + ((uint32_t)yy * g_fb_w + (uint32_t)x) * 3u,
                            (uint32_t)w * 3u);
        }
    } else {
        for (row = 0; row < h; row++) {
            const uint8_t *s = bb + ((uint32_t)(y + row) * g_fb_w + (uint32_t)x) * 3u;
            uint32_t *d = (uint32_t *)((uint8_t *)(uintptr_t)g_fb_addr + (uint32_t)(y + row) * g_fb_pitch) + x;
            int n = w;
            while (n >= 4) {
                uint32_t a0 = *(const u32u *)(s + 0);
                uint32_t a1 = *(const u32u *)(s + 4);
                uint32_t a2 = *(const u32u *)(s + 8);
                d[0] = a0 & 0x00FFFFFFu;
                d[1] = (a0 >> 24) | ((a1 & 0x0000FFFFu) << 8);
                d[2] = ((a1 >> 16) & 0xFFFFu) | ((a2 & 0xFFu) << 16);
                d[3] = (a2 >> 8) & 0x00FFFFFFu;
                s += 12; d += 4; n -= 4;
            }
            while (n-- > 0) {
                *d++ = (uint32_t)s[0] | ((uint32_t)s[1] << 8) | ((uint32_t)s[2] << 16);
                s += 3;
            }
        }
    }
}

void swap_buffers(void) {
    uint32_t row_bytes = (uint32_t)g_fb_w * 3u;
    if (g_fb_bpp_bytes == 3 && (uint32_t)g_fb_pitch == row_bytes) {
        fast_copy_dwords((void *)(uintptr_t)g_fb_addr, bb_ptr(), (row_bytes * (uint32_t)g_fb_h) >> 2);
    } else {
        blit_rect_fb(0, 0, g_fb_w, g_fb_h);
    }
}

void dirty_blit(void) {
    int i;
    if (g_dirty_full) {
        swap_buffers();
    } else {
        for (i = 0; i < g_dirty_count; i++) {
            DirtyRect *r = &g_dirty_rects[i];
            blit_rect_fb(r->x, r->y, r->w, r->h);
        }
    }
    g_dirty_count = 0;
    g_dirty_full = 0;
}

/* -------------------------------------------------------------------------- */
/* Mouse cursor overlay (no full redraws on pointer motion)                   */
/* -------------------------------------------------------------------------- */

#define CUR_W 16
#define CUR_H 16
#define CUR_MAX (CUR_W * 4)
static uint8_t cur_bg[CUR_MAX * CUR_MAX * 3];
static int cur_drawn = 0, cur_drawn_x = 0, cur_drawn_y = 0;

void cursor_forget(void) { cur_drawn = 0; }

void cursor_draw(void) {
    int i, j, sx, sy, cs = g_scale;
    uint8_t *bb = bb_ptr();
    for (j = 0; j < CUR_H; j++) {
        for (i = 0; i < CUR_W; i++) {
            uint8_t v = CURSOR_16X16[j][i];
            for (sy = 0; sy < cs; sy++) {
                for (sx = 0; sx < cs; sx++) {
                    int px = g_mouse_x + i * cs + sx, py = g_mouse_y + j * cs + sy;
                    uint8_t *p, *s;
                    if ((unsigned)px >= (unsigned)g_fb_w || (unsigned)py >= (unsigned)g_fb_h) continue;
                    p = bb + ((uint32_t)py * g_fb_w + (uint32_t)px) * 3u;
                    s = &cur_bg[(uint32_t)(j * cs + sy) * CUR_MAX * 3u + (uint32_t)(i * cs + sx) * 3u];
                    s[0] = p[0]; s[1] = p[1]; s[2] = p[2];
                    if (v == 1) { p[0] = 0xFF; p[1] = 0xFF; p[2] = 0xFF; }
                    else if (v == 2) { p[0] = 0; p[1] = 0; p[2] = 0; }
                }
            }
        }
    }
    blit_rect_fb(g_mouse_x, g_mouse_y, CUR_W * cs, CUR_H * cs);
    cur_drawn = 1; cur_drawn_x = g_mouse_x; cur_drawn_y = g_mouse_y;
}

void cursor_restore(void) {
    int i, j, sx, sy, cs = g_scale;
    uint8_t *bb = bb_ptr();
    if (!cur_drawn) return;
    for (j = 0; j < CUR_H; j++) {
        for (i = 0; i < CUR_W; i++) {
            for (sy = 0; sy < cs; sy++) {
                for (sx = 0; sx < cs; sx++) {
                    int px = cur_drawn_x + i * cs + sx, py = cur_drawn_y + j * cs + sy;
                    uint8_t *p, *s;
                    if ((unsigned)px >= (unsigned)g_fb_w || (unsigned)py >= (unsigned)g_fb_h) continue;
                    p = bb + ((uint32_t)py * g_fb_w + (uint32_t)px) * 3u;
                    s = &cur_bg[(uint32_t)(j * cs + sy) * CUR_MAX * 3u + (uint32_t)(i * cs + sx) * 3u];
                    p[0] = s[0]; p[1] = s[1]; p[2] = s[2];
                }
            }
        }
    }
    blit_rect_fb(cur_drawn_x, cur_drawn_y, CUR_W * cs, CUR_H * cs);
    cur_drawn = 0;
}

void cursor_update(void) {
    if (cur_drawn && cur_drawn_x == g_mouse_x && cur_drawn_y == g_mouse_y) return;
    cursor_restore();
    cursor_draw();
}

/* --- runtime display mode switching (Bochs DISPI) ------------------------- */
static void dispi_wr(uint16_t idx, uint16_t val) { outw(0x1CE, idx); outw(0x1CF, val); }
static uint16_t dispi_rd(uint16_t idx) { outw(0x1CE, idx); return inw(0x1CF); }

int video_set_mode(int w, int h) {
    int virt, ok = 1;
    int old_w = g_fb_w, old_h = g_fb_h;
    uint32_t need, vram;
    if (!(g_video_flags & 1)) return 0;
    if (w < 640 || h < 480 || w > 7672 || h > 4320) return 0;
    /* Bochs DISPI requires XRES to be a multiple of 8 */
    virt = (w + 7) & ~7;
    need = (uint32_t)virt * (uint32_t)h * 3u;
    vram = (uint32_t)dispi_rd(0x0A) * 65536u;
    if (need > vram) return 0;
    dispi_wr(4, 0);
    dispi_wr(1, (uint16_t)virt);
    dispi_wr(2, (uint16_t)h);
    dispi_wr(3, 24);
    dispi_wr(6, (uint16_t)virt);
    dispi_wr(8, 0);
    dispi_wr(9, 0);
    dispi_wr(4, 0x41);
    if (dispi_rd(1) != (uint16_t)virt || dispi_rd(2) != (uint16_t)h ||
        dispi_rd(3) != 24 || dispi_rd(6) != (uint16_t)virt ||
        (dispi_rd(4) & 0x41) != 0x41) ok = 0;
    if (!ok) {
        int ov = (old_w + 7) & ~7;
        dispi_wr(4, 0);
        dispi_wr(1, (uint16_t)ov); dispi_wr(2, (uint16_t)old_h);
        dispi_wr(3, 24); dispi_wr(6, (uint16_t)ov);
        dispi_wr(8, 0); dispi_wr(9, 0); dispi_wr(4, 0x41);
        return 0;
    }
    g_fb_w = virt; g_fb_h = h;
    g_fb_pitch = (uint16_t)(virt * 3);
    g_fb_bpp_bytes = 3;
    ui_recalc_geometry();
    cursor_forget();
    return 1;
}

void video_init_from_bootloader(void) {
    volatile video_info_t *vi = (volatile video_info_t *)(uintptr_t)0x7000;
    g_fb_addr = vi->fb_addr;
    g_fb_w = vi->width;
    g_fb_h = vi->height;
    g_fb_pitch = vi->pitch;
    g_video_flags = vi->flags;
    if (vi->bpp == 32) g_fb_bpp_bytes = 4;
    else g_fb_bpp_bytes = 3;
    if (g_fb_w < 320 || g_fb_w > 7680) g_fb_w = 800;
    if (g_fb_h < 200 || g_fb_h > 4320) g_fb_h = 600;
    if (g_fb_pitch == 0) g_fb_pitch = (uint16_t)(g_fb_w * g_fb_bpp_bytes);
    g_native_w = g_fb_w; g_native_h = g_fb_h;
    ui_recalc_geometry();
    g_mouse_x = g_fb_w / 2;
    g_mouse_y = g_fb_h / 2;
    if (g_fb_addr == 0) {
        for (;;) { __asm__ __volatile__("cli; hlt"); }
    }
}
