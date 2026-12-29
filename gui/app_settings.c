#include "apps.h"
#include "drivers.h"
#include "nw_ui.h"
#include "nw_irq.h"

/* --- Settings control center ---------------------------------------------- */
char g_settings_msg[72] = "Ready";

static const char *tr(const char *en, const char *ru) {
    return g_kbd_layout ? ru : en;
}

static void settings_msg(const char *en, const char *ru) {
    k_strcpy(g_settings_msg, g_kbd_layout ? ru : en);
}

static void settings_lang_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bw = (iw - 36) / 2; *bh = 28;
    if (*bw < 80) *bw = 80;
    *bx = x0 + 12 + i * (*bw + 12);
    *by = y0 + 64;
}

static void settings_theme_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bw = (iw - 48) / 3; *bh = 28;
    if (*bw < 60) *bw = 60;
    *bx = x0 + 12 + i * (*bw + 12);
    *by = y0 + 128;
}

static void settings_display_rect(const Window *w, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bx = x0 + 12; *by = y0 + 188; *bw = iw - 24; *bh = 28;
    if (*bw > 260) *bw = 260;
    if (*bw < 120) *bw = 120;
}

static void settings_sys_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bw = (iw - 48) / 3; *bh = 26;
    if (*bw < 70) *bw = 70;
    *bx = x0 + 12 + i * (*bw + 12);
    *by = y0 + 248;
}

static void settings_cfg_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bw = (iw - 48) / 3; *bh = 26;
    if (*bw < 70) *bw = 70;
    *bx = x0 + 12 + i * (*bw + 12);
    *by = y0 + 304;
}

void draw_settings(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int i;
    char out[96];
    static const char *tn[3] = { "Blue", "Luna", "Hacker" };

    /* Fully clear client area to avoid artifacts after resize/mode change */
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    draw_text_t(x0 + 12, y0 + 12, tr("Settings", "\215\240\341\342\340\256\251\252\250"), 0x93C5FD, 2);
    draw_text_t(x0 + 12, y0 + 34, tr("Control center", "\226\245\255\342\340 \343\257\340\240\242\253\245\255\250\357"), 0x7C8BA6, 1);

    /* Language / keyboard layout */
    draw_text_t(x0 + 12, y0 + 48, tr("Input language:", "\237\247\353\252 \242\242\256\244\240:"), 0xF6C177, 1);
    for (i = 0; i < 2; i++) {
        int bx, by, bw, bh;
        settings_lang_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh,
            i == 0 ? "English (EN)" : "\220\343\341\341\252\250\251 (RU)",
            g_kbd_layout == i);
    }
    out[0] = 0;
    k_append(out, tr("Current: ", "\222\245\252\343\351\250\251: "));
    k_append(out, g_kbd_layout ? "\220\343\341\341\252\250\251" : "English");
    draw_text_t(x0 + 12, y0 + 98, out, 0xD7E0EE, 1);

    /* Theme */
    draw_text_t(x0 + 12, y0 + 112, tr("Theme:", "\222\245\254\240:"), 0xF6C177, 1);
    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        settings_theme_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh, tn[i], g_theme == i);
    }

    /* Display mode */
    draw_text_t(x0 + 12, y0 + 170, tr("Display:", "\235\252\340\240\255:"), 0xF6C177, 1);
    {
        int bx, by, bw, bh;
        settings_display_rect(w, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh,
            tr("Display Settings...", "\215\240\341\342\340\256\251\252\250 \355\252\340\240\255\240..."), 0);
        out[0] = 0;
        k_append(out, "Mode ");
        k_append_uint(out, (uint32_t)g_fb_w);
        k_append_ch(out, 'x');
        k_append_uint(out, (uint32_t)g_fb_h);
        k_append(out, " UI ");
        k_append_uint(out, (uint32_t)g_sw);
        k_append_ch(out, 'x');
        k_append_uint(out, (uint32_t)g_sh);
        draw_text_t(bx + bw + 10, y0 + 198, out, 0xD7E0EE, 1);
    }

    /* System: speaker + screensaver */
    draw_text_t(x0 + 12, y0 + 230, tr("System:", "\221\250\341\342\245\254\240:"), 0xF6C177, 1);
    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        const char *label;
        int active = 0;
        settings_sys_rect(w, i, &bx, &by, &bw, &bh);
        if (i == 0) { label = g_speaker_on ? tr("Speaker: ON", "\207\242\343\252: \202\212\213") : tr("Speaker: OFF", "\207\242\343\252: \202\233\212\213"); active = g_speaker_on; }
        else if (i == 1) { label = tr("Screensaver 20s", "\207\240\341\342\240\242\252\240 20\341"); active = (g_ss_timeout == 20); }
        else { label = tr("Screensaver 60s", "\207\240\341\342\240\242\252\240 60\341"); active = (g_ss_timeout == 60); }
        draw_bevel_button(bx, by, bw, bh, label, active);
    }

    /* Configuration */
    draw_text_t(x0 + 12, y0 + 286, tr("Configuration:", "\212\256\255\344\250\243\343\340\240\346\250\357:"), 0xF6C177, 1);
    for (i = 0; i < 2; i++) {
        int bx, by, bw, bh;
        settings_cfg_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh, i == 0 ? tr("SaveCfg", "\221\256\345\340\240\255\250\342\354") : tr("LoadCfg", "\207\240\243\340\343\247\250\342\354"), 0);
    }
    {
        int bx, by, bw, bh;
        settings_cfg_rect(w, 2, &bx, &by, &bw, &bh);
        draw_text_t(bx, by + 9, g_settings_msg, 0x8FA6C7, 1);
    }

    {
        int hint_y = y0 + ih - 18;
        if (hint_y < y0 + 336) hint_y = y0 + 336;
        draw_text_t(x0 + 12, hint_y,
            tr("Alt+Shift switches language. Changes apply immediately.",
               "Alt+Shift - \257\245\340\245\252\253\356\347\245\255\250\245 \357\247\353\252\240. \210\247\254\245\255\245\255\250\357 \341\340\240\247\343."),
            0x7C8BA6, 1);
    }
}

void handle_settings_click(Window *w, int mx, int my) {
    int i;

    for (i = 0; i < 2; i++) {
        int bx, by, bw, bh;
        settings_lang_rect(w, i, &bx, &by, &bw, &bh);
        if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
        g_kbd_layout = i;
        k_strcpy(g_settings_msg, g_kbd_layout ? "\237\247\353\252: \220\343\341\341\252\250\251" : "Language: English");
        return;
    }

    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        settings_theme_rect(w, i, &bx, &by, &bw, &bh);
        if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
        g_theme = i;
        k_strcpy(g_settings_msg, i == 0 ? "Theme: Blue" : (i == 1 ? "Theme: Luna" : "Theme: Hacker"));
        return;
    }

    {
        int bx, by, bw, bh;
        settings_display_rect(w, &bx, &by, &bw, &bh);
        if (point_in_rect(mx, my, bx, by, bw, bh)) {
            open_app(APP_DISPLAY);
            settings_msg("Display Settings", "\215\240\341\342\340\256\251\252\250 \355\252\340\240\255\240");
            return;
        }
    }

    for (i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        settings_sys_rect(w, i, &bx, &by, &bw, &bh);
        if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
        if (i == 0) {
            g_speaker_on = !g_speaker_on;
            if (g_speaker_on) speaker_beep(440, 100); else speaker_off();
            settings_msg(g_speaker_on ? "Speaker: ON" : "Speaker: OFF",
                         g_speaker_on ? "\207\242\343\252: \202\212\213" : "\207\242\343\252: \202\233\212\213");
        } else if (i == 1) {
            g_ss_timeout = 20;
            settings_msg("Screensaver: 20s", "\207\240\341\342\240\242\252\240 20\341");
        } else {
            g_ss_timeout = 60;
            settings_msg("Screensaver: 60s", "\207\240\341\342\240\242\252\240 60\341");
        }
        return;
    }

    for (i = 0; i < 2; i++) {
        int bx, by, bw, bh;
        settings_cfg_rect(w, i, &bx, &by, &bw, &bh);
        if (!point_in_rect(mx, my, bx, by, bw, bh)) continue;
        if (i == 0) {
            if (config_save()) settings_msg("Saved.", "\221\256\345\340\240\255\245\255\256");
            else settings_msg("Save err", "\216\350\250\241\252\240 \341\256\345\340\240\255\245\255\250\357");
        } else {
            if (config_load()) settings_msg("Loaded.", "\207\240\243\340\343\246\245\255\256");
            else settings_msg("Load err", "\216\350\250\241\252\240 \247\240\243\340\343\247\252\250");
        }
        return;
    }
}
