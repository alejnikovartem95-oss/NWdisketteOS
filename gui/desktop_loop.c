#include "desktop.h"
#include "apps.h"
#include "nw_boot.h"
#include "nw_shell.h"
#include "nw_irq.h"
#include "nw_input.h"
#include "nw_io.h"
#include "nw_lib.h"
#include "drivers.h"
#include "font.h"

static uint32_t g_last_click_ms = 0;
static int g_last_click_x = -100, g_last_click_y = -100;

static void desktop_relayout(void) {
    int i, top = g_sh - 36;
    if (g_fb_w < 1) return;
    if (g_mouse_x >= g_fb_w) g_mouse_x = g_fb_w - 1;
    if (g_mouse_y >= g_fb_h) g_mouse_y = g_fb_h - 1;
    if (g_mouse_x < 0) g_mouse_x = 0;
    if (g_mouse_y < 0) g_mouse_y = 0;
    for (i = 0; i < g_win_count; i++) {
        Window *w = &g_windows[i];
        if (!w->used) continue;
        if (w->maximized) { w->x = 0; w->y = 0; w->w = g_sw; w->h = top; }
        else {
            if (w->w > g_sw - 8) w->w = g_sw - 8;
            if (w->h > top - 8) w->h = top - 8;
            if (w->x < 0) w->x = 0;
            if (w->y < 0) w->y = 0;
            if (w->x + w->w > g_sw - 2) w->x = g_sw - w->w - 2;
            if (w->y + w->h > top - 2) w->y = top - w->h - 2;
            if (w->x < 0) w->x = 0;
            if (w->y < 0) w->y = 0;
        }
        if (w->sx + 0 < 0) w->sx = 0;
    }
    g_drag = 0;
    cursor_forget();
}

static uint32_t ss_rnd(uint32_t *s){ *s = (*s * 1664525u) + 1013904223u; return *s; }
void screensaver_run(void){
    uint32_t seed = g_ticks ^ 0xA53C9E1Du ^ (uint32_t)g_mouse_x;
    int i, mx=g_mouse_x, my=g_mouse_y, mb=g_mouse_buttons;
    int cols = g_sw/10; if(cols>96) cols=96; if(cols<16) cols=16;
    int star_n = 80; if(star_n > 120) star_n = 120;
    uint16_t sy[120]; uint16_t sx[120]; uint8_t sp[120];
    short myp[96];
    for(i=0;i<star_n;i++){ sx[i]=ss_rnd(&seed)% (g_sw?g_sw:320); sy[i]=ss_rnd(&seed)% (g_sh?g_sh:200); sp[i]=1+(ss_rnd(&seed)%3); }
    for(i=0;i<cols;i++) myp[i] = (int16_t)(ss_rnd(&seed) % (g_sh?g_sh:200));
    kbd_flush(); g_mouse_cycle=0; g_last_key=KEY_NONE; g_last_char=0;
    for(;;){
        input_poll();
        if (g_last_key!=KEY_NONE || g_last_char) break;
        if (g_mouse_x!=mx || g_mouse_y!=my || g_mouse_buttons!=mb) break;
        fill_screen(0x000000);
        if (g_ss_mode==1) {
            /* Matrix */
            for(i=0;i<cols;i++){
                int x=i*10;
                int y=myp[i];
                int j;
                for(j=0;j<10;j++){
                    int yy=y-j*12; if(yy<0) yy+=((g_sh/12)+2)*12;
                    if(yy>=0 && yy < g_sh-12) {
                        uint32_t c = (j==0)?0xB7FFCF:((j<4)?0x00CC66:0x005522);
                        fill_rect(x,yy,8,10,c);
                    }
                }
                myp[i] = (int16_t)(myp[i] + 4 + (i%3));
                if(myp[i] > g_sh+120) myp[i] = - (int16_t)(ss_rnd(&seed)%60);
            }
            
        } else {
            /* Flying stars */
            for(i=0;i<star_n;i++){
                uint32_t c = (sp[i]==1)?0x707070:(sp[i]==2?0xB0B0B0:0xFFFFFF);
                fill_rect(sx[i],sy[i],(sp[i]==3?2:1),(sp[i]==3?2:1),c);
                sx[i] = (uint16_t)(sx[i] + sp[i]);
                if(sx[i] >= g_sw){ sx[i]=0; sy[i]=(uint16_t)(ss_rnd(&seed)% (g_sh?g_sh:200)); sp[i]=1+(ss_rnd(&seed)%3); }
            }
            draw_text_t(g_sw/2-72, g_sh-24, "NWdisketteOS v1.0", 0x607080, 1);
        }
        swap_buffers();
        wait_ms(30);
    }
    kbd_flush(); g_mouse_cycle=0; g_last_key=KEY_NONE; g_last_char=0; g_prev_mouse_buttons=g_mouse_buttons;
    g_last_input_tick = ms_now();
}

void desktop_loop(void) {
    int scene_dirty = 1;
    int last_focus = -2;
    int last_layout;
    uint32_t last_monitor_ms = 0;
    uint32_t last_snow_ms = 0;
    int snow_anim = 0;
    uint32_t t0;

    kbd_flush();
    g_mouse_cycle = 0;
    g_win_count = 0;
    g_focus = -1;
    g_drag = 0;
    g_prev_mouse_buttons = 0;
    g_hover_icon = -1;
    g_hover_close = g_hover_min = g_hover_max = -1;
    g_start_open = 0; g_start_hover = -1;
    g_ctx_open = 0; g_ctx_hover = -1;
    g_mode_changed = 0; g_exit_to_menu = 0;
    g_last_click_ms = 0; g_last_click_x = g_last_click_y = -100;
    g_mouse_buttons = 0;
    note_len = 0; note_buf[0] = 0;
    calc_reset();
    term_clear();
    term_cursor_on = 1;
    cursor_forget();

    /* boot splash */
    {
        int cx = g_sw / 2, cy = g_sh / 2;
        fill_screen(0x0A2540);
        fill_rect(0, g_sh - 60, g_sw, 2, 0x1D4ED8);
        draw_floppy_icon(cx - 72, cy - 96, 2, 0x2E6FE8, 0xF2F6FC, 0xC0C8D8);
        draw_text_t(cx - 56, cy + 56, "NWdisketteOS", 0xFFFFFF, 2);
        draw_text_t(cx - 34, cy + 84, "1.2 Adaptive", 0x93C5FD, 1);
        swap_buffers();
        wait_ms(350);
    }
    kbd_flush();
    g_prev_mouse_buttons = 0;

    clock_update(1);
    if (login_screen_active) {
        while (login_screen_active) {
            input_poll();
            cursor_forget();
            login_draw_and_handle();
            swap_buffers();
            cursor_draw();
            wait_ms(25);
        }
        kbd_flush();
        g_last_key = KEY_NONE;
        g_last_char = 0;
        g_prev_mouse_buttons = g_mouse_buttons;
        cursor_forget();
    }

    open_app(APP_TERMINAL);
    term_blink_ms = ms_now();
    last_monitor_ms = ms_now();
    last_snow_ms = ms_now();
    g_last_input_tick = ms_now();
    config_load();
    last_layout = g_kbd_layout;

    for (;;) {
        int mx, my, mb, left_press, right_press, top, nh, btn, key, dbl = 0;
        char ch;
        uint32_t now;
        static int omx = -1, omy = -1;

        input_poll();
        if (g_kbd_layout != last_layout) {
            last_layout = g_kbd_layout;
            scene_dirty = 1;
        }
        if (g_mode_changed) {
            desktop_relayout();
            g_mode_changed = 0;
            g_hover_icon = -1;
            g_hover_close = g_hover_min = g_hover_max = -1;
            scene_dirty = 1;
        }
        now = ms_now();
        mx = g_mouse_x / g_scale;
        my = g_mouse_y / g_scale;
        mb = g_mouse_buttons;
        left_press = (mb & 1) && !(g_prev_mouse_buttons & 1);
        right_press = (mb & 2) && !(g_prev_mouse_buttons & 2);
        if (mx != omx || my != omy || mb != g_prev_mouse_buttons || g_last_key != KEY_NONE || g_last_char != 0) {
            g_last_input_tick = now; omx = mx; omy = my;
        }
        if (g_ss_timeout > 0 && (uint32_t)(now - g_last_input_tick) >= (uint32_t)g_ss_timeout*1000u) {
            screensaver_run();
            scene_dirty = 1; cursor_forget(); omx = -1; omy = -1; g_last_input_tick = ms_now();
            continue;
        }

        /* hover highlights */
        top = window_top_at(mx, my);
        nh = (!g_start_open && top < 0 && my < g_sh - 36) ? desktop_icon_hit(mx, my) : -1;
        if (nh != g_hover_icon) { g_hover_icon = nh; scene_dirty = 1; }
        {
            int nc = -1, nm = -1, nx = -1;
            if (!g_start_open && top >= 0) {
                btn = win_btn_hit(&g_windows[top], mx, my);
                if (btn == 1) nc = top;
                else if (btn == 2) nm = top;
                else if (btn == 3) nx = top;
            }
            if (nc != g_hover_close || nm != g_hover_max || nx != g_hover_min) {
                g_hover_close = nc; g_hover_max = nm; g_hover_min = nx;
                scene_dirty = 1;
            }
        }
        {
            int sh = g_start_open ? start_item_at(mx, my) : -1;
            if (sh < 0) sh = -1;
            if (sh != g_start_hover) { g_start_hover = sh; scene_dirty = 1; }
        }
        {
            int ch = g_ctx_open ? ctx_item_at(mx, my) : -1;
            if (ch < 0) ch = -1;
            if (ch != g_ctx_hover) { g_ctx_hover = ch; scene_dirty = 1; }
        }

        /* drag or click */
        if (g_drag) {
            if (mb & 1) {
                if (g_focus >= 0 && g_focus < g_win_count) {
                    Window *dw = &g_windows[g_focus];
                    int nx = mx - g_drag_off_x, ny = my - g_drag_off_y;
                    if (!dw->maximized) {
                        if (nx < -(dw->w - 48)) nx = -(dw->w - 48);
                        if (nx > g_sw - 48) nx = g_sw - 48;
                        if (ny < 0) ny = 0;
                        if (ny > g_sh - 60) ny = g_sh - 60;
                        if (nx != dw->x || ny != dw->y) { dw->x = nx; dw->y = ny; scene_dirty = 1; }
                    }
                }
            } else {
                g_drag = 0;
            }
        } else {
            if (left_press) {
                if (g_last_click_ms && (uint32_t)(now - g_last_click_ms) < 400u &&
                    mx >= g_last_click_x - 4 && mx <= g_last_click_x + 4 &&
                    my >= g_last_click_y - 4 && my <= g_last_click_y + 4) dbl = 1;
                g_last_click_ms = now;
                g_last_click_x = mx; g_last_click_y = my;
                handle_mouse_click(mx, my, dbl);
                scene_dirty = 1;
            } else if ((mb & 1) && g_focus >= 0 && g_focus < g_win_count && g_windows[g_focus].type == APP_PAINT) {
                handle_paint_click(&g_windows[g_focus], mx, my, 1);
                scene_dirty = 1;
            } else {
                paint_stroke_end();
            }
            if (right_press) {
                handle_right_click(mx, my);
                scene_dirty = 1;
            }
        }
        if (g_exit_to_menu) { cursor_forget(); return; }

        /* keyboard events (all queued events are processed) */
        while (keyq_pop(&key, &ch)) {
            if (key == KEY_ESC && !g_drag) {
                if (g_start_open) {
                    g_start_open = 0; g_start_hover = -1; scene_dirty = 1;
                } else if (g_focus >= 0 && g_focus < g_win_count &&
                           g_windows[g_focus].type == APP_NWFS && nwfs_explorer_esc()) {
                    scene_dirty = 1;
                } else if (g_focus >= 0 && g_focus < g_win_count) {
                    win_close(g_focus);
                    scene_dirty = 1;
                } else {
                    g_prev_mouse_buttons = mb;
                    cursor_forget();
                    return;
                }
            } else if (handle_key_event(key, ch)) {
                scene_dirty = 1;
            }
        }
        if (g_mode_changed) {
            desktop_relayout();
            g_mode_changed = 0;
            g_hover_icon = -1;
            g_hover_close = g_hover_min = g_hover_max = -1;
            scene_dirty = 1;
        }
        if (g_exit_to_menu) { cursor_forget(); return; }

        /* timers */
        if ((uint32_t)(now - last_snow_ms) >= 50u) {
            last_snow_ms = now;
            desktop_snow_tick();
            snow_anim = 1;
        }
        if (clock_update(0)) scene_dirty = 1;
        if (win_find_by_type(APP_MONITOR) >= 0 && (uint32_t)(now - last_monitor_ms) >= 250u) {
            int mi = win_find_by_type(APP_MONITOR);
            last_monitor_ms = now;
            if (mi >= 0 && !g_windows[mi].minimized) scene_dirty = 1;
        }
        if (g_focus >= 0 && g_focus < g_win_count && g_windows[g_focus].type == APP_TERMINAL) {
            if ((uint32_t)(now - term_blink_ms) >= 530u) {
                term_blink_ms = now;
                term_cursor_on = !term_cursor_on;
                scene_dirty = 1;
            }
        }
        if (g_focus != last_focus) {
            last_focus = g_focus;
            term_cursor_on = 1;
            term_blink_ms = now;
            if (g_focus >= 0 && g_focus < g_win_count && g_windows[g_focus].type == APP_NWFS)
                nwfs_explorer_refresh();
            scene_dirty = 1;
        }

        if (scene_dirty) {
            cursor_forget();
            desktop_draw_scene();
            swap_buffers();
            cursor_draw();
            scene_dirty = 0;
            snow_anim = 0;
        } else if (snow_anim) {
            cursor_restore();
            desktop_snow_redraw(); /* blits only changed flake rects to framebuffer */
            cursor_draw();
            snow_anim = 0;
        } else {
            cursor_update();
        }

        g_prev_mouse_buttons = mb;

        t0 = ms_now();
        input_poll();
        (void)t0;
        cpu_idle();
    }
}

/* Jingle Bells opening phrase via PC Speaker (E E E | E E E | E G C D E). */
static void play_jingle_bells(void)
{
    static const uint16_t freqs[] = {
        659, 659, 659, 0,
        659, 659, 659, 0,
        659, 784, 523, 587, 659, 0
    };
    static const uint16_t durs[] = {
        110, 110, 110, 50,
        110, 110, 110, 50,
        110, 110, 110, 110, 180, 60
    };
    int i;
    for (i = 0; i < (int)(sizeof(freqs) / sizeof(freqs[0])); i++) {
        if (freqs[i] == 0) {
            speaker_off();
            sleep_ms(durs[i]);
        } else {
            speaker_beep(freqs[i], durs[i]);
            sleep_ms(20);
        }
    }
    speaker_off();
}

void boot_nwdisketteos(void) {
    if (g_safe_mode) {
        video_set_mode(800, 600);
        g_ss_timeout = 0; /* disabled */
        boot_step1_scan();
        boot_step2_logs();
        /* no sound in safe mode */
        desktop_loop();
        return;
    }
    boot_step1_scan();
    boot_step2_logs();
    if (g_speaker_on) play_jingle_bells();
    desktop_loop();
}
