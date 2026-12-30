#ifndef NW_VIDEO_H
#define NW_VIDEO_H

#include <stdint.h>

typedef struct {
    uint32_t fb_addr;
    uint16_t width;
    uint16_t height;
    uint16_t pitch;
    uint8_t  bpp;
    uint8_t  flags;   /* bit0: Bochs DISPI available for runtime mode switches */
} __attribute__((packed)) video_info_t;

/* Backbuffer sits at 64 MB so it can hold up to 7680x4320x24 (~95 MB). */
#define BB_ADDR 0x04000000U

extern int g_fb_w, g_fb_h;
extern int g_scale, g_sw, g_sh;
extern int g_native_w, g_native_h;
extern uint8_t g_video_flags;
extern uint16_t g_fb_pitch;
extern uint8_t g_fb_bpp_bytes;

void video_init_from_bootloader(void);
int video_set_mode(int w, int h);

uint8_t *bb_ptr(void);
void fill_row(uint8_t *p, int count, uint32_t c);
void fill_rect(int x, int y, int w, int h, uint32_t color);
void fill_screen(uint32_t color);
void draw_rect(int x, int y, int w, int h, uint32_t color);
void draw_bevel(int x, int y, int w, int h, uint32_t face, uint32_t light, uint32_t dark);
void draw_char_ex(int x, int y, char ch, uint32_t fg, uint32_t bg, int scale, int transparent);
void draw_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int scale);
void draw_text_t(int x, int y, const char *s, uint32_t fg, int scale);
void draw_text_n(int x, int y, const char *s, int n, uint32_t fg, uint32_t bg, int scale, int transparent);
void draw_progress_bar(int x, int y, int w, int h, int percent, uint32_t fg, uint32_t bg, uint32_t border);
void draw_button(int x, int y, int w, int h, const char *label, uint32_t bg, uint32_t border, uint32_t fg);
void draw_bevel_button(int x, int y, int w, int h, const char *label, int active);
void draw_floppy_icon(int x, int y, int scale, uint32_t body, uint32_t label, uint32_t metal);

void blit_rect_fb(int x, int y, int w, int h);
void swap_buffers(void);

/* Dirty-rectangle tracking and clipped rendering. */
void dirty_clear(void);
void dirty_add_px(int x, int y, int w, int h);
void dirty_add_logical(int x, int y, int w, int h);
void dirty_add_full(void);
int  dirty_is_empty(void);
int  dirty_is_full(void);
int  dirty_intersects_px(int x, int y, int w, int h);
void dirty_begin_clip(void);
void dirty_end_clip(void);
void dirty_blit(void);

int  clip_active(void);
int  clip_rect_count(void);
void clip_rect_get(int i, int *x, int *y, int *w, int *h);
int  clip_intersects_px(int x, int y, int w, int h);
int  clip_intersects_logical(int x, int y, int w, int h);
int  clip_contains_px(int x, int y);
void fill_rect_px(int x, int y, int w, int h, uint32_t color);

void cursor_forget(void);
void cursor_draw(void);
void cursor_restore(void);
void cursor_update(void);

#endif
