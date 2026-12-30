#include <stdint.h>
#include <stddef.h>
#include "desktop.h"
#include "apps.h"
#include "font.h"
#include "drivers.h"
#include "mem.h"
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
int g_tray_hover = -1;
int g_ctx_open = 0, g_ctx_x = 0, g_ctx_y = 0, g_ctx_hover = -1;
uint32_t g_last_input_tick = 0;
uint8_t g_ss_mode = 0; /* 0 stars, 1 matrix */
uint16_t g_ss_timeout = 20; /* seconds */
int g_mode_changed = 0;
int g_exit_to_menu = 0;
int g_theme = 0; /* 0 Classic, 1 Dark Night, 2 Retro Diskette */
int g_desktop_color = -1; /* -1 = theme default, 0..5 = explicit preset */
uint8_t g_speaker_on = 1; /* PC Speaker state */

/* Desktop background presets: top/bottom gradient stops. */
static const uint32_t g_desktop_top[6] = {
    0x0B1B36u, 0x05070Bu, 0x4A4A2Eu, 0x07232Au, 0x2A1420u, 0x0A1F16u
};
static const uint32_t g_desktop_bot[6] = {
    0x134566u, 0x1B2230u, 0x8A8560u, 0x14505Au, 0x7A3B2Eu, 0x1F4A2Eu
};

static const WmThemePalette g_theme_palettes[3] = {
    /* 0: Classic - current light blue/silver desktop chrome */
    {
        .win_frame = 0xAEB8CAu, .win_frame_i = 0x9AA4B6u,
        .title_f0 = 0x143A78u, .title_f1 = 0x2B66C4u, .title_f2 = 0x5B9CECu,
        .title_i0 = 0x5C687Cu, .title_i1 = 0x748095u, .title_i2 = 0x8A95A8u,
        .title_fg = 0xFFFFFFu, .title_fg_i = 0xE5E7EBu,
        .title_gloss_f = 0xBFD8FFu, .title_gloss_i = 0x9AA6B8u,
        .win_hi = 0xF3F6FBu, .win_lo = 0x5A6578u, .win_inset = 0x7A869Au,
        .content_hi = 0x6E7A8Eu, .content_lo = 0xF3F6FBu,
        .shadow1 = 0x04070Cu, .shadow2 = 0x070C14u, .shadow3 = 0x0B1320u,
        .shadow_i1 = 0x0A0F17u, .shadow_i2 = 0x0E1622u,
        .btn_face = 0xD8DCE6u, .btn_face_hov = 0xC9D7EEu,
        .btn_hi = 0xFBFCFFu, .btn_hi_hov = 0xFFFFFFu,
        .btn_lo = 0x7A869Au, .btn_lo_hov = 0x6B7280u,
        .btn_icon = 0x1F2937u, .btn_icon_hov = 0x0F172Au,

        .content_bg = 0x0F1B2Eu, .content_panel = 0x172A44u, .content_panel_alt = 0x132238u,
        .content_text = 0xD7E0EEu, .content_dim = 0x8FA6C7u, .content_accent = 0x93C5FDu,
        .content_border = 0x334A6Eu, .content_line = 0x2A3D58u,
        .ctrl_face = 0xC0C0C0u, .ctrl_hi = 0xFFFFFFu, .ctrl_lo = 0x404040u, .ctrl_text = 0x101010u,
        .ctrl_sel = 0x1D4ED8u, .ctrl_sel_border = 0x93C5FDu, .ctrl_sel_text = 0xFFFFFFu,

        .panel_bg = 0xC8CEDA, .panel_hi = 0xF6F8FCu, .panel_lo = 0x6B7688u,
        .start_btn = 0xD6DBE6u, .start_btn_open = 0xBFC7D8u,
        .start_btn_hi = 0xFBFCFFu, .start_btn_open_hi = 0x7A869Bu,
        .start_btn_lo = 0x6E7A8Eu, .start_btn_open_lo = 0xF4F7FBu,
        .start_btn_text = 0x111827u,
        .start_dot = { 0x1E40AFu, 0x3B82F6u, 0x60A5FAu, 0x1D4ED8u },
        .task_btn = 0xDDE3EEu, .task_btn_active = 0xB9C4D8u, .task_btn_min = 0xD3D9E5u,
        .task_hi = 0xFBFCFFu, .task_hi_active = 0x6E7A8Eu, .task_hi_min = 0xFBFCFFu,
        .task_lo = 0x7C889Cu, .task_lo_active = 0xF4F7FBu, .task_lo_min = 0x8A95A8u,
        .task_fg = 0x1F2937u, .task_fg_active = 0x0F172Au, .task_fg_min = 0x5B6678u,
        .task_inner_hi = 0x8A95A8u, .task_inner_lo = 0xE8EDF6u,
        .tray_bg = 0xC4CBD8u, .tray_hi = 0x7A869Bu, .tray_lo = 0xF4F7FBu, .tray_fg = 0x111827u,
        .tray_hov_bg = 0xDCE3F0u, .tray_hov_border = 0x93C5FDu, .tray_bar_bg = 0xE2E8F0u,
        .tray_online = 0x15803Du, .tray_offline = 0xB91C1Cu,

        .sm_bg = 0x071B3Au, .sm_border = 0x6FA3E8u,
        .sm_hdr_top = 0x2E6FD6u, .sm_hdr_bot = 0x1E56B8u,
        .sm_hdr_hi = 0x8FBEFFu, .sm_hdr_lo = 0x0B2E66u,
        .sm_left_bg = 0xF6F8FCu, .sm_right_bg = 0xD7E6F8u, .sm_sep = 0x9CB7DDu,
        .sm_group_text = 0x1F3F6Au, .sm_text_l = 0x111827u, .sm_text_r = 0x163A66u,
        .sm_hov = 0x2E62B8u, .sm_hov_hi = 0x3E74CCu,
        .sm_hov_border = 0x9FC2F5u, .sm_hov_accent = 0x7DD3FCu, .sm_hov_text = 0xFFFFFFu,
        .sm_line_l = 0xC7D5EAu, .sm_line_r = 0xAFC6E4u,
        .sm_foot_top = 0x2D6BD0u, .sm_foot_bot = 0x1A4FA8u,
        .sm_foot_hi = 0x7FB2F0u, .sm_foot_text = 0xE8F2FFu,
        .sm_action = 0x2E67C5u, .sm_action_hov = 0x3F86E3u,
        .sm_action_hi = 0xB8D6FFu, .sm_action_lo = 0x0F3E86u,
        .sm_lock = 0x247894u, .sm_lock_hov = 0x2FA8C8u,
        .sm_lock_hi = 0xC8F2FFu, .sm_lock_lo = 0x0B3D4Eu,
        .sm_power = 0xC84A3Au, .sm_power_hov = 0xE05243u,
        .sm_power_hi = 0xFFD0C8u, .sm_power_lo = 0x7A1F16u,

        .ctx_bg = 0xF3F5F9u, .ctx_border = 0x334155u, .ctx_hi = 0xFFFFFFu, .ctx_lo = 0x8A95A8u,
        .ctx_text = 0x111827u, .ctx_sel = 0x2E62B8u, .ctx_sel_text = 0xFFFFFFu, .ctx_danger = 0xC84A3Au,
        .tip_bg = 0x0F172Au, .tip_border = 0x60A5FAu, .tip_hi = 0x93C5FDu, .tip_text = 0xE2E8F0u,
        .icon_bg = 0x0F1B2Eu, .icon_border = 0x334A6Eu, .icon_hi = 0xFFFFFFu, .icon_lo = 0x000000u,
        .icon_text = 0xF5F8FCu, .icon_outline = 0x06101Eu,
        .wall_hill = 0xDDEEFFu, .wall_hill_hi = 0xFFFFFFu, .wall_wire = 0x35516Bu,
        .wall_greet = 0xFFE38Au, .wall_subgreet = 0xB9D7F2u,
        .wall_tree_a = 0x15803Du, .wall_tree_b = 0x1EA354u,
        .wall_snow1 = 0xFFFFFFu, .wall_snow2 = 0xD7ECFFu, .wall_snow3 = 0xA9D4FFu
    },
    /* 1: Dark Night - dark graphite windows and panel */
    {
        .win_frame = 0x3A404Du, .win_frame_i = 0x252A33u,
        .title_f0 = 0x151922u, .title_f1 = 0x2B3342u, .title_f2 = 0x4A566Cu,
        .title_i0 = 0x11151Cu, .title_i1 = 0x1B202Au, .title_i2 = 0x2A303Cu,
        .title_fg = 0xF1F5F9u, .title_fg_i = 0x94A3B8u,
        .title_gloss_f = 0x64748Bu, .title_gloss_i = 0x3A404Du,
        .win_hi = 0x6B7688u, .win_lo = 0x0B0E14u, .win_inset = 0x2A303Cu,
        .content_hi = 0x11151Cu, .content_lo = 0x3A404Du,
        .shadow1 = 0x000000u, .shadow2 = 0x020304u, .shadow3 = 0x05070Au,
        .shadow_i1 = 0x020304u, .shadow_i2 = 0x04060Au,
        .btn_face = 0x2A303Cu, .btn_face_hov = 0x394253u,
        .btn_hi = 0x4B5563u, .btn_hi_hov = 0x64748Bu,
        .btn_lo = 0x11151Cu, .btn_lo_hov = 0x0B0E14u,
        .btn_icon = 0xE2E8F0u, .btn_icon_hov = 0xFFFFFFu,

        .content_bg = 0x11151Cu, .content_panel = 0x1A212Cu, .content_panel_alt = 0x151B24u,
        .content_text = 0xE2E8F0u, .content_dim = 0x94A3B8u, .content_accent = 0x60A5FAu,
        .content_border = 0x3A4455u, .content_line = 0x2A303Cu,
        .ctrl_face = 0x2A303Cu, .ctrl_hi = 0x4B5563u, .ctrl_lo = 0x11151Cu, .ctrl_text = 0xE2E8F0u,
        .ctrl_sel = 0x2563EBu, .ctrl_sel_border = 0x93C5FDu, .ctrl_sel_text = 0xFFFFFFu,

        .panel_bg = 0x161A22u, .panel_hi = 0x3A4252u, .panel_lo = 0x07090Du,
        .start_btn = 0x232A36u, .start_btn_open = 0x2F3848u,
        .start_btn_hi = 0x4B5563u, .start_btn_open_hi = 0x141923u,
        .start_btn_lo = 0x0B0E14u, .start_btn_open_lo = 0x4B5563u,
        .start_btn_text = 0xF1F5F9u,
        .start_dot = { 0x60A5FAu, 0x3B82F6u, 0x93C5FDu, 0x2563EBu },
        .task_btn = 0x242B36u, .task_btn_active = 0x344055u, .task_btn_min = 0x1C222Cu,
        .task_hi = 0x3C4657u, .task_hi_active = 0x5A6880u, .task_hi_min = 0x343D4Du,
        .task_lo = 0x0B0E14u, .task_lo_active = 0x0B0E14u, .task_lo_min = 0x0B0E14u,
        .task_fg = 0xCBD5E1u, .task_fg_active = 0xFFFFFFu, .task_fg_min = 0x64748Bu,
        .task_inner_hi = 0x5A6880u, .task_inner_lo = 0x1F2632u,
        .tray_bg = 0x1D232Du, .tray_hi = 0x3A4455u, .tray_lo = 0x0B0E14u, .tray_fg = 0xE2E8F0u,
        .tray_hov_bg = 0x2B3443u, .tray_hov_border = 0x60A5FAu, .tray_bar_bg = 0x0B0E14u,
        .tray_online = 0x86EFACu, .tray_offline = 0xFCA5A5u,

        .sm_bg = 0x0D1015u, .sm_border = 0x4B5563u,
        .sm_hdr_top = 0x273142u, .sm_hdr_bot = 0x171D27u,
        .sm_hdr_hi = 0x596579u, .sm_hdr_lo = 0x080B10u,
        .sm_left_bg = 0x161B24u, .sm_right_bg = 0x11151Cu, .sm_sep = 0x2A303Cu,
        .sm_group_text = 0x93C5FDu, .sm_text_l = 0xE2E8F0u, .sm_text_r = 0xCBD5E1u,
        .sm_hov = 0x2B4A7Au, .sm_hov_hi = 0x365C92u,
        .sm_hov_border = 0x60A5FAu, .sm_hov_accent = 0x38BDF8u, .sm_hov_text = 0xFFFFFFu,
        .sm_line_l = 0x2A303Cu, .sm_line_r = 0x2A303Cu,
        .sm_foot_top = 0x1E2633u, .sm_foot_bot = 0x11151Cu,
        .sm_foot_hi = 0x3C4657u, .sm_foot_text = 0xE2E8F0u,
        .sm_action = 0x284B82u, .sm_action_hov = 0x3462A8u,
        .sm_action_hi = 0x93C5FDu, .sm_action_lo = 0x10213Du,
        .sm_lock = 0x1F4F5Cu, .sm_lock_hov = 0x2A6B7Au,
        .sm_lock_hi = 0x7DD3FCu, .sm_lock_lo = 0x0B2730u,
        .sm_power = 0xA33A32u, .sm_power_hov = 0xC24A40u,
        .sm_power_hi = 0xFFB4ACu, .sm_power_lo = 0x4A1410u,

        .ctx_bg = 0x1A212Cu, .ctx_border = 0x3A4455u, .ctx_hi = 0x4B5563u, .ctx_lo = 0x0B0E14u,
        .ctx_text = 0xE2E8F0u, .ctx_sel = 0x2563EBu, .ctx_sel_text = 0xFFFFFFu, .ctx_danger = 0xA33A32u,
        .tip_bg = 0x11151Cu, .tip_border = 0x60A5FAu, .tip_hi = 0x93C5FDu, .tip_text = 0xE2E8F0u,
        .icon_bg = 0x1A212Cu, .icon_border = 0x3A4455u, .icon_hi = 0x4B5563u, .icon_lo = 0x0B0E14u,
        .icon_text = 0xE2E8F0u, .icon_outline = 0x05070Bu,
        .wall_hill = 0x1B2230u, .wall_hill_hi = 0x2F3A4Du, .wall_wire = 0x2A303Cu,
        .wall_greet = 0x93C5FDu, .wall_subgreet = 0x64748Bu,
        .wall_tree_a = 0x1F5A3Au, .wall_tree_b = 0x2A7350u,
        .wall_snow1 = 0xE2E8F0u, .wall_snow2 = 0x94A3B8u, .wall_snow3 = 0x64748Bu
    },
    /* 2: Retro Diskette - warm beige and olive tones */
    {
        .win_frame = 0xC2B893u, .win_frame_i = 0xA9A07Eu,
        .title_f0 = 0x4E5232u, .title_f1 = 0x6F7448u, .title_f2 = 0x8F9460u,
        .title_i0 = 0x6B674Cu, .title_i1 = 0x7E7A5Cu, .title_i2 = 0x96906Eu,
        .title_fg = 0xFFF7DCu, .title_fg_i = 0xDDD4B4u,
        .title_gloss_f = 0xB8BC8Eu, .title_gloss_i = 0xB0A988u,
        .win_hi = 0xEFE7CFu, .win_lo = 0x5C583Eu, .win_inset = 0x7C7659u,
        .content_hi = 0x5C583Eu, .content_lo = 0xEFE7CFu,
        .shadow1 = 0x1A190Fu, .shadow2 = 0x242216u, .shadow3 = 0x2E2B1Du,
        .shadow_i1 = 0x242216u, .shadow_i2 = 0x2E2B1Du,
        .btn_face = 0xC8BE98u, .btn_face_hov = 0xD8CFA8u,
        .btn_hi = 0xF5EED8u, .btn_hi_hov = 0xFFF9E8u,
        .btn_lo = 0x7C7659u, .btn_lo_hov = 0x5C583Eu,
        .btn_icon = 0x2B2A1Eu, .btn_icon_hov = 0x15140Du,

        .content_bg = 0xCFC5A0u, .content_panel = 0xDCD3AFu, .content_panel_alt = 0xC8BE98u,
        .content_text = 0x26251Au, .content_dim = 0x5A563Eu, .content_accent = 0x4E5232u,
        .content_border = 0x7C7659u, .content_line = 0x9A9270u,
        .ctrl_face = 0xC8BE98u, .ctrl_hi = 0xF5EED8u, .ctrl_lo = 0x7C7659u, .ctrl_text = 0x26251Au,
        .ctrl_sel = 0x6F7448u, .ctrl_sel_border = 0xE8DFC0u, .ctrl_sel_text = 0xFFF7DCu,

        .panel_bg = 0xB8AE8Au, .panel_hi = 0xE8DFC0u, .panel_lo = 0x5E5A3Eu,
        .start_btn = 0xCFC49Eu, .start_btn_open = 0xAFA47Fu,
        .start_btn_hi = 0xF5EED8u, .start_btn_open_hi = 0x5C583Eu,
        .start_btn_lo = 0x5C583Eu, .start_btn_open_lo = 0xEFE7CFu,
        .start_btn_text = 0x2B2A1Eu,
        .start_dot = { 0x4E5232u, 0x6F7448u, 0x8F9460u, 0x3F4228u },
        .task_btn = 0xCCC3A0u, .task_btn_active = 0xA69D78u, .task_btn_min = 0xC2B893u,
        .task_hi = 0xF5EED8u, .task_hi_active = 0x5E5A3Eu, .task_hi_min = 0xEFE7CFu,
        .task_lo = 0x7C7659u, .task_lo_active = 0xEFE7CFu, .task_lo_min = 0x7C7659u,
        .task_fg = 0x2B2A1Eu, .task_fg_active = 0x1C1B12u, .task_fg_min = 0x5C583Eu,
        .task_inner_hi = 0x5E5A3Eu, .task_inner_lo = 0xEFE7CFu,
        .tray_bg = 0xC4BA92u, .tray_hi = 0xEFE7CFu, .tray_lo = 0x7C7659u, .tray_fg = 0x26251Au,
        .tray_hov_bg = 0xD8CFA8u, .tray_hov_border = 0x6F7448u, .tray_bar_bg = 0x8A8560u,
        .tray_online = 0x2F6B2Fu, .tray_offline = 0xA33A2Au,

        .sm_bg = 0x3B3A24u, .sm_border = 0xA89F76u,
        .sm_hdr_top = 0x6E7348u, .sm_hdr_bot = 0x4A4E30u,
        .sm_hdr_hi = 0xB8B98Au, .sm_hdr_lo = 0x2C2D18u,
        .sm_left_bg = 0xD8CFA8u, .sm_right_bg = 0xC4BA92u, .sm_sep = 0x8F8664u,
        .sm_group_text = 0x3A3A22u, .sm_text_l = 0x26251Au, .sm_text_r = 0x2C2B1Cu,
        .sm_hov = 0x6F7448u, .sm_hov_hi = 0x858A58u,
        .sm_hov_border = 0xD8CFA8u, .sm_hov_accent = 0xE8D28Au, .sm_hov_text = 0xFFF7DCu,
        .sm_line_l = 0x9A9270u, .sm_line_r = 0x8F8664u,
        .sm_foot_top = 0x5C603Cu, .sm_foot_bot = 0x3F4228u,
        .sm_foot_hi = 0xA8AC7Cu, .sm_foot_text = 0xFFF7DCu,
        .sm_action = 0x5A603Au, .sm_action_hov = 0x72784Au,
        .sm_action_hi = 0xC8CC9Cu, .sm_action_lo = 0x2A2C18u,
        .sm_lock = 0x4E6A66u, .sm_lock_hov = 0x62817Cu,
        .sm_lock_hi = 0xB8D8D0u, .sm_lock_lo = 0x243632u,
        .sm_power = 0xA14A3Au, .sm_power_hov = 0xB95A46u,
        .sm_power_hi = 0xFFC8B8u, .sm_power_lo = 0x4E1E16u,

        .ctx_bg = 0xD8CFA8u, .ctx_border = 0x5C583Eu, .ctx_hi = 0xF5EED8u, .ctx_lo = 0x7C7659u,
        .ctx_text = 0x26251Au, .ctx_sel = 0x6F7448u, .ctx_sel_text = 0xFFF7DCu, .ctx_danger = 0xA14A3Au,
        .tip_bg = 0x2F2E1Eu, .tip_border = 0xD8CFA8u, .tip_hi = 0xF5EED8u, .tip_text = 0xF5EED8u,
        .icon_bg = 0x3F4228u, .icon_border = 0xA89F76u, .icon_hi = 0xF5EED8u, .icon_lo = 0x1C1B12u,
        .icon_text = 0xFFF7DCu, .icon_outline = 0x1C1B12u,
        .wall_hill = 0xD8CFA8u, .wall_hill_hi = 0xF5EED8u, .wall_wire = 0x3A3A22u,
        .wall_greet = 0xFFF0B0u, .wall_subgreet = 0xE8DFC0u,
        .wall_tree_a = 0x4E5232u, .wall_tree_b = 0x6F7448u,
        .wall_snow1 = 0xFFF9E8u, .wall_snow2 = 0xE8DFC0u, .wall_snow3 = 0xD8CFA8u
    }
};

const WmThemePalette *wm_theme(void) {
    int t = g_theme;
    if (t < 0 || t > 2) t = 0;
    return &g_theme_palettes[t];
}

void wm_apply_theme(void) {
    dirty_add_full();
}

void wm_set_theme(int theme) {
    if (theme < 0 || theme > 2) return;
    g_theme = theme;
    g_desktop_color = -1;
    dirty_add_full();
}

int wm_desktop_color_count(void) { return 6; }

int wm_desktop_color_index(void) {
    if (g_desktop_color >= 0 && g_desktop_color < 6) return g_desktop_color;
    if (g_theme >= 0 && g_theme < 3) return g_theme;
    return 0;
}

uint32_t wm_desktop_swatch(int idx) {
    if (idx < 0 || idx >= 6) idx = 0;
    return g_desktop_bot[idx];
}

void wm_desktop_gradient(uint32_t *top, uint32_t *bottom) {
    int idx = wm_desktop_color_index();
    if (top) *top = g_desktop_top[idx];
    if (bottom) *bottom = g_desktop_bot[idx];
}

void wm_set_desktop_color(int idx) {
    if (idx < 0 || idx >= 6) return;
    g_desktop_color = idx;
    dirty_add_full();
}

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
    const WmThemePalette *t = wm_theme();
    if (active) {
        fill_rect(x, y, w, h, t->ctrl_sel);
        draw_rect(x, y, w, h, t->ctrl_sel_border);
        draw_text_t(x + (w - k_strlen(label) * 8) / 2, y + (h - 8) / 2, label, t->ctrl_sel_text, 1);
    } else {
        fill_rect(x, y, w, h, t->ctrl_face);
        fill_rect(x, y, w, 2, t->ctrl_hi);
        fill_rect(x, y, 2, h, t->ctrl_hi);
        fill_rect(x, y + h - 2, w, 2, t->ctrl_lo);
        fill_rect(x + w - 2, y, 2, h, t->ctrl_lo);
        draw_rect(x, y, w, h, 0x000000);
        draw_text_t(x + (w - k_strlen(label) * 8) / 2, y + (h - 8) / 2, label, t->ctrl_text, 1);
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
    dirty_add_logical(w->x, w->y, w->w + 10, w->h + 10);
}

void wm_invalidate_window_title(const Window *w) {
    if (!w || !w->used) return;
    dirty_add_logical(w->x, w->y, w->w + 10, TITLE_H + 10);
}

void wm_invalidate_taskbar(void) {
    dirty_add_logical(0, g_sh - 64, g_sw, 64);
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

static uint32_t wm_lerp_color(uint32_t a, uint32_t b, int num, int den) {
    int ar, ag, ab, br, bg, bb, r, g, bl;
    if (den <= 0) den = 1;
    ar = (int)((a >> 16) & 0xFFu); ag = (int)((a >> 8) & 0xFFu); ab = (int)(a & 0xFFu);
    br = (int)((b >> 16) & 0xFFu); bg = (int)((b >> 8) & 0xFFu); bb = (int)(b & 0xFFu);
    r  = ar + ((br - ar) * num) / den;
    g  = ag + ((bg - ag) * num) / den;
    bl = ab + ((bb - ab) * num) / den;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (bl < 0) bl = 0; if (bl > 255) bl = 255;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

void draw_window_frame(const Window *w, int idx) {
    const WmThemePalette *t = wm_theme();
    int focused = (idx == g_focus);
    uint32_t frame = focused ? t->win_frame : t->win_frame_i;
    uint32_t g0, g1, g2;
    uint32_t title_fg = focused ? t->title_fg : t->title_fg_i;
    uint32_t accent = app_accent(w->type);
    int xc, xm, xn, by, i, tw;
    if (focused) { g0 = t->title_f0; g1 = t->title_f1; g2 = t->title_f2; }
    else { g0 = t->title_i0; g1 = t->title_i1; g2 = t->title_i2; }
    /* soft layered shadow (stronger for the active window) */
    if (focused) {
        fill_rect(w->x + 6, w->y + 7, w->w, w->h, t->shadow1);
        fill_rect(w->x + 4, w->y + 5, w->w, w->h, t->shadow2);
        fill_rect(w->x + 2, w->y + 3, w->w, w->h, t->shadow3);
    } else {
        fill_rect(w->x + 4, w->y + 5, w->w, w->h, t->shadow_i1);
        fill_rect(w->x + 2, w->y + 3, w->w, w->h, t->shadow_i2);
    }
    fill_rect(w->x, w->y, w->w, w->h, frame);
    draw_bevel_edge(w->x, w->y, w->w, w->h, t->win_hi, t->win_lo);
    draw_rect(w->x + 2, w->y + 2, w->w - 4, w->h - 4, t->win_inset);
    /* title bar: smooth three-stop horizontal gradient */
    tw = w->w - 6;
    for (i = 0; i < tw; i++) {
        uint32_t c;
        if (tw <= 2) c = g1;
        else if (i < tw / 2) c = wm_lerp_color(g0, g1, i, tw / 2);
        else c = wm_lerp_color(g1, g2, i - tw / 2, tw - 1 - tw / 2);
        fill_rect(w->x + 3 + i, w->y + 3, 1, TITLE_H - 2, c);
    }
    /* glossy top highlight and title-bar bottom line */
    fill_rect(w->x + 3, w->y + 3, w->w - 6, 1, focused ? t->title_gloss_f : t->title_gloss_i);
    fill_rect(w->x + 3, w->y + TITLE_H, w->w - 6, 1, t->win_hi);
    /* app badge */
    fill_rect(w->x + 8, w->y + 7, 12, 12, accent);
    draw_bevel_edge(w->x + 8, w->y + 7, 12, 12, t->win_hi, t->content_border);
    fill_rect(w->x + 11, w->y + 10, 6, 6, (focused ? g1 : t->win_inset));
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
    draw_bevel_edge(w->x + 3, w->y + TITLE_H + 1, w->w - 6, w->h - TITLE_H - 4, t->content_hi, t->content_lo);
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
            bg = hov ? t->btn_face_hov : t->btn_face;
            light = hov ? t->btn_hi_hov : t->btn_hi;
            dark = hov ? t->btn_lo_hov : t->btn_lo;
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
        uint32_t ic = (g_hover_max == idx) ? t->btn_icon_hov : t->btn_icon;
        if (w->maximized) {
            draw_rect(xm + 5, by + 4, 7, 6, ic);
            draw_rect(xm + 7, by + 7, 7, 6, ic);
        } else {
            draw_rect(xm + 5, by + 5, 8, 8, ic);
            fill_rect(xm + 6, by + 6, 6, 1, ic);
        }
    }
    /* minimize icon */
    fill_rect(xn + 5, by + 12, 8, 2, (g_hover_min == idx) ? t->btn_icon_hov : t->btn_icon);
}

/* -------------------------------------------------------------------------- */
/* Start menu and taskbar (GUI chrome)                                        */
/* -------------------------------------------------------------------------- */

const int SM_L_APP[SM_L] = { APP_TERMINAL, APP_NOTEPAD, APP_PAINT, APP_CALC, APP_MINES, APP_HEXVIEW, APP_HELP, APP_WELCOME, APP_BROWSER };
static const char *const SM_L_LBL[SM_L] = { "Terminal", "Notepad", "Paint", "Calculator", "Minesweeper", "HexView", "Help", "Welcome", "Browser" };
const int SM_R_APP[SM_R] = { APP_NWFS, APP_FILES, APP_DISPLAY, APP_SETTINGS, APP_DEVICES, APP_MONITOR };
static const char *const SM_R_LBL[SM_R] = { "NWFS Explorer", "Floppy A:", "Display", "Settings", "Devices", "Monitor" };

#define SM_HDR_H  44
#define SM_PAD     8
#define SM_GRP_H  18
#define SM_ROW_H  28
#define SM_FOOT_H 56
#define TRAY_W   292

int start_menu_w(void) { return 400; }
int start_menu_h(void) { return SM_HDR_H + SM_PAD + SM_GRP_H + SM_L * SM_ROW_H + SM_PAD + SM_FOOT_H; }
int start_menu_x(void) { return 6; }
int start_menu_y(void) { return g_sh - 36 - 4 - start_menu_h(); }

static void wm_str_cat(char *dst, const char *src) {
    k_strcpy(dst + k_strlen(dst), src);
}
static void wm_str_cat_u32(char *dst, uint32_t v) {
    char tmp[12];
    k_utoa(v, tmp);
    wm_str_cat(dst, tmp);
}

/* Compact 16x16 colour icons used in the Start menu and power bar. */
static void draw_start_icon(int kind, int x, int y, int hov) {
    uint32_t bg = 0x334155, bd = 0x94A3B8, fg = 0xFFFFFF;
    switch (kind) {
        case 0:  bg = 0x0F172A; bd = 0x22C55E; fg = 0x4ADE80; break; /* Terminal */
        case 1:  bg = 0xFDE68A; bd = 0xB45309; fg = 0x78350F; break; /* Notepad */
        case 2:  bg = 0xEC4899; bd = 0xF9A8D4; break;                /* Paint */
        case 3:  bg = 0xE2E8F0; bd = 0x475569; fg = 0x0F172A; break; /* Calculator */
        case 4:  bg = 0xB91C1C; bd = 0xFCA5A5; break;                /* Minesweeper */
        case 5:  bg = 0x6D28D9; bd = 0xC4B5FD; break;                /* HexView */
        case 6:  bg = 0x1D4ED8; bd = 0x93C5FD; break;                /* Help */
        case 7:  bg = 0x0369A1; bd = 0x7DD3FC; break;                /* Welcome */
        case 8:  bg = 0x0F766E; bd = 0x5EEAD4; break;                /* Browser */
        case 9:  bg = 0x2563EB; bd = 0xBFDBFE; break;                /* NWFS Explorer */
        case 10: bg = 0x1D4ED8; bd = 0x93C5FD; break;                /* Floppy A: */
        case 11: bg = 0x475569; bd = 0xCBD5E1; break;                /* Display */
        case 12: bg = 0x64748B; bd = 0xE2E8F0; break;                /* Settings */
        case 13: bg = 0x7C3AED; bd = 0xDDD6FE; break;                /* Devices */
        case 14: bg = 0x0F766E; bd = 0x5EEAD4; break;                /* Monitor */
        case 15: bg = 0xD97706; bd = 0xFDE68A; break;                /* Lock */
        case 16: bg = 0x2563EB; bd = 0xBFDBFE; break;                /* Reboot */
        default: bg = 0xDC2626; bd = 0xFCA5A5; break;                /* Power Off */
    }
    if (hov) bd = 0xFFFFFF;
    fill_rect(x, y, 16, 16, bg);
    draw_rect(x, y, 16, 16, bd);
    fill_rect(x + 1, y + 1, 14, 1, bd);
    switch (kind) {
        case 0:
            draw_text_t(x + 5, y + 4, ">", fg, 1);
            break;
        case 1:
            fill_rect(x + 4, y + 5, 8, 1, fg);
            fill_rect(x + 4, y + 8, 8, 1, fg);
            fill_rect(x + 4, y + 11, 6, 1, fg);
            break;
        case 2:
            fill_rect(x + 4, y + 4, 3, 3, 0xFFFFFF);
            fill_rect(x + 9, y + 4, 3, 3, 0xFDE047);
            fill_rect(x + 4, y + 9, 3, 3, 0x60A5FA);
            fill_rect(x + 9, y + 9, 3, 3, 0x4ADE80);
            break;
        case 3:
            draw_text_t(x + 4, y + 4, "+", fg, 1);
            break;
        case 4:
            draw_text_t(x + 4, y + 4, "*", fg, 1);
            break;
        case 5:
            draw_text_t(x + 4, y + 4, "H", fg, 1);
            break;
        case 6:
            draw_text_t(x + 4, y + 4, "?", fg, 1);
            break;
        case 7:
            draw_text_t(x + 4, y + 4, "*", fg, 1);
            break;
        case 8:
            draw_rect(x + 3, y + 3, 10, 10, 0x99F6E4);
            fill_rect(x + 7, y + 3, 2, 10, 0x5EEAD4);
            fill_rect(x + 3, y + 7, 10, 2, 0x5EEAD4);
            break;
        case 9:
            fill_rect(x + 3, y + 5, 10, 7, 0xFDE68A);
            fill_rect(x + 3, y + 3, 5, 3, 0xFDE68A);
            draw_rect(x + 3, y + 5, 10, 7, 0x92400E);
            break;
        case 10:
            fill_rect(x + 3, y + 3, 10, 10, 0xF8FAFC);
            fill_rect(x + 5, y + 3, 6, 4, 0x1E3A8A);
            fill_rect(x + 5, y + 9, 6, 3, 0x94A3B8);
            break;
        case 11:
            fill_rect(x + 3, y + 4, 10, 7, 0x38BDF8);
            fill_rect(x + 5, y + 12, 6, 2, 0xE2E8F0);
            fill_rect(x + 7, y + 11, 2, 2, 0xE2E8F0);
            break;
        case 12:
            fill_rect(x + 4, y + 7, 8, 2, 0xF8FAFC);
            fill_rect(x + 7, y + 4, 2, 8, 0xF8FAFC);
            fill_rect(x + 6, y + 6, 4, 4, bg);
            break;
        case 13:
            fill_rect(x + 5, y + 4, 6, 8, 0xEDE9FE);
            fill_rect(x + 4, y + 3, 8, 1, 0xCBD5E1);
            fill_rect(x + 4, y + 12, 8, 1, 0xCBD5E1);
            fill_rect(x + 6, y + 6, 4, 4, bg);
            break;
        case 14:
            fill_rect(x + 4, y + 9, 2, 4, 0xFDE047);
            fill_rect(x + 7, y + 6, 2, 7, 0x4ADE80);
            fill_rect(x + 10, y + 4, 2, 9, 0x60A5FA);
            break;
        case 15:
            draw_rect(x + 5, y + 3, 6, 6, 0xFDE68A);
            fill_rect(x + 4, y + 8, 8, 5, 0xFEF3C7);
            fill_rect(x + 7, y + 10, 2, 2, 0x92400E);
            break;
        case 16:
            draw_rect(x + 4, y + 4, 8, 8, 0xE0F2FE);
            fill_rect(x + 6, y + 6, 4, 4, bg);
            fill_rect(x + 9, y + 3, 3, 3, 0xFFFFFF);
            break;
        default:
            draw_rect(x + 4, y + 5, 8, 8, 0xFFFFFF);
            fill_rect(x + 6, y + 7, 4, 4, bg);
            fill_rect(x + 7, y + 3, 2, 5, 0xFFFFFF);
            fill_rect(x + 7, y + 5, 2, 2, bg);
            break;
    }
}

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
    if (item == SM_L + SM_R + 1) { /* Power Off */
        g_start_open = 0; g_start_hover = -1;
        system_poweroff();
    }
}

int start_item_at(int mx, int my) {
    int x = start_menu_x(), y = start_menu_y(), w = start_menu_w(), h = start_menu_h();
    int iy, i, lw, rw, rx, by, bby, sb, rb, lb;
    if (!g_start_open) return -1;
    if (!point_in_rect(mx, my, x, y, w, h)) return -1;
    lw = 200; rw = w - lw; rx = x + lw;
    iy = y + SM_HDR_H + SM_PAD + SM_GRP_H;
    for (i = 0; i < SM_L; i++) {
        if (point_in_rect(mx, my, x + 6, iy, lw - 12, SM_ROW_H - 2)) return i;
        iy += SM_ROW_H;
    }
    iy = y + SM_HDR_H + SM_PAD + SM_GRP_H;
    for (i = 0; i < SM_R; i++) {
        if (point_in_rect(mx, my, rx + 6, iy, rw - 12, SM_ROW_H - 2)) return SM_L + i;
        iy += SM_ROW_H;
    }
    by = y + h - SM_FOOT_H;
    bby = by + 22;
    sb = x + w - 10 - 112;
    rb = sb - 8 - 104;
    lb = rb - 8 - 78;
    if (point_in_rect(mx, my, lb, bby, 78, 28)) return SM_L + SM_R + 2; /* Lock */
    if (point_in_rect(mx, my, rb, bby, 104, 28)) return SM_L + SM_R;    /* Reboot */
    if (point_in_rect(mx, my, sb, bby, 112, 28)) return SM_L + SM_R + 1; /* Power Off */
    return -2;
}

void desktop_draw_start_menu(void) {
    const WmThemePalette *t = wm_theme();
    int x = start_menu_x(), y = start_menu_y(), w = start_menu_w(), h = start_menu_h();
    int lw = 200, rw = w - lw, rx = x + lw;
    int i, iy, by, bby, gy, body_h;
    int sb, rb, lb;
    uint32_t hovl, hovr, hovs;

    /* Soft layered drop shadow and double frame. */
    fill_rect(x + 7, y + 8, w, h, t->shadow1);
    fill_rect(x + 5, y + 6, w, h, t->shadow2);
    fill_rect(x + 3, y + 4, w, h, t->shadow3);
    fill_rect(x, y, w, h, t->sm_bg);
    draw_rect(x + 1, y + 1, w - 2, h - 2, t->sm_border);
    fill_rect(x + 2, y + 2, w - 4, SM_HDR_H - 2, t->sm_hdr_top);

    /* Header gradient */
    for (i = 0; i < SM_HDR_H - 2; i++) {
        uint32_t c = wm_lerp_color(t->sm_hdr_top, t->sm_hdr_bot, i, SM_HDR_H - 3);
        fill_rect(x + 2, y + 2 + i, w - 4, 1, c);
    }
    fill_rect(x + 2, y + 2, w - 4, 1, t->sm_hdr_hi);
    fill_rect(x + 2, y + SM_HDR_H - 1, w - 4, 1, t->sm_hdr_lo);

    /* App logo tile */
    fill_rect(x + 10, y + 8, 28, 28, t->ctrl_hi);
    draw_rect(x + 10, y + 8, 28, 28, t->sm_hdr_lo);
    fill_rect(x + 13, y + 11, 9, 9, 0xD94A3A);
    fill_rect(x + 23, y + 11, 9, 9, 0x4DAA4A);
    fill_rect(x + 13, y + 21, 9, 9, 0x3B82F6);
    fill_rect(x + 23, y + 21, 9, 9, 0xF2C14E);
    draw_text_t(x + 46, y + 13, "NWdisketteOS v1.0", t->title_fg, 1);
    draw_text_t(x + 46, y + 25, "Floppy OS Desktop", t->title_gloss_f, 1);

    /* Body columns */
    body_h = h - SM_HDR_H - SM_FOOT_H - 2;
    fill_rect(x + 2, y + SM_HDR_H, lw - 2, body_h, t->sm_left_bg);
    fill_rect(rx, y + SM_HDR_H, rw - 2, body_h, t->sm_right_bg);
    fill_rect(rx - 1, y + SM_HDR_H, 1, body_h, t->sm_sep);

    /* Group headings */
    gy = y + SM_HDR_H + SM_PAD;
    fill_rect(x + 12, gy + 4, 3, 8, t->sm_hov_accent);
    draw_text_t(x + 19, gy + 4, "Programs", t->sm_group_text, 1);
    fill_rect(x + 10, gy + 15, lw - 20, 1, t->sm_line_l);
    fill_rect(rx + 12, gy + 4, 3, 8, t->sm_hov_accent);
    draw_text_t(rx + 19, gy + 4, "System", t->sm_group_text, 1);
    fill_rect(rx + 10, gy + 15, rw - 20, 1, t->sm_line_r);

    /* Programs column */
    iy = y + SM_HDR_H + SM_PAD + SM_GRP_H;
    for (i = 0; i < SM_L; i++) {
        int hov = (g_start_hover == i);
        if (hov) {
            fill_rect(x + 6, iy, lw - 12, 26, t->sm_hov);
            fill_rect(x + 6, iy, lw - 12, 12, t->sm_hov_hi);
            draw_rect(x + 6, iy, lw - 12, 26, t->sm_hov_border);
            fill_rect(x + 6, iy, 3, 26, t->sm_hov_accent);
        }
        draw_start_icon(i, x + 14, iy + 5, hov);
        draw_text_t(x + 38, iy + 9, SM_L_LBL[i], hov ? t->sm_hov_text : t->sm_text_l, 1);
        iy += SM_ROW_H;
    }

    /* System column */
    iy = y + SM_HDR_H + SM_PAD + SM_GRP_H;
    for (i = 0; i < SM_R; i++) {
        int idx = SM_L + i;
        int hov = (g_start_hover == idx);
        if (hov) {
            fill_rect(rx + 6, iy, rw - 12, 26, t->sm_hov);
            fill_rect(rx + 6, iy, rw - 12, 12, t->sm_hov_hi);
            draw_rect(rx + 6, iy, rw - 12, 26, t->sm_hov_border);
            fill_rect(rx + 6, iy, 3, 26, t->sm_hov_accent);
        }
        draw_start_icon(idx, rx + 14, iy + 5, hov);
        draw_text_t(rx + 38, iy + 9, SM_R_LBL[i], hov ? t->sm_hov_text : t->sm_text_r, 1);
        iy += SM_ROW_H;
    }

    /* Power group footer */
    by = y + h - SM_FOOT_H;
    for (i = 0; i < SM_FOOT_H; i++) {
        uint32_t c = wm_lerp_color(t->sm_foot_top, t->sm_foot_bot, i, SM_FOOT_H - 1);
        fill_rect(x + 2, by + i, w - 4, 1, c);
    }
    fill_rect(x + 2, by, w - 4, 1, t->sm_foot_hi);
    fill_rect(x + 12, by + 10, 3, 8, t->sm_hov_accent);
    draw_text_t(x + 19, by + 10, "Power", t->sm_foot_text, 1);

    bby = by + 22;
    sb = x + w - 10 - 112;
    rb = sb - 8 - 104;
    lb = rb - 8 - 78;
    hovl = (g_start_hover == SM_L + SM_R + 2);
    hovr = (g_start_hover == SM_L + SM_R);
    hovs = (g_start_hover == SM_L + SM_R + 1);

    fill_rect(lb, bby, 78, 28, hovl ? t->sm_lock_hov : t->sm_lock);
    draw_bevel_edge(lb, bby, 78, 28, t->sm_lock_hi, t->sm_lock_lo);
    if (hovl) draw_rect(lb + 1, bby + 1, 76, 26, t->sm_hov_border);
    draw_start_icon(15, lb + 6, bby + 6, hovl);
    draw_text_t(lb + 26, bby + 10, "Lock", t->sm_hov_text, 1);

    fill_rect(rb, bby, 104, 28, hovr ? t->sm_action_hov : t->sm_action);
    draw_bevel_edge(rb, bby, 104, 28, t->sm_action_hi, t->sm_action_lo);
    if (hovr) draw_rect(rb + 1, bby + 1, 102, 26, t->sm_hov_border);
    draw_start_icon(16, rb + 6, bby + 6, hovr);
    draw_text_t(rb + 26, bby + 10, "Reboot", t->sm_hov_text, 1);

    fill_rect(sb, bby, 112, 28, hovs ? t->sm_power_hov : t->sm_power);
    draw_bevel_edge(sb, bby, 112, 28, t->sm_power_hi, t->sm_power_lo);
    if (hovs) draw_rect(sb + 1, bby + 1, 110, 26, t->sm_power_hi);
    draw_start_icon(17, sb + 6, bby + 6, hovs);
    draw_text_t(sb + 26, bby + 10, "Power Off", t->sm_hov_text, 1);
}

static void draw_net_icon(int x, int y, int online) {
    const WmThemePalette *t = wm_theme();
    fill_rect(x, y, 16, 16, t->tray_bar_bg);
    draw_rect(x, y, 16, 16, t->tray_hov_border);
    draw_rect(x + 3, y + 2, 10, 12, t->content_accent);
    fill_rect(x + 7, y + 2, 2, 12, t->tray_hov_border);
    fill_rect(x + 3, y + 7, 10, 2, t->tray_hov_border);
    fill_rect(x + 10, y + 10, 6, 6, t->tray_bar_bg);
    fill_rect(x + 11, y + 11, 4, 4, online ? t->tray_online : 0xEF4444u);
}

static void draw_mem_icon(int x, int y, uint32_t pct) {
    const WmThemePalette *t = wm_theme();
    uint32_t led = (pct >= 85u) ? 0xEF4444u : ((pct >= 60u) ? 0xF59E0Bu : 0x22C55Eu);
    fill_rect(x, y, 16, 16, t->tray_bar_bg);
    draw_rect(x, y, 16, 16, t->tray_hi);
    fill_rect(x + 4, y + 4, 8, 8, t->content_border);
    fill_rect(x + 6, y + 6, 4, 4, led);
    fill_rect(x + 5, y + 1, 2, 2, t->tray_hi);
    fill_rect(x + 9, y + 1, 2, 2, t->tray_hi);
    fill_rect(x + 5, y + 13, 2, 2, t->tray_hi);
    fill_rect(x + 9, y + 13, 2, 2, t->tray_hi);
}

static void draw_clock_icon(int x, int y) {
    const WmThemePalette *t = wm_theme();
    fill_rect(x, y, 16, 16, t->tray_bar_bg);
    draw_rect(x, y, 16, 16, t->tray_hov_border);
    draw_rect(x + 3, y + 3, 10, 10, t->content_accent);
    fill_rect(x + 7, y + 4, 2, 5, t->tray_fg);
    fill_rect(x + 7, y + 7, 4, 2, 0x34D399u);
}

int taskbar_tray_x(void) { return g_sw - TRAY_W; }

int taskbar_tray_hit(int mx, int my) {
    int ty = g_sh - 36;
    int tx = taskbar_tray_x();
    if (my < ty + 4 || my > ty + 31) return -1;
    if (mx >= tx + 4 && mx < tx + 86) return 0;   /* Network */
    if (mx >= tx + 88 && mx < tx + 170) return 1; /* Memory */
    if (mx >= tx + 172 && mx < tx + 200) return 2;/* Layout */
    if (mx >= tx + 202 && mx < tx + 288) return 3;/* Clock */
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
    int wm_scale = g_scale > 0 ? g_scale : 1;
    int mx = g_mouse_x / wm_scale;
    int my = g_mouse_y / wm_scale;
    int left_press = wm_left_press_edge();
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (mx >= sw) mx = sw - 1;
    if (my >= sh) my = sh - 1;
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
    g_tray_hover = -1;
    /* Keep edge detection in sync even after a release with no active press,
     * otherwise a stale pressed mask blocks the next LMB/RMB click. */
    g_prev_mouse_buttons = g_mouse_buttons;
}

void desktop_draw_taskbar(void) {
    const WmThemePalette *t = wm_theme();
    int w = g_sw, h = g_sh, ty = h - 36, i;
    int tray_x = taskbar_tray_x();
    uint32_t panel = t->panel_bg;
    uint32_t p_hi = t->panel_hi;
    uint32_t p_lo = t->panel_lo;
    /* full-width panel to right edge */
    fill_rect(0, ty, w, 36, panel);
    fill_rect(0, ty, w, 1, p_hi);
    fill_rect(0, ty + 1, w, 1, panel);
    fill_rect(0, h - 1, w, 1, p_lo);
    {
        uint32_t bg = g_start_open ? t->start_btn_open : t->start_btn;
        uint32_t light = g_start_open ? t->start_btn_open_hi : t->start_btn_hi;
        uint32_t dark = g_start_open ? t->start_btn_open_lo : t->start_btn_lo;
        fill_rect(8, ty + 6, 54, 24, bg);
        draw_bevel_edge(8, ty + 6, 54, 24, light, dark);
        draw_bevel_edge(9, ty + 7, 52, 22, g_start_open ? dark : light, g_start_open ? light : dark);
        fill_rect(12, ty + 11, 4, 4, t->start_dot[0]);
        fill_rect(17, ty + 11, 4, 4, t->start_dot[1]);
        fill_rect(12, ty + 16, 4, 4, t->start_dot[2]);
        fill_rect(17, ty + 16, 4, 4, t->start_dot[3]);
        draw_text_t(24, ty + 14, "Start", t->start_btn_text, 1);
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
        if (active) {
            bg = t->task_btn_active;
            light = t->task_hi_active;
            dark = t->task_lo_active;
            fg = t->task_fg_active;
        } else if (minimized) {
            bg = t->task_btn_min;
            light = t->task_hi_min;
            dark = t->task_lo_min;
            fg = t->task_fg_min;
        } else {
            bg = t->task_btn;
            light = t->task_hi;
            dark = t->task_lo;
            fg = t->task_fg;
        }
        maxc = (bw - 22) / 8; if (maxc > 16) maxc = 16; if (maxc < 1) maxc = 1;
        k_strncpy(tbuf, win_display_title(&g_windows[i]), maxc + 1);
        fill_rect(bx, ty + 6, bw, 24, bg);
        draw_bevel_edge(bx, ty + 6, bw, 24, light, dark);
        if (active) {
            draw_bevel_edge(bx + 1, ty + 7, bw - 2, 22, t->task_inner_hi, t->task_inner_lo);
            fill_rect(bx + 3, ty + 8, 3, 20, app_accent(g_windows[i].type));
        } else {
            fill_rect(bx + 3, ty + 9, 3, 18, minimized ? t->task_fg_min : app_accent(g_windows[i].type));
        }
        if (minimized) { fill_rect(bx + bw - 10, ty + 24, 4, 2, t->task_fg_min); }
        draw_text_t(bx + 10, ty + 14, tbuf, fg, 1);
    }
    {
        int tx = tray_x;
        uint32_t tbg = t->tray_bg;
        uint32_t tfg = t->tray_fg;
        uint32_t hov_bg = t->tray_hov_bg;
        int tray_w = w - tx; /* extend to right edge */
        int netx = tx + 4, memx = tx + 88, langx = tx + 172, clkx = tx + 202;
        int online = net_ready();
        uint32_t mem_total = 0, mem_used = 0, mem_free = 0;
        uint32_t mem_uk, mem_tk, mem_pct;
        uint32_t net_fg = online ? t->tray_online : t->tray_offline;
        uint32_t bar_col, bar_bg = t->tray_bar_bg;

        kmem_stats(&mem_total, &mem_used, &mem_free);
        mem_uk = mem_used / 1024u;
        mem_tk = mem_total / 1024u;
        if (mem_tk == 0) { mem_tk = mem_total ? 1u : 0u; mem_uk = mem_used ? 1u : 0u; }
        mem_pct = mem_tk ? (mem_uk * 100u) / mem_tk : 0u;
        if (mem_pct > 100u) mem_pct = 100u;
        bar_col = (mem_pct >= 85u) ? 0xEF4444u : ((mem_pct >= 60u) ? 0xF59E0Bu : 0x22C55Eu);

        fill_rect(tx, ty + 4, tray_w, 28, tbg);
        draw_bevel_edge(tx, ty + 4, tray_w, 28, t->tray_hi, t->tray_lo);

        /* Network status widget */
        if (g_tray_hover == 0) { fill_rect(netx, ty + 6, 82, 24, hov_bg); draw_rect(netx, ty + 6, 82, 24, t->tray_hov_border); }
        draw_net_icon(netx + 4, ty + 8, online);
        draw_text_t(netx + 24, ty + 14, online ? "ONLINE" : "OFFLINE", net_fg, 1);

        /* Memory usage widget */
        if (g_tray_hover == 1) { fill_rect(memx, ty + 6, 82, 24, hov_bg); draw_rect(memx, ty + 6, 82, 24, t->tray_hov_border); }
        draw_mem_icon(memx + 3, ty + 8, mem_pct);
        draw_progress_bar(memx + 21, ty + 13, 24, 10, (int)mem_pct, bar_col, bar_bg, t->content_border);
        {
            char pbuf[8];
            pbuf[0] = 0;
            wm_str_cat_u32(pbuf, mem_pct);
            wm_str_cat(pbuf, "%");
            draw_text_t(memx + 49, ty + 14, pbuf, tfg, 1);
        }

        /* Keyboard layout toggle */
        if (g_tray_hover == 2) { fill_rect(langx, ty + 6, 28, 24, hov_bg); draw_rect(langx, ty + 6, 28, 24, t->tray_hov_border); }
        draw_text_t(langx + 6, ty + 14, g_kbd_layout ? "RU" : "EN", tfg, 1);

        /* Digital clock widget */
        if (g_tray_hover == 3) { fill_rect(clkx, ty + 6, 86, 24, hov_bg); draw_rect(clkx, ty + 6, 86, 24, t->tray_hov_border); }
        draw_clock_icon(clkx + 4, ty + 8);
        draw_text_t(clkx + 22, ty + 14, g_clock_str, tfg, 1);

        /* Hover tooltip above the taskbar */
        if (!g_start_open && g_tray_hover >= 0) {
            char tip[96];
            int anchor = netx + 41;
            int tw, th = 20, tipx, tipy;
            tip[0] = 0;
            if (g_tray_hover == 0) {
                if (online) {
                    uint32_t ip = 0, mask = 0, gw = 0, dns = 0;
                    char ipb[20];
                    net_get_ip(&ip, &mask, &gw, &dns);
                    net_format_ip(ip, ipb);
                    wm_str_cat(tip, "Network: Online - ");
                    wm_str_cat(tip, ipb);
                } else {
                    wm_str_cat(tip, "Network: Offline");
                }
                anchor = netx + 41;
            } else if (g_tray_hover == 1) {
                wm_str_cat(tip, "Memory: ");
                wm_str_cat_u32(tip, mem_uk);
                wm_str_cat(tip, " / ");
                wm_str_cat_u32(tip, mem_tk);
                wm_str_cat(tip, " KB (");
                wm_str_cat_u32(tip, mem_pct);
                wm_str_cat(tip, "%)");
                anchor = memx + 41;
            } else if (g_tray_hover == 2) {
                wm_str_cat(tip, "Keyboard layout: ");
                wm_str_cat(tip, g_kbd_layout ? "RU" : "EN");
                anchor = langx + 14;
            } else {
                wm_str_cat(tip, "Clock: ");
                wm_str_cat(tip, g_clock_str);
                anchor = clkx + 43;
            }
            tw = k_strlen(tip) * 8 + 12;
            tipx = anchor - tw / 2;
            tipy = ty - 26;
            if (tipx < 4) tipx = 4;
            if (tipx + tw > w - 4) tipx = w - 4 - tw;
            fill_rect(tipx + 2, tipy + 2, tw, th, t->shadow1);
            fill_rect(tipx, tipy, tw, th, t->tip_bg);
            draw_rect(tipx, tipy, tw, th, t->tip_border);
            fill_rect(tipx + 1, tipy + 1, tw - 2, 1, t->tip_hi);
            draw_text_t(tipx + 6, tipy + 6, tip, t->tip_text, 1);
        }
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
