#include "apps.h"
#include "drivers.h"
#include "nw_ui.h"
#include "nw_irq.h"
#include "mem.h"
#include <stdint.h>

/* --- Settings control center ---------------------------------------------- */
char g_settings_msg[72] = "Ready";

static int settings_tab = 0; /* 0 Screen, 1 Appearance, 2 System */

static const int SET_DISP_PRESETS[7][2] = {
    { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1600, 900 },
    { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }
};

static const char *tr(const char *en, const char *ru) {
    return g_kbd_layout ? ru : en;
}

static void settings_msg(const char *en, const char *ru) {
    k_strcpy(g_settings_msg, g_kbd_layout ? ru : en);
}

static const char *settings_theme_name(int i) {
    if (g_kbd_layout) {
        if (i == 0) return "\212\253\240\341\341\250\347\245\341\252\240\357";
        if (i == 1) return "\222\361\254\255\240\357\040\255\256\347\354";
        return "\220\245\342\340\256\055\244\250\341\252\245\342\240";
    }
    if (i == 0) return "Classic";
    if (i == 1) return "Dark Night";
    return "Retro Diskette";
}

static const char *settings_color_name(int i) {
    static const char *en[6] = { "Classic Blue", "Graphite", "Olive", "Deep Teal", "Sunset", "Forest" };
    static const char *ru[6] = {
        "\212\253\240\341\341\250\347\245\341\252\240\357\040\341\250\255\357\357",
        "\203\340\240\344\250\342",
        "\216\253\250\242\252\256\242\240\357",
        "\203\253\343\241\256\252\250\251\040\241\250\340\356\247\256\242\353\251",
        "\207\240\252\240\342",
        "\213\245\341"
    };
    if (i < 0 || i >= 6) i = 0;
    return g_kbd_layout ? ru[i] : en[i];
}

/* --- Layout helpers -------------------------------------------------------- */
static void settings_tab_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H;
    *bx = x0 + 7; *by = y0 + 54 + i * 35; *bw = 124; *bh = 29;
}

static void settings_panel_rect(const Window *w, int *px, int *py, int *pw, int *ph) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    *px = x0 + 142; *py = y0 + 8; *pw = iw - 150; *ph = ih - 16;
    if (*pw < 120) *pw = 120;
    if (*ph < 120) *ph = 120;
}

static void screen_btn_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int px, py, pw, ph, cx, cy, cw;
    settings_panel_rect(w, &px, &py, &pw, &ph);
    cx = px + 12; cy = py + 68; cw = pw - 24;
    *bw = (cw - 8) / 2; *bh = 26;
    *bx = cx + (i & 1) * (*bw + 8);
    *by = cy + (i >> 1) * 32;
}

static void appearance_theme_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int px, py, pw, ph;
    settings_panel_rect(w, &px, &py, &pw, &ph);
    *bx = px + 12; *by = py + 32 + i * 32; *bw = pw - 24; *bh = 26;
}

static void appearance_swatch_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int px, py, pw, ph, cx, cw, gap = 6;
    settings_panel_rect(w, &px, &py, &pw, &ph);
    cx = px + 12; cw = pw - 24;
    *bw = (cw - gap * 5) / 6; *bh = 30;
    if (*bw < 24) *bw = 24;
    *bx = cx + i * (*bw + gap);
    *by = py + 150;
}

static void system_lang_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int px, py, pw, ph, cx, cw;
    settings_panel_rect(w, &px, &py, &pw, &ph);
    cx = px + 12; cw = pw - 24;
    *bw = (cw - 8) / 2; *bh = 24;
    *bx = cx + i * (*bw + 8); *by = py + 30;
}

static void system_sound_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int px, py, pw, ph, cx, cw;
    settings_panel_rect(w, &px, &py, &pw, &ph);
    cx = px + 12; cw = pw - 24;
    *bw = (cw - 16) / 3; *bh = 24;
    *bx = cx + i * (*bw + 8); *by = py + 80;
}

static void system_cfg_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int px, py, pw, ph, cx, cw;
    settings_panel_rect(w, &px, &py, &pw, &ph);
    cx = px + 12; cw = pw - 24;
    *bw = (cw - 8) / 2; *bh = 24;
    *bx = cx + i * (*bw + 8); *by = py + 238;
}

/* --- Screen tab ------------------------------------------------------------ */
static void draw_screen_tab(const Window *w, int px, int py, int pw, const WmThemePalette *t) {
    int i, cx = px + 12, cy = py + 12, cw = pw - 24;
    char out[72];

    draw_text_t(cx, cy, tr("Screen", "\235\252\340\240\255"), t->content_accent, 1);
    cy += 20;
    out[0] = 0;
    k_append(out, tr("Current mode: ", "\222\245\252\343\351\250\251\040\340\245\246\250\254\072\040"));
    k_append_uint(out, (uint32_t)g_fb_w);
    k_append_ch(out, 'x');
    k_append_uint(out, (uint32_t)g_fb_h);
    k_append(out, "  UI ");
    k_append_uint(out, (uint32_t)g_sw);
    k_append_ch(out, 'x');
    k_append_uint(out, (uint32_t)g_sh);
    draw_text_t(cx, cy, out, t->content_text, 1);
    cy += 20;
    draw_text_t(cx, cy, tr("Resolution:", "\220\240\247\340\245\350\245\255\250\245\072"), t->content_dim, 1);

    for (i = 0; i < 8; i++) {
        int bx, by, bw, bh, cur = 0;
        char lbl[24];
        screen_btn_rect(w, i, &bx, &by, &bw, &bh);
        lbl[0] = 0;
        if (i < 7) {
            k_append_uint(lbl, (uint32_t)SET_DISP_PRESETS[i][0]);
            k_append_ch(lbl, 'x');
            k_append_uint(lbl, (uint32_t)SET_DISP_PRESETS[i][1]);
            cur = (g_fb_w == SET_DISP_PRESETS[i][0] && g_fb_h == SET_DISP_PRESETS[i][1]);
        } else {
            k_append(lbl, "Native ");
            k_append_uint(lbl, (uint32_t)g_native_w);
            k_append_ch(lbl, 'x');
            k_append_uint(lbl, (uint32_t)g_native_h);
            cur = (g_fb_w == g_native_w && g_fb_h == g_native_h);
        }
        draw_bevel_button(bx, by, bw, bh, lbl, cur);
    }
    (void)cw;
}

/* --- Appearance tab -------------------------------------------------------- */
static void draw_appearance_tab(const Window *w, int px, int py, int pw, const WmThemePalette *t) {
    int i, cx = px + 12, cy = py + 12, cw = pw - 24;
    char out[96];

    draw_text_t(cx, cy, tr("Appearance", "\216\344\256\340\254\253\245\255\250\245"), t->content_accent, 1);
    cy += 20;
    draw_text_t(cx, cy, tr("Theme", "\222\245\254\240"), t->content_dim, 1);
    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        appearance_theme_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh, settings_theme_name(i), g_theme == i);
    }

    cy = py + 132;
    draw_text_t(cx, cy, tr("Desktop color", "\226\242\245\342\040\340\240\241\256\347\245\243\256\040\341\342\256\253\240"),
                t->content_dim, 1);
    for (i = 0; i < wm_desktop_color_count(); i++) {
        int bx, by, bw, bh, active = (wm_desktop_color_index() == i);
        appearance_swatch_rect(w, i, &bx, &by, &bw, &bh);
        fill_rect(bx, by, bw, bh, wm_desktop_swatch(i));
        fill_rect(bx + 1, by + 1, bw - 2, 2, t->ctrl_hi);
        fill_rect(bx + 1, by + bh - 3, bw - 2, 2, t->ctrl_lo);
        draw_rect(bx, by, bw, bh, active ? t->ctrl_sel_border : t->content_border);
        if (active) draw_rect(bx - 2, by - 2, bw + 4, bh + 4, t->content_accent);
    }

    cy = py + 190;
    out[0] = 0;
    k_append(out, tr("Desktop color: ", "\226\242\245\342\040\344\256\255\240\072\040"));
    k_append(out, settings_color_name(wm_desktop_color_index()));
    draw_text_t(cx, cy, out, t->content_text, 1);
    cy += 18;
    draw_text_t(cx, cy, tr("Changes apply immediately.", "\210\247\254\245\255\245\255\250\357\040\257\340\250\254\245\255\357\356\342\341\357\040\341\340\240\247\343\056"),
                t->content_dim, 1);
    (void)cw;
}

/* --- System tab ------------------------------------------------------------ */
static void draw_system_tab(const Window *w, int px, int py, int pw, const WmThemePalette *t) {
    int i, cx = px + 12, cy = py + 12, cw = pw - 24;
    char out[96];
    uint32_t mem_total = 0, mem_used = 0, mem_free = 0;
    uint32_t mem_uk = 0, mem_tk = 0;

    draw_text_t(cx, cy, tr("System", "\221\250\341\342\245\254\240"), t->content_accent, 1);
    cy += 18;
    draw_text_t(cx, cy, tr("Language:", "\237\247\353\252\072"), t->content_dim, 1);
    (void)cw;
    for (i = 0; i < 2; i++) {
        int bx, by, bw, bh;
        system_lang_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh,
            i == 0 ? tr("English (EN)", "\200\255\243\253\250\251\341\252\250\251 (EN)")
                   : tr("Russian (RU)", "\220\343\341\341\252\250\251 (RU)"),
            g_kbd_layout == i);
    }

    cy = py + 62;
    draw_text_t(cx, cy, tr("Sound:", "\207\242\343\252\072"), t->content_dim, 1);
    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        const char *label;
        int active = 0;
        system_sound_rect(w, i, &bx, &by, &bw, &bh);
        if (i == 0) {
            label = g_speaker_on ? tr("Speaker: ON", "\204\250\255\240\254\250\252\072\040\202\252\253")
                                 : tr("Speaker: OFF", "\204\250\255\240\254\250\252\072\040\202\353\252\253");
            active = g_speaker_on;
        } else if (i == 1) {
            label = tr("POST Beep", "\120\117\123\124\055\341\250\243\255\240\253");
        } else {
            label = tr("Play Melody", "\214\245\253\256\244\250\357");
        }
        draw_bevel_button(bx, by, bw, bh, label, active);
    }

    draw_text_t(cx, py + 110, g_settings_msg, t->content_dim, 1);

    cy = py + 128;
    draw_text_t(cx, cy, tr("System information", "\210\255\344\256\340\254\240\346\250\357\040\256\040\341\250\341\342\245\254\245"),
                t->content_dim, 1);

    cy = py + 146;
    draw_text_t(cx, cy, "NWdisketteOS v1.0  (x86, 32-bit)", t->content_text, 1); cy += 14;
    out[0] = 0;
    k_append(out, tr("Display: ", "\202\250\244\245\256\340\245\246\250\254\072\040"));
    k_append_uint(out, (uint32_t)g_fb_w); k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_fb_h);
    k_append(out, " / UI ");
    k_append_uint(out, (uint32_t)g_sw); k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_sh);
    draw_text_t(cx, cy, out, t->content_text, 1); cy += 14;

    out[0] = 0;
    k_append(out, tr("Theme: ", "\222\245\254\240\072\040"));
    k_append(out, settings_theme_name(g_theme >= 0 && g_theme < 3 ? g_theme : 0));
    draw_text_t(cx, cy, out, t->content_text, 1); cy += 14;

    out[0] = 0;
    k_append(out, tr("Language: ", "\237\247\353\252\072\040"));
    k_append(out, g_kbd_layout ? "\220\343\341\341\252\250\251" : tr("English", "\200\255\243\253\250\251\341\252\250\251"));
    draw_text_t(cx, cy, out, t->content_text, 1); cy += 14;

    out[0] = 0;
    k_append(out, tr("Speaker: ", "\204\250\255\240\254\250\252\072\040"));
    k_append(out, g_speaker_on ? tr("ON", "\202\252\253") : tr("OFF", "\202\353\252\253"));
    draw_text_t(cx, cy, out, t->content_text, 1); cy += 14;

    kmem_stats(&mem_total, &mem_used, &mem_free);
    mem_uk = mem_used / 1024u;
    mem_tk = mem_total / 1024u;
    out[0] = 0;
    k_append(out, tr("Memory: ", "\217\240\254\357\342\354\072\040"));
    k_append_uint(out, mem_uk);
    k_append(out, " / ");
    k_append_uint(out, mem_tk);
    k_append(out, " KB");
    draw_text_t(cx, cy, out, t->content_text, 1);

    for (i = 0; i < 2; i++) {
        int bx, by, bw, bh;
        system_cfg_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh,
            i == 0 ? tr("Save settings", "\221\256\345\340\240\255\250\342\354\040\255\240\341\342\340\256\351\252\250")
                   : tr("Load settings", "\207\240\243\340\343\247\250\342\354\040\255\240\341\342\340\256\351\252\250"),
            0);
    }
}

void draw_settings(const Window *w) {
    const WmThemePalette *t = wm_theme();
    int x0 = w->x + 1, y0 = w->y + TITLE_H;
    int iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int px, py, pw, ph, i;

    /* Fully clear client area to avoid artifacts after resize/mode change */
    fill_rect(x0, y0, iw, ih, t->content_bg);
    fill_rect(x0, y0, 140, ih, t->content_panel_alt);
    fill_rect(x0 + 140, y0, 1, ih, t->content_line);

    draw_text_t(x0 + 8, y0 + 10, tr("Settings", "\215\240\341\342\340\256\251\252\250"), t->content_accent, 2);
    draw_text_t(x0 + 8, y0 + 32, tr("Control center", "\226\245\255\342\340\040\343\257\340\240\242\253\245\255\250\357"), t->content_dim, 1);
    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        const char *label;
        settings_tab_rect(w, i, &bx, &by, &bw, &bh);
        if (i == 0) label = tr("Screen", "\235\252\340\240\255");
        else if (i == 1) label = tr("Appearance", "\216\344\256\340\254\253\245\255\250\245");
        else label = tr("System", "\221\250\341\342\245\254\240");
        draw_bevel_button(bx, by, bw, bh, label, settings_tab == i);
    }

    settings_panel_rect(w, &px, &py, &pw, &ph);
    fill_rect(px, py, pw, ph, t->content_panel);
    draw_rect(px, py, pw, ph, t->content_border);

    if (settings_tab == 0) draw_screen_tab(w, px, py, pw, t);
    else if (settings_tab == 1) draw_appearance_tab(w, px, py, pw, t);
    else draw_system_tab(w, px, py, pw, t);

    draw_text_t(x0 + 8, y0 + ih - 16, tr("Click a tab on the left.", "\215\240\246\254\250\342\245\040\255\240\040\242\252\253\240\244\252\343\040\341\253\245\242\240\056"),
                t->content_dim, 1);
}

void handle_settings_click(Window *w, int mx, int my) {
    int i;

    /* Left sidebar tabs */
    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        settings_tab_rect(w, i, &bx, &by, &bw, &bh);
        if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
        settings_tab = i;
        wm_invalidate_window(w);
        return;
    }

    if (settings_tab == 0) {
        for (i = 0; i < 8; i++) {
            int bx, by, bw, bh, nw, nh;
            screen_btn_rect(w, i, &bx, &by, &bw, &bh);
            if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
            if (i < 7) { nw = SET_DISP_PRESETS[i][0]; nh = SET_DISP_PRESETS[i][1]; }
            else { nw = g_native_w; nh = g_native_h; }
            if (video_set_mode(nw, nh)) {
                g_mode_changed = 1;
                settings_msg("Resolution changed.", "\220\240\247\340\245\350\245\255\250\245\040\250\247\254\245\255\245\255\256\056");
            } else {
                settings_msg("Mode switch failed.", "\215\245\040\343\244\240\253\256\341\354\040\257\245\340\245\252\253\356\347\250\342\354\040\340\245\246\250\254");
            }
            wm_invalidate_window(w);
            return;
        }
    } else if (settings_tab == 1) {
        for (i = 0; i < 3; i++) {
            int bx, by, bw, bh;
            appearance_theme_rect(w, i, &bx, &by, &bw, &bh);
            if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
            wm_set_theme(i);
            if (i == 0) k_strcpy(g_settings_msg, g_kbd_layout ? "\222\245\254\240\072\040\212\253\240\341\341\250\347\245\341\252\240\357" : "Theme: Classic");
            else if (i == 1) k_strcpy(g_settings_msg, g_kbd_layout ? "\222\245\254\240\072\040\222\361\254\255\240\357\040\255\256\347\354" : "Theme: Dark Night");
            else k_strcpy(g_settings_msg, g_kbd_layout ? "\222\245\254\240\072\040\220\245\342\340\256\055\244\250\341\252\245\342\240" : "Theme: Retro Diskette");
            return;
        }
        for (i = 0; i < wm_desktop_color_count(); i++) {
            int bx, by, bw, bh;
            appearance_swatch_rect(w, i, &bx, &by, &bw, &bh);
            if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
            wm_set_desktop_color(i);
            k_strcpy(g_settings_msg, settings_color_name(i));
            return;
        }
    } else {
        for (i = 0; i < 2; i++) {
            int bx, by, bw, bh;
            system_lang_rect(w, i, &bx, &by, &bw, &bh);
            if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
            g_kbd_layout = i;
            k_strcpy(g_settings_msg, g_kbd_layout ? "\237\247\353\252\072\040\220\343\341\341\252\250\251" : "Language: English");
            wm_apply_theme();
            return;
        }
        for (i = 0; i < 3; i++) {
            int bx, by, bw, bh;
            system_sound_rect(w, i, &bx, &by, &bw, &bh);
            if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
            if (i == 0) {
                g_speaker_on = !g_speaker_on;
                if (g_speaker_on) speaker_beep(440, 100); else speaker_off();
                settings_msg(g_speaker_on ? "Speaker: ON" : "Speaker: OFF",
                             g_speaker_on ? "\204\250\255\240\254\250\252\072\040\202\252\253" : "\204\250\255\240\254\250\252\072\040\202\353\252\253");
            } else if (i == 1) {
                if (g_speaker_on) speaker_beep(880, 140); else speaker_off();
                settings_msg("POST beep played.", "POST-\341\250\243\255\240\253\040\257\340\256\250\243\340\240\255");
            } else {
                if (g_speaker_on) speaker_play_boot_melody(); else speaker_off();
                settings_msg("Melody played.", "\214\245\253\256\244\250\357\040\257\340\256\250\243\340\240\255\240");
            }
            wm_invalidate_window(w);
            return;
        }
        for (i = 0; i < 2; i++) {
            int bx, by, bw, bh;
            system_cfg_rect(w, i, &bx, &by, &bw, &bh);
            if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
            if (i == 0) {
                if (config_save()) settings_msg("Saved.", "\221\256\345\340\240\255\245\255\256\056");
                else settings_msg("Save error.", "\216\350\250\241\252\240\040\341\256\345\340\240\255\245\255\250\357");
                wm_invalidate_window(w);
            } else {
                if (config_load()) {
                    settings_msg("Loaded.", "\207\240\243\340\343\246\245\255\256\056");
                    wm_apply_theme();
                } else {
                    settings_msg("Load error.", "\216\350\250\241\252\240\040\247\240\243\340\343\247\252\250");
                    wm_invalidate_window(w);
                }
            }
            return;
        }
    }
}
