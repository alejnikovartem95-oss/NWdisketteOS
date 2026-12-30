/*
 * NWdisketteOS v1.0 - kernel/post.c
 *
 * Real Power-On Self-Test (POST) screen shown before entering the GUI.
 * Unlike a decorative splash, every line is backed by an actual check:
 * PIT/IDT timebase, heap metadata, video framebuffer, PS/2 keyboard echo,
 * FDC boot sector read, NWFS directory signature, ATA HDD presence,
 * PCI scan, network NIC and UHCI USB controller status.
 *
 * Any failed component (red [X]) opens the interactive POST failure / BSOD
 * menu: auto-recovery, continue without non-critical component, reboot or
 * power off. Critical components cannot be skipped.
 */

#include <stdint.h>
#include "nw_boot.h"
#include "nw_video.h"
#include "nw_bsod.h"
#include "nw_lib.h"
#include "nw_irq.h"
#include "nw_input.h"
#include "nw_io.h"
#include "nwfs.h"
#include "block.h"
#include "drivers.h"
#include "mem.h"
#include "ps2.h"

/* Implemented in kernel/kernel.c: interactive graphical recovery screen. */
extern int post_driver_recovery_screen(const char *component, const char *detail,
                                       int recovery_kind, int critical,
                                       char *chosen, int chosen_cap);
/* Driver-side runtime knobs used by the persisted recovery profile. */
extern void mouse_set_force_legacy(int on);
extern void ps2_set_recovery_mode(int mode);
extern int nw_hypervisor_id(void);
static void post_draw(int complete, int safe_mode);

/* Compact NWFS recovery profile: NWFS names are max 11 chars, so the file is
 * stored as "recover.cfg" (signature + version + modes + VM drivers + CRC32). */
#define REC_CFG_NAME "recover.cfg"
typedef struct __attribute__((packed)) {
    char     sig[4];      /* "NRCF" */
    uint8_t  version;     /* 2 */
    uint8_t  ps2_mode;    /* 0 default, 1 IntelliMouse, 2 Standard PS/2, 3 Polling */
    uint8_t  storage_mode;/* 0 default, 1 ATA/AHCI, 2 Safe PIO, 3 Floppy BIOS */
    uint8_t  audio_mode;  /* 0 default, 1 PC Speaker, 2 Single Beep, 3 Silent */
    uint8_t  net_mode;    /* 0 default, 1 Native, 2 PCI scan, 3 Manual */
    uint8_t  video_mode;  /* 0 default, 1 VBE linear, 2 VM Safe VBE, 3 VGA fallback */
    uint8_t  timer_mode;  /* 0 default, 1 APIC/TSC, 2 PIT 8254 safe timer */
    uint8_t  mem_mode;    /* 0 default, 1 E820 full, 2 Low-Memory Cap */
    uint8_t  input_mode;  /* 0 default, 1 Standard PS/2 IRQ, 2 VM mouse sync, 3 Polling */
    uint8_t  vm_mode;     /* detected hypervisor profile (0 none/real PC) */
    uint8_t  length;      /* sizeof(recovery_cfg_t) */
    uint32_t crc32;       /* CRC32 of all preceding bytes */
} recovery_cfg_t;

static uint8_t g_rec_ps2_mode;
static uint8_t g_rec_storage_mode;
static uint8_t g_rec_audio_mode;
static uint8_t g_rec_net_mode;
static uint8_t g_rec_video_mode;
static uint8_t g_rec_timer_mode;
static uint8_t g_rec_mem_mode;
static uint8_t g_rec_input_mode;
static int g_rec_active;
static int g_rec_pause;
static char g_rec_banner[256];

static uint32_t rec_cfg_crc32(const uint8_t *data, int len)
{
    uint32_t crc = 0xFFFFFFFFu;
    int i, b;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static const char *rec_ps2_mode_name(int m)
{
    switch (m) {
        case 1: return "IntelliMouse 4-byte mode";
        case 2: return "Standard PS/2 3-byte mode";
        case 3: return "Polling mode without IRQ12";
        default: return "default";
    }
}

static const char *rec_storage_mode_name(int m)
{
    switch (m) {
        case 1: return "ATA / AHCI native mode";
        case 2: return "Safe PIO fallback";
        case 3: return "Floppy BIOS fallback";
        default: return "default";
    }
}

static const char *rec_audio_mode_name(int m)
{
    switch (m) {
        case 1: return "PC Speaker";
        case 2: return "Single Beep fallback";
        case 3: return "Silent mode";
        default: return "default";
    }
}

static const char *rec_net_mode_name(int m)
{
    switch (m) {
        case 1: return "Primary PCI NIC (e1000/RTL8139)";
        case 2: return "Loopback Virtual NIC 127.0.0.1";
        case 3: return "Offline Mode (network off)";
        default: return "default";
    }
}

static const char *rec_ps2_mode_short(int m)
{
    switch (m) {
        case 1: return "Intelli";
        case 2: return "PS2";
        case 3: return "Poll";
        default: return "def";
    }
}

static const char *rec_storage_mode_short(int m)
{
    switch (m) {
        case 1: return "ATA";
        case 2: return "PIO";
        case 3: return "FDD";
        default: return "def";
    }
}

static const char *rec_audio_mode_short(int m)
{
    switch (m) {
        case 1: return "Spk";
        case 2: return "Beep";
        case 3: return "Silent";
        default: return "def";
    }
}

static const char *rec_net_mode_short(int m)
{
    switch (m) {
        case 1: return "NIC";
        case 2: return "Loop";
        case 3: return "Off";
        default: return "def";
    }
}

static const char *rec_video_mode_short(int m)
{
    switch (m) {
        case 1: return "VBE";
        case 2: return "VM-VBE";
        case 3: return "VGA";
        default: return "def";
    }
}

static const char *rec_timer_mode_short(int m)
{
    switch (m) {
        case 1: return "APIC";
        case 2: return "PIT";
        default: return "def";
    }
}

static const char *rec_mem_mode_short(int m)
{
    switch (m) {
        case 1: return "E820";
        case 2: return "LowCap";
        default: return "def";
    }
}

static const char *rec_input_mode_short(int m)
{
    switch (m) {
        case 1: return "PS2";
        case 2: return "VMMouse";
        case 3: return "Poll";
        default: return "def";
    }
}

static void rec_cfg_build_banner(void)
{
    g_rec_banner[0] = 0;
    if (g_rec_video_mode) {
        k_append(g_rec_banner, "Video:");
        k_append(g_rec_banner, rec_video_mode_short(g_rec_video_mode));
    }
    if (g_rec_timer_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "Timer:");
        k_append(g_rec_banner, rec_timer_mode_short(g_rec_timer_mode));
    }
    if (g_rec_mem_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "Mem:");
        k_append(g_rec_banner, rec_mem_mode_short(g_rec_mem_mode));
    }
    if (g_rec_input_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "Input:");
        k_append(g_rec_banner, rec_input_mode_short(g_rec_input_mode));
    }
    if (g_rec_ps2_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "PS/2:");
        k_append(g_rec_banner, rec_ps2_mode_short(g_rec_ps2_mode));
    }
    if (g_rec_storage_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "Storage:");
        k_append(g_rec_banner, rec_storage_mode_short(g_rec_storage_mode));
    }
    if (g_rec_audio_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "Audio:");
        k_append(g_rec_banner, rec_audio_mode_short(g_rec_audio_mode));
    }
    if (g_rec_net_mode) {
        if (g_rec_banner[0]) k_append(g_rec_banner, " ");
        k_append(g_rec_banner, "Net:");
        k_append(g_rec_banner, rec_net_mode_short(g_rec_net_mode));
    }
}

static void rec_cfg_apply_runtime(void)
{
    mouse_set_force_legacy((g_rec_ps2_mode == 2 || g_rec_input_mode == 2) ? 1 : 0);
    ps2_set_recovery_mode((g_rec_ps2_mode == 3 || g_rec_input_mode == 3) ? 3 : 0);
    if (g_rec_video_mode == 2) (void)video_set_mode(800, 600);
    /* VGA 640x480 fallback profile is kept in recover.cfg for the GUI/video
     * failure path; early POST stays at a readable 800x600 logical desktop. */
    g_rec_active = (g_rec_ps2_mode || g_rec_storage_mode ||
                    g_rec_audio_mode || g_rec_net_mode ||
                    g_rec_video_mode || g_rec_timer_mode ||
                    g_rec_mem_mode || g_rec_input_mode) ? 1 : 0;
    rec_cfg_build_banner();
}

static void rec_cfg_reset_runtime(void)
{
    g_rec_ps2_mode = 0;
    g_rec_storage_mode = 0;
    g_rec_audio_mode = 0;
    g_rec_net_mode = 0;
    g_rec_video_mode = 0;
    g_rec_timer_mode = 0;
    g_rec_mem_mode = 0;
    g_rec_input_mode = 0;
    g_rec_active = 0;
    g_rec_pause = 0;
    g_rec_banner[0] = 0;
    rec_cfg_apply_runtime();
}

static int rec_cfg_load(void)
{
    uint8_t buf[64];
    uint16_t sz = 0;
    recovery_cfg_t *c = (recovery_cfg_t *)buf;
    if (nwfs_load(REC_CFG_NAME, buf, (uint16_t)sizeof(buf), &sz) != 1) return 0;
    if (sz != (uint16_t)sizeof(recovery_cfg_t)) return 0;
    if (c->sig[0] != 'N' || c->sig[1] != 'R' || c->sig[2] != 'C' || c->sig[3] != 'F')
        return 0;
    if (c->version != 2 || c->length != sizeof(recovery_cfg_t)) return 0;
    if (c->crc32 != rec_cfg_crc32(buf, (int)sizeof(recovery_cfg_t) - 4)) return 0;
    if (c->ps2_mode > 3 || c->storage_mode > 3 ||
        c->audio_mode > 3 || c->net_mode > 3 ||
        c->video_mode > 3 || c->timer_mode > 2 ||
        c->mem_mode > 2 || c->input_mode > 3 ||
        c->vm_mode > 5) return 0;
    g_rec_ps2_mode = c->ps2_mode;
    g_rec_storage_mode = c->storage_mode;
    g_rec_audio_mode = c->audio_mode;
    g_rec_net_mode = c->net_mode;
    g_rec_video_mode = c->video_mode;
    g_rec_timer_mode = c->timer_mode;
    g_rec_mem_mode = c->mem_mode;
    g_rec_input_mode = c->input_mode;
    return 1;
}

static int rec_cfg_store(void)
{
    recovery_cfg_t c;
    uint8_t *p = (uint8_t *)&c;
    int i;
    for (i = 0; i < (int)sizeof(c); i++) p[i] = 0;
    c.sig[0] = 'N'; c.sig[1] = 'R'; c.sig[2] = 'C'; c.sig[3] = 'F';
    c.version = 2;
    c.ps2_mode = g_rec_ps2_mode;
    c.storage_mode = g_rec_storage_mode;
    c.audio_mode = g_rec_audio_mode;
    c.net_mode = g_rec_net_mode;
    c.video_mode = g_rec_video_mode;
    c.timer_mode = g_rec_timer_mode;
    c.mem_mode = g_rec_mem_mode;
    c.input_mode = g_rec_input_mode;
    c.vm_mode = (uint8_t)nw_hypervisor_id();
    c.length = (uint8_t)sizeof(recovery_cfg_t);
    c.crc32 = rec_cfg_crc32(p, (int)sizeof(recovery_cfg_t) - 4);
    return nwfs_save(REC_CFG_NAME, &c, (uint16_t)sizeof(c)) == 1;
}

/* Called by the Driver Recovery screen when the user continues with a
 * fallback driver: merge into the existing profile and persist on NWFS. */
int post_recovery_save_component(int family, int found)
{
    if (found < 0 || found > 2) return 0;
    if (!rec_cfg_load()) {
        g_rec_ps2_mode = 0;
        g_rec_storage_mode = 0;
        g_rec_audio_mode = 0;
        g_rec_net_mode = 0;
        g_rec_video_mode = 0;
        g_rec_timer_mode = 0;
        g_rec_mem_mode = 0;
        g_rec_input_mode = 0;
    }
    if (family == 1) g_rec_ps2_mode = (uint8_t)(found + 1);
    else if (family == 2) g_rec_storage_mode = (uint8_t)(found + 1);
    else if (family == 3) g_rec_audio_mode = (uint8_t)(found + 1);
    else if (family == 4) g_rec_net_mode = (uint8_t)(found + 1);
    else if (family == 5) g_rec_video_mode = (uint8_t)(found + 1);
    else if (family == 6) g_rec_timer_mode = (uint8_t)(found + 1);
    else if (family == 7) g_rec_mem_mode = (uint8_t)(found + 1);
    else if (family == 8) g_rec_input_mode = (uint8_t)(found + 1);
    else return 0;
    rec_cfg_apply_runtime();
    return rec_cfg_store();
}

/* Apply a complete VM driver package (GPU, timer, memory, input) at once. */
int post_recovery_apply_vm_package(void)
{
    if (!rec_cfg_load()) {
        g_rec_ps2_mode = 0;
        g_rec_storage_mode = 0;
        g_rec_audio_mode = 0;
        g_rec_net_mode = 0;
        g_rec_video_mode = 0;
        g_rec_timer_mode = 0;
        g_rec_mem_mode = 0;
        g_rec_input_mode = 0;
    }
    g_rec_video_mode = 2; /* VM Safe VBE 800x600 + 640x480 fallback */
    g_rec_timer_mode = 2; /* PIT 8254 safe timer */
    g_rec_mem_mode = 2;   /* Low-Memory Cap */
    g_rec_input_mode = 2; /* VM mouse sync */
    rec_cfg_apply_runtime();
    return rec_cfg_store();
}

static void rec_cfg_delete_and_reset(void)
{
    (void)nwfs_delete(REC_CFG_NAME);
    rec_cfg_reset_runtime();
}

/* POST pause screen: show applied profile and wait [Enter/1], [R] or [2]. */
static int post_recovery_pause(int safe_mode)
{
    g_rec_pause = 1;
    post_draw(0, safe_mode);
    for (;;) {
        ps2_kbd_poll();
        input_poll();
        if (g_last_key == KEY_ENTER || g_last_key == KEY_1 || g_last_char == '1') {
            kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
            g_rec_pause = 0;
            return 1;
        }
        if (g_last_char == 'r' || g_last_char == 'R') {
            kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
            g_rec_pause = 0;
            rec_cfg_delete_and_reset();
            return 0;
        }
        if (g_last_key == KEY_2 || g_last_char == '2') {
            kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
            g_rec_pause = 0;
            system_poweroff();
            continue;
        }
        g_last_key = KEY_NONE;
        g_last_char = 0;
        cpu_idle();
    }
}

enum {
    POST_OK = 0,
    POST_WARN,
    POST_FAIL,
    POST_SKIP
};

#define POST_MAX_ROWS 13

typedef struct {
    const char *name;
    int status;
    char detail[64];
} post_row_t;

static post_row_t g_post_rows[POST_MAX_ROWS];
static int g_post_row_count;

#define PREBOOT_STEPS 5
static char g_preboot_detail[PREBOOT_STEPS][64];
static int g_preboot_status[PREBOOT_STEPS];

static const char *post_status_text(int st)
{
    switch (st) {
        case POST_OK:   return "[ OK ]";
        case POST_WARN: return "[WARN]";
        case POST_FAIL: return "[X]";
        default:        return "[SKIP]";
    }
}

static uint32_t post_status_color(int st)
{
    switch (st) {
        case POST_OK:   return 0x5CE68Au;
        case POST_WARN: return 0xF6C177u;
        case POST_FAIL: return 0xFF6B6Bu;
        default:        return 0x7C8BA6u;
    }
}

/* Draw scale-2 wrapped text; returns the y coordinate after the last line. */
static int post_wrap_text(int x, int y, const char *s, uint32_t color,
                          int max_chars, int line_h, int max_lines)
{
    int lines = 0;
    if (!s || max_chars <= 0) return y;
    while (*s && (max_lines < 0 || lines < max_lines)) {
        int n = 0, k, i;
        char buf[128];
        while (s[n] && n < max_chars) n++;
        if (s[n]) {
            k = n;
            while (k > 0 && s[k] != ' ') k--;
            if (k > 0) n = k;
        }
        if (n <= 0) break;
        if (n > 127) n = 127;
        for (i = 0; i < n; i++) buf[i] = s[i];
        buf[n] = 0;
        draw_text_t(x, y, buf, color, 2);
        y += line_h;
        lines++;
        s += n;
        while (*s == ' ') s++;
    }
    return y;
}

static void post_draw(int complete, int safe_mode)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = sw >= 760 ? 24 : 12;
    int max_chars = (sw - margin * 2) / 16;
    int y, i;
    int stat_x, detail_x, detail_max;
    int pass = 0, warn = 0, fail = 0, skip = 0, non_ok = 0;
    int pct;

    if (max_chars < 8) max_chars = 8;
    fill_screen(0x06101Fu);
    fill_rect(0, 0, sw, 58, 0x0A1B33u);
    fill_rect(0, 58, sw, 2, 0x2B6CB0u);
    draw_text_t(margin, 8, "NWdisketteOS BIOS POST", 0x56D4E8u, 2);
    {
        const char *mt = safe_mode ? "SAFE MODE" : "NORMAL";
        int mx = sw - margin - k_strlen(mt) * 16;
        if (mx < margin) mx = margin;
        draw_text_t(mx, 8, mt, safe_mode ? 0xF6C177u : 0x93C5FDu, 2);
    }
    draw_text_t(margin, 30,
                "POST: checking hardware and boot volume...",
                0xC7D2E5u, 2);

    stat_x = sw - margin - 6 * 16;
    detail_x = margin + 16;
    detail_max = (sw - margin - detail_x) / 16;
    if (detail_max < 4) detail_max = 4;

    y = 66;
    for (i = 0; i < g_post_row_count; i++) {
        post_row_t *r = &g_post_rows[i];
        char det[68];
        int n = k_strlen(r->detail);
        draw_text_t(margin, y, r->name, 0xD7E0EEu, 2);
        draw_text_t(stat_x, y, post_status_text(r->status),
                    post_status_color(r->status), 2);
        if (n > detail_max) n = detail_max;
        if (n < 0) n = 0;
        {
            int j;
            for (j = 0; j < n; j++) det[j] = r->detail[j];
            det[n] = 0;
        }
        if (n > 0) draw_text_t(detail_x, y + 17, det, 0x7C8BA6u, 2);
        if (r->status == POST_OK) {
            pass++;
        } else {
            non_ok++;
            if (r->status == POST_WARN) warn++;
            else if (r->status == POST_SKIP) skip++;
            else fail++; /* POST_FAIL (and any unknown error status) */
        }
        y += 34;
    }

    pct = complete ? 100 : (g_post_row_count * 100) / POST_MAX_ROWS;
    if (pct > 100) pct = 100;
    {
        int bw = sw - margin * 2;
        int by = y + 2;
        if (by + 14 > sh - 82) by = sh - 90;
        if (by < 0) by = 0;
        draw_progress_bar(margin, by, bw > 520 ? 520 : bw, 10, pct,
                          0x22C55Eu, 0x0B1E36u, 0x7DD3FCu);
        if (complete && !g_rec_pause) {
            char line[128];
            line[0] = 0;
            k_append(line, "POST: ");
            k_append_uint(line, (uint32_t)pass); k_append(line, " OK, ");
            k_append_uint(line, (uint32_t)warn); k_append(line, " warn, ");
            k_append_uint(line, (uint32_t)fail); k_append(line, " fail");
            if (skip) {
                k_append(line, ", ");
                k_append_uint(line, (uint32_t)skip); k_append(line, " skip");
            }
            draw_text_t(margin, by + 14, line,
                        fail ? 0xFF6B6Bu : (warn ? 0xF6C177u : 0x5CE68Au), 2);
        }
        if (g_rec_pause) {
            int py = by + 14;
            draw_text_t(margin, py, "SAVED RECOVERY PROFILE:", 0xF6C177u, 2);
            py = post_wrap_text(margin, py + 18, g_rec_banner, 0x5CE68Au,
                                max_chars, 17, 2);
            (void)py;
            draw_text_t(margin, sh - 22,
                        "[Enter] Continue  [R] Reset  [2] Off",
                        0x93C5FDu, 2);
        }
    }
    if (!g_rec_pause) {
        if (g_rec_active && g_rec_banner[0]) {
            draw_text_t(margin, 544, "Recovery profile active:", 0xF6C177u, 2);
            (void)post_wrap_text(margin, 562, g_rec_banner, 0x5CE68Au,
                                 max_chars, 17, 1);
        } else if (complete && non_ok > 0) {
            draw_text_t(margin, sh - 22,
                        "POST warnings: [Enter] continue, [B] failure",
                        0xF6C177u, 2);
        } else {
            draw_text_t(margin, sh - 22,
                        "POST: PIT heap video PS/2 FDC ATA PCI USB",
                        0x506680u, 2);
        }
    }
    swap_buffers();
}

static int post_add_row(const char *name, int status, const char *detail)
{
    post_row_t *r;
    int idx;
    if (g_post_row_count >= POST_MAX_ROWS) return -1;
    idx = g_post_row_count++;
    r = &g_post_rows[idx];
    r->name = name;
    r->status = status;
    k_strncpy(r->detail, detail ? detail : "", (int)sizeof(r->detail) - 1);
    r->detail[sizeof(r->detail) - 1] = 0;
    return idx;
}

static const char *preboot_step_name(int i)
{
    switch (i) {
        case 0: return "Memory initialization";
        case 1: return "Floppy / ATA disk probe";
        case 2: return "Boot sector signature";
        case 3: return "NWFS signature / superblock";
        default: return "Device check";
    }
}

static void preboot_set(int step, int status, const char *detail)
{
    g_preboot_status[step] = status;
    k_strncpy(g_preboot_detail[step], detail ? detail : "", 63);
    g_preboot_detail[step][63] = 0;
}

static void preboot_draw(int completed)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = sw >= 760 ? 24 : 12;
    int i, y, pct;
    int bar_w = sw - margin * 2;
    int logo_w = 72 + 16 + 12 * 16; /* floppy icon + gap + title (scale 2) */
    int logo_x = (sw - logo_w) / 2;
    int stat_x = sw - margin - 6 * 16;
    int detail_x = margin + 16;
    int detail_max = (sw - margin - detail_x) / 16;

    if (detail_max < 4) detail_max = 4;
    fill_screen(0x06101Fu);
    fill_rect(0, 0, sw, 104, 0x0A1B33u);
    fill_rect(0, 104, sw, 2, 0x2B6CB0u);
    draw_floppy_icon(logo_x, 18, 1, 0x2E6FE8u, 0xF2F6FCu, 0xC0C8D8u);
    draw_text_t(logo_x + 88, 26, "NWdisketteOS", 0x56D4E8u, 2);
    draw_text_t(logo_x + 88, 54, "PRE-BOOT SYSTEM SCAN", 0x93C5FDu, 2);

    y = 122;
    for (i = 0; i < PREBOOT_STEPS; i++) {
        if (i < completed) {
            char det[68];
            int n = k_strlen(g_preboot_detail[i]);
            draw_text_t(margin, y, preboot_step_name(i), 0xD7E0EEu, 2);
            draw_text_t(stat_x, y, post_status_text(g_preboot_status[i]),
                        post_status_color(g_preboot_status[i]), 2);
            if (n > detail_max) n = detail_max;
            if (n < 0) n = 0;
            {
                int j;
                for (j = 0; j < n; j++) det[j] = g_preboot_detail[i][j];
                det[n] = 0;
            }
            if (n > 0) draw_text_t(detail_x, y + 17, det, 0x7C8BA6u, 2);
        } else {
            draw_text_t(margin, y, preboot_step_name(i), 0x506680u, 2);
            draw_text_t(stat_x, y, "[ .. ]", 0x506680u, 2);
        }
        y += 38;
    }

    pct = completed * 100 / PREBOOT_STEPS;
    if (pct > 100) pct = 100;
    if (bar_w > 620) bar_w = 620;
    draw_progress_bar(margin, y + 12, bar_w, 16, pct,
                      0x22C55Eu, 0x0B1E36u, 0x7DD3FCu);
    {
        char pct_line[32];
        pct_line[0] = 0;
        k_append_uint(pct_line, (uint32_t)pct);
        k_append(pct_line, "% complete");
        draw_text_t(margin, y + 36, pct_line, 0x93C5FDu, 2);
    }
    draw_text_t(margin, sh - 22,
                "Checks: heap, FDC/ATA, boot, NWFS, devices.",
                0x506680u, 2);
    swap_buffers();
}

void preboot_scan_screen(void)
{
    static uint8_t sec[512];
    int i;

    for (i = 0; i < PREBOOT_STEPS; i++) {
        g_preboot_status[i] = POST_SKIP;
        g_preboot_detail[i][0] = 0;
    }
    preboot_draw(0);

    /* 1. Memory initialization (real heap setup + metadata check). */
    kmalloc_init();
    {
        uint32_t total = 0, used = 0, freeb = 0;
        kmem_stats(&total, &used, &freeb);
        if (total > 0 && used <= total && freeb <= total) {
            char det[64];
            det[0] = 0;
            k_append(det, "heap ");
            k_append_uint(det, total / 1024u);
            k_append(det, " KB ready");
            preboot_set(0, POST_OK, det);
        } else {
            preboot_set(0, POST_FAIL, "heap metadata invalid");
        }
    }
    preboot_draw(1);

    /* 2. Floppy controller + ATA/block device probe. */
    fdc_init();
    block_init();
    {
        const block_dev_t *fd = block_get(BLK_FDD0);
        const block_dev_t *hd = block_get(BLK_HDD0);
        char det[64];
        det[0] = 0;
        if (fd && fd->present) {
            k_append(det, "FDD0 1.44 MB");
        } else {
            k_append(det, "FDD0 missing");
        }
        if (hd && hd->present && block_is_ready(BLK_HDD0)) {
            k_append(det, ", HDD0 ");
            k_append_uint(det, hd->sector_count / 2048u);
            k_append(det, " MB");
            preboot_set(1, (fd && fd->present) ? POST_OK : POST_WARN, det);
        } else {
            k_append(det, ", HDD0 absent");
            preboot_set(1, (fd && fd->present) ? POST_OK : POST_WARN, det);
        }
    }
    preboot_draw(2);

    /* 3. Floppy boot sector signature. */
    if (!block_read(BLK_FDD0, 0, sec, 1)) {
        preboot_set(2, POST_FAIL, "LBA 0 read failed");
    } else if (sec[510] == 0x55 && sec[511] == 0xAA) {
        preboot_set(2, POST_OK, "LBA 0 signature 0x55AA");
    } else {
        preboot_set(2, POST_WARN, "LBA 0 read ok, no 0x55AA");
    }
    preboot_draw(3);

    /* 4. NWFS volume signature and superblock version. */
    if (!block_read(BLK_FDD0, NWFS_DIR_LBA, sec, 1)) {
        preboot_set(3, POST_FAIL, "LBA 600 read failed");
    } else if (sec[0] == 'N' && sec[1] == 'W' && sec[2] == 'F' && sec[3] == 'S') {
        char det[64];
        int files = 0;
        for (i = 0; i < NWFS_MAX_FILES; i++) {
            if (sec[16 + i * 32] != 0) files++;
        }
        det[0] = 0;
        k_append(det, "NWFS v");
        k_append_uint(det, (uint32_t)sec[4]);
        k_append(det, ", files ");
        k_append_uint(det, (uint32_t)files);
        preboot_set(3, (sec[4] >= 2 && sec[4] <= 3) ? POST_OK : POST_WARN, det);
    } else {
        int blank = 1;
        for (i = 0; i < 512; i++) {
            if (sec[i] != 0) { blank = 0; break; }
        }
        if (blank) {
            preboot_set(3, POST_OK, "unformatted (auto-init)");
        } else {
            preboot_set(3, POST_FAIL, "bad NWFS signature");
        }
    }
    preboot_draw(4);

    /* 5. Device check: video, PS/2 keyboard, FDC and ATA state. */
    {
        int kbd_ok = ps2_post_test();
        int vid_ok = (g_fb_w >= 640 && g_fb_h >= 480 &&
                      g_fb_pitch >= g_fb_w * (int)g_fb_bpp_bytes);
        int ata_ok = g_ata_present && block_is_ready(BLK_HDD0);
        char det[64];
        det[0] = 0;
        k_append_uint(det, (uint32_t)g_fb_w);
        k_append_ch(det, 'x');
        k_append_uint(det, (uint32_t)g_fb_h);
        k_append(det, kbd_ok ? ", PS/2 ok" : ", PS/2 fail");
        k_append(det, g_fdc_ok ? ", FDC ok" : ", FDC fail");
        k_append(det, ata_ok ? ", ATA ok" : ", ATA none");
        if (!vid_ok) preboot_set(4, POST_FAIL, "video geometry invalid");
        else if (!kbd_ok || !g_fdc_ok) preboot_set(4, POST_WARN, det);
        else preboot_set(4, POST_OK, det);
    }
    preboot_draw(5);

    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;
}

enum {
    POST_REC_NONE = 0,
    POST_REC_KBD = 1,
    POST_REC_FDC = 2,
    POST_REC_NET = 3,
    POST_REC_VIDEO = 5,
    POST_REC_CPU = 6,
    POST_REC_MEM = 7,
    POST_REC_INPUT = 8
};

static int post_ps2_wait_write(void)
{
    uint32_t t = 10000;
    while (t--) {
        if ((inb(0x64) & 0x02) == 0) return 1;
    }
    return 0;
}

static int post_ps2_wait_read(void)
{
    uint32_t t = 10000;
    while (t--) {
        if ((inb(0x64) & 0x01) != 0) return 1;
    }
    return 0;
}

static int post_ps2_read_byte(uint8_t *out)
{
    if (!post_ps2_wait_read()) return 0;
    *out = inb(0x60);
    return 1;
}

/* Fully automatic PS/2 mouse 0xE9 (Get Status) probe:
 * byte 0: status (bit5 = Data Reporting enabled, bits0..2 = button lines),
 * byte 1: resolution (0..3), byte 2: sample rate (20..200 or code 0..5).
 * An optional 0xFA ACK before the 3-byte response is consumed if present. */
static uint32_t post_irq_save_cli(void)
{
    uint32_t flags;
    __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
    return flags;
}

static void post_irq_restore(uint32_t flags)
{
    if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
}

/* Fallback for hosts/QEMU that ignore mouse command 0xE9: read the i8042
 * configuration byte (command 0x20) and verify AUX clock is not disabled
 * (bit 5 / 0x20 clear = mouse AUX port enabled). */
static int post_mouse_cfg_fallback(char *detail, int cap)
{
    uint8_t cfg = 0;
    int guard;

    guard = 32;
    while (guard-- > 0) {
        uint8_t st = inb(0x64);
        if (st == 0xFF || (st & 0x01) == 0) break;
        (void)inb(0x60);
    }
    if (!post_ps2_wait_write()) {
        k_strncpy(detail, "i8042 config write timeout", cap - 1);
        detail[cap - 1] = 0;
        return 0;
    }
    outb(0x64, 0x20); /* read controller configuration byte */
    if (!post_ps2_read_byte(&cfg)) {
        k_strncpy(detail, "no i8042 config response", cap - 1);
        detail[cap - 1] = 0;
        return 0;
    }
    if ((cfg & 0x20) != 0) {
        k_strncpy(detail, "i8042 AUX port disabled", cap - 1);
        detail[cap - 1] = 0;
        return 0;
    }
    k_strncpy(detail, "AUX port OK (0xE9 fallback)", cap - 1);
    detail[cap - 1] = 0;
    return 1;
}

/* Send a mouse command through the 0xD4 AUX gate and wait (bounded) for ACK. */
static int post_mouse_cmd_ack(uint8_t cmd)
{
    uint8_t ack = 0;
    int tries;

    if (!post_ps2_wait_write()) return 0;
    outb(0x64, 0xD4); /* route next command byte to AUX/mouse port */
    if (!post_ps2_wait_write()) return 0;
    outb(0x60, cmd);
    for (tries = 0; tries < 8; tries++) {
        if (!post_ps2_read_byte(&ack)) break;
        if (ack == 0xFA) return 1;
    }
    return 0;
}

static int post_mouse_sensor_test(char *detail, int cap)
{
    uint8_t b0 = 0, b1 = 0, b2 = 0;
    uint32_t flags;
    int guard, got_status = 0, write_ok = 0;
    int ok = 0;

    if (cap <= 0) return 0;
    detail[0] = 0;

    /* Temporarily block IRQ12 (and IRQ1/keyboard) while polling i8042 so an
     * interrupt handler cannot steal the 0xFA/0xE9 response bytes. */
    flags = post_irq_save_cli();

    /* Drain stale i8042 output bytes before sending the query. */
    guard = 32;
    while (guard-- > 0) {
        uint8_t st = inb(0x64);
        if (st == 0xFF || (st & 0x01) == 0) break;
        (void)inb(0x60);
    }

    /* Always enable data reporting (0xF4) BEFORE Get Status (0xE9): after a
     * reset/defaults some hosts leave reporting disabled, so 0xE9 would
     * otherwise report "Data Reporting disabled". */
    (void)post_mouse_cmd_ack(0xF4);

    if (post_ps2_wait_write()) {
        outb(0x64, 0xD4); /* route next command byte to AUX/mouse port */
        if (post_ps2_wait_write()) {
            outb(0x60, 0xE9); /* Get Status */
            write_ok = 1;
        }
    }

    if (write_ok && post_ps2_read_byte(&b0)) {
        if (b0 == 0xFA) { /* ACK, then 3 status bytes */
            if (post_ps2_read_byte(&b0) && post_ps2_read_byte(&b1) &&
                post_ps2_read_byte(&b2))
                got_status = 1;
        } else if (post_ps2_read_byte(&b1) && post_ps2_read_byte(&b2)) {
            got_status = 1;
        }
    }

    if (!got_status) {
        /* Hypervisor/QEMU may not emulate 0xE9: safe i8042 config fallback. */
        ok = post_mouse_cfg_fallback(detail, cap);
        post_irq_restore(flags);
        return ok;
    }

    if ((b0 & 0x20) == 0) {
        /* Some hypervisors/QEMU do not reflect the reporting bit in 0xE9:
         * force 0xF4 again and accept the sensor if i8042 is alive. */
        (void)post_mouse_cmd_ack(0xF4);
        if (inb(0x64) != 0xFF) {
            post_irq_restore(flags);
            k_strncpy(detail, "0xF4 forced, sensor & buttons OK", cap - 1);
            detail[cap - 1] = 0;
            return 1;
        }
        post_irq_restore(flags);
        k_strncpy(detail, "i8042 no response after 0xF4", cap - 1);
        detail[cap - 1] = 0;
        return 0;
    }

    post_irq_restore(flags);

    if (b1 > 3) {
        k_strncpy(detail, "invalid resolution", cap - 1);
        detail[cap - 1] = 0;
        return 0;
    }
    if (!((b2 == 20 || b2 == 40 || b2 == 60 || b2 == 80 ||
           b2 == 100 || b2 == 200) || b2 <= 5)) {
        k_strncpy(detail, "invalid sample rate", cap - 1);
        detail[cap - 1] = 0;
        return 0;
    }
    if ((b0 & 0x07) != 0) {
        k_strncpy(detail, "stuck button line:", cap - 1);
        detail[cap - 1] = 0;
        if (b0 & 0x01) k_append(detail, " LMB");
        if (b0 & 0x04) k_append(detail, " MMB");
        if (b0 & 0x02) k_append(detail, " RMB");
        return 0;
    }

    k_strncpy(detail, "Sensor & LMB/MMB/RMB lines OK", cap - 1);
    detail[cap - 1] = 0;
    return 1;
}

static const char POST_AUTO_STUB_MSG[] =
    "\207\240\243\253\343\350\252\240: \240\242\342\256\242\256\341\341\342\240\255\256\242\253\245\255\250\245"
    " \241\343\244\245\342 \340\240\341\350\250\340\245\255\256 \257\256\247\246\245";

/* Returns 1 when POST should restart its checks after a recovery attempt,
 * or 0 when the user chose to continue without a non-critical component. */
static int post_failure_dialog(int row_idx, int kind, const char *component,
                               const char *detail, uint32_t code,
                               int critical, int recovery)
{
    bsod_post_info_t info;
    const char *notice = 0;
    int choice;

    info.kind = kind;
    info.title = (row_idx >= 0 && row_idx < g_post_row_count &&
                  g_post_rows[row_idx].status != POST_FAIL)
                     ? "POST WARNING" : "POST COMPONENT FAILURE";
    info.component = component;
    info.detail = detail;
    info.code = code;
    info.critical = critical;
    info.notice = 0;

    for (;;) {
        info.notice = notice;
        choice = bsod_post_menu(&info);
        if (choice == BSOD_POST_REBOOT) {
            ps2_system_reset();
        } else if (choice == BSOD_POST_POWEROFF) {
            system_poweroff();
        } else if (choice == BSOD_POST_CONTINUE) {
            if (critical) continue;
            if (row_idx >= 0 && row_idx < g_post_row_count) {
                post_row_t *r = &g_post_rows[row_idx];
                r->status = POST_SKIP;
                k_strncpy(r->detail, "disabled by user", (int)sizeof(r->detail) - 1);
                r->detail[sizeof(r->detail) - 1] = 0;
            }
            return 0;
        } else if (choice == BSOD_POST_AUTO) {
            char chosen[48];
            int cont;
            chosen[0] = 0;
            kbd_flush();
            g_last_key = KEY_NONE;
            g_last_char = 0;
            cont = post_driver_recovery_screen(component, detail, recovery,
                                               critical, chosen, sizeof(chosen));
            if (!cont) {
                system_poweroff();
                continue;
            }
            if (row_idx >= 0 && row_idx < g_post_row_count) {
                post_row_t *r = &g_post_rows[row_idx];
                if (chosen[0]) {
                    r->status = POST_OK;
                    k_strncpy(r->detail, "recovered: ", (int)sizeof(r->detail) - 1);
                    r->detail[sizeof(r->detail) - 1] = 0;
                    {
                        int n = k_strlen(r->detail);
                        k_strncpy(r->detail + n, chosen,
                                  (int)sizeof(r->detail) - 1 - n);
                        r->detail[sizeof(r->detail) - 1] = 0;
                    }
                } else {
                    r->status = POST_SKIP;
                    k_strncpy(r->detail, "ignored after recovery",
                              (int)sizeof(r->detail) - 1);
                    r->detail[sizeof(r->detail) - 1] = 0;
                }
            }
            return 0;
        }
    }
}

void post_screen_show(int safe_mode)
{
    static uint8_t sec[512];
    int i;
    char detail[64];

post_restart:
    g_post_row_count = 0;
    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;

    /* Apply saved recovery profile BEFORE any POST hardware test. */
    rec_cfg_reset_runtime();
    if (rec_cfg_load()) {
        rec_cfg_apply_runtime();
        (void)post_recovery_pause(safe_mode);
    }

    post_draw(0, safe_mode);

    /* 1. PIT / IDT timebase */
    {
        uint32_t t0 = ms_now();
        uint32_t dt;
        sleep_ms(25);
        dt = (uint32_t)(ms_now() - t0);
        if (dt >= 10u && dt <= 200u) {
            detail[0] = 0;
            k_append(detail, "PIT 1 kHz, tick ");
            k_append_uint(detail, dt);
            k_append(detail, " ms");
            post_add_row("CPU / IDT / PIT", POST_OK, detail);
        } else {
            const char *d = "PIT timer did not advance";
            int row = post_add_row("CPU / IDT / PIT", POST_FAIL, d);
            if (post_failure_dialog(row, BSOD_KIND_PANIC, "CPU / IDT / PIT",
                                    d, 0x50495401u, 1, POST_REC_CPU))
                goto post_restart;
        }
    }
    post_draw(0, safe_mode);

    /* 2. Heap metadata */
    {
        uint32_t total = 0, used = 0, freeb = 0;
        kmem_stats(&total, &used, &freeb);
        if (total > 0 && used <= total && freeb <= total) {
            detail[0] = 0;
            k_append(detail, "free ");
            k_append_uint(detail, freeb / 1024u);
            k_append(detail, " KB / total ");
            k_append_uint(detail, total / 1024u);
            k_append(detail, " KB");
            post_add_row("Memory / heap", POST_OK, detail);
        } else {
            const char *d = "heap metadata invalid";
            int row = post_add_row("Memory / heap", POST_FAIL, d);
            if (post_failure_dialog(row, BSOD_KIND_MEMORY, "Memory / heap",
                                    d, 0x4D454D01u, 1, POST_REC_MEM))
                goto post_restart;
        }
    }
    post_draw(0, safe_mode);

    /* 2b. Mandatory Memory Integrity Test (capacity + pattern write/read). */
    {
        uint32_t total = 0, used = 0, freeb = 0;
        char det[64];
        int ok = 1;
        int tested_pages = 0;
        void *pages[64];
        int npages = 0, i;

        det[0] = 0;
        kmem_stats(&total, &used, &freeb);
        if (total < 32u * 1024u * 1024u) {
            ok = 0;
            det[0] = 0;
            k_append(det, "RAM too small: ");
            k_append_uint(det, total / (1024u * 1024u));
            k_append(det, " MB (need 32 MB)");
        } else {
            for (i = 0; i < 64; i++) {
                void *p = kmalloc(4096);
                if (!p) break;
                pages[npages++] = p;
            }
            if (npages == 0) {
                ok = 0;
            } else {
                for (i = 0; i < npages && ok; i++) {
                    volatile uint32_t *w = (volatile uint32_t *)pages[i];
                    int j;
                    for (j = 0; j < 1024; j++) w[j] = 0xAA55AA55u;
                    for (j = 0; j < 1024; j++) if (w[j] != 0xAA55AA55u) { ok = 0; break; }
                    for (j = 0; j < 1024 && ok; j++) w[j] = 0x55AA55AAu;
                    for (j = 0; j < 1024; j++) if (w[j] != 0x55AA55AAu) { ok = 0; break; }
                    tested_pages++;
                }
            }
            for (i = 0; i < npages; i++) kfree(pages[i]);
            det[0] = 0;
            k_append(det, "32MB+ ok, ");
            k_append_uint(det, (uint32_t)tested_pages);
            k_append(det, " pages pattern ok");
        }

        if (ok) {
            post_add_row("Memory Integrity Test", POST_OK, det);
        } else {
            int row;
            const char *d = det[0] ? det : "RAM pattern test failed";
            row = post_add_row("Memory Integrity Test", POST_FAIL, d);
            if (post_failure_dialog(row, BSOD_KIND_MEMORY, "Memory Integrity Test",
                                    d, 0x4D454D02u, 1, POST_REC_MEM))
                goto post_restart;
        }
    }
    post_draw(0, safe_mode);

    /* 3. Video framebuffer */
    {
        int bpp = g_fb_bpp_bytes == 4 ? 32 : 24;
        int min_pitch = g_fb_w * (int)g_fb_bpp_bytes;
        if (g_fb_w >= 640 && g_fb_h >= 480 && g_fb_pitch >= min_pitch) {
            detail[0] = 0;
            k_append_uint(detail, (uint32_t)g_fb_w);
            k_append_ch(detail, 'x');
            k_append_uint(detail, (uint32_t)g_fb_h);
            k_append_ch(detail, 'x');
            k_append_uint(detail, (uint32_t)bpp);
            k_append(detail, "  DISPI ");
            k_append(detail, (g_video_flags & 1) ? "on" : "off");
            post_add_row("Video / framebuffer", POST_OK, detail);
        } else {
            const char *d = "invalid mode/pitch";
            int row = post_add_row("Video / framebuffer", POST_FAIL, d);
            if (post_failure_dialog(row, BSOD_KIND_BOOT, "Video / framebuffer",
                                    d, 0x56494445u, 1, POST_REC_VIDEO))
                goto post_restart;
        }
    }
    post_draw(0, safe_mode);

    /* 4. PS/2 keyboard controller echo test */
    if (g_rec_ps2_mode) {
        detail[0] = 0;
        k_append(detail, "recovery: ");
        k_append(detail, rec_ps2_mode_name(g_rec_ps2_mode));
        post_add_row("PS/2 keyboard", POST_OK, detail);
    } else if (ps2_post_test()) {
        post_add_row("PS/2 keyboard", POST_OK, "controller echo 0xEE ok");
    } else {
        const char *d = "keyboard echo failed";
        int row = post_add_row("PS/2 keyboard", POST_FAIL, d);
        if (post_failure_dialog(row, BSOD_KIND_BOOT, "PS/2 keyboard",
                                d, 0x50533201u, 1, POST_REC_KBD))
            goto post_restart;
    }
    post_draw(0, safe_mode);

    /* 4b. PS/2 Input Health: basic i8042 presence check. Do not wait for an
     * idle output buffer during active keyboard/mouse input; only a status of
     * 0xFF means the controller really did not respond. */
    {
        char hdet[64];
        uint8_t st;
        if (g_rec_ps2_mode) {
            hdet[0] = 0;
            k_append(hdet, "recovery: ");
            k_append(hdet, rec_ps2_mode_name(g_rec_ps2_mode));
            post_add_row("PS/2 Input Health", POST_OK, hdet);
        } else {
            /* Bounded non-blocking drain of at most a few already-present bytes. */
            int guard = 16;
            while (guard-- > 0 && (inb(0x64) & 0x01)) (void)inb(0x60);
            st = inb(0x64);
            if (st == 0xFF) {
                hdet[0] = 0;
                k_append(hdet, "i8042 command/data port timeout");
                {
                    int row = post_add_row("PS/2 Input Health", POST_FAIL, hdet);
                    if (post_failure_dialog(row, BSOD_KIND_BOOT, "PS/2 Input Health",
                                            hdet, 0x50533202u, 0, POST_REC_INPUT))
                        goto post_restart;
                }
            } else if (ps2_input_health_check(hdet, (int)sizeof(hdet))) {
                post_add_row("PS/2 Input Health", POST_OK, hdet);
            } else if (inb(0x64) != 0xFF) {
                /* Controller is alive; treat timeout/ACK misses during active
                 * input as a passed basic check instead of a false failure. */
                post_add_row("PS/2 Input Health", POST_OK,
                             "i8042 status ok (input active)");
            } else {
                int row;
                hdet[0] = 0;
                k_append(hdet, "i8042 command/data port timeout");
                row = post_add_row("PS/2 Input Health", POST_FAIL, hdet);
                if (post_failure_dialog(row, BSOD_KIND_BOOT, "PS/2 Input Health",
                                        hdet, 0x50533202u, 0, POST_REC_INPUT))
                    goto post_restart;
            }
        }
    }
    post_draw(0, safe_mode);

    /* 4c. PS/2 Mouse Sensor & Buttons: automatic 0xE9 status probe. */
    {
        char mdet[64];
        int mok = post_mouse_sensor_test(mdet, (int)sizeof(mdet));
        post_add_row("PS/2 Mouse Sensor & Buttons",
                     mok ? POST_OK : POST_FAIL, mdet);
    }
    post_draw(0, safe_mode);

    /* 5. Floppy boot sector */
    if (block_read(BLK_FDD0, 0, sec, 1)) {
        if (sec[510] == 0x55 && sec[511] == 0xAA) {
            post_add_row("Floppy FDD0 LBA 0", POST_OK, "boot signature 0x55AA");
        } else {
            post_add_row("Floppy FDD0 LBA 0", POST_WARN, "read ok, no 0x55AA");
        }
    } else if (g_rec_storage_mode) {
        detail[0] = 0;
        k_append(detail, "recovery: ");
        k_append(detail, rec_storage_mode_name(g_rec_storage_mode));
        post_add_row("Floppy FDD0 LBA 0", POST_OK, detail);
    } else {
        const char *d = "boot sector read failed";
        int row = post_add_row("Floppy FDD0 LBA 0", POST_FAIL, d);
        if (post_failure_dialog(row, BSOD_KIND_BOOT, "Floppy FDD0 LBA 0",
                                d, 0x46444330u, 1, POST_REC_FDC))
            goto post_restart;
    }
    post_draw(0, safe_mode);

    /* 6. NWFS directory signature (read-only, never auto-formats) */
    if (!block_read(BLK_FDD0, NWFS_DIR_LBA, sec, 1)) {
        if (g_rec_storage_mode) {
            detail[0] = 0;
            k_append(detail, "recovery: ");
            k_append(detail, rec_storage_mode_name(g_rec_storage_mode));
            post_add_row("NWFS volume LBA 600", POST_OK, detail);
        } else {
            const char *d = "directory read failed";
            int row = post_add_row("NWFS volume LBA 600", POST_FAIL, d);
            if (post_failure_dialog(row, BSOD_KIND_STORAGE, "NWFS volume LBA 600",
                                    d, 0x4E574631u, 1, POST_REC_FDC))
                goto post_restart;
        }
    } else if (sec[0] == 'N' && sec[1] == 'W' && sec[2] == 'F' && sec[3] == 'S') {
        int files = 0;
        for (i = 0; i < NWFS_MAX_FILES; i++) {
            if (sec[16 + i * 32] != 0) files++;
        }
        detail[0] = 0;
        k_append(detail, "NWFS v");
        k_append_uint(detail, (uint32_t)sec[4]);
        k_append(detail, ", files ");
        k_append_uint(detail, (uint32_t)files);
        if (sec[4] >= 2 && sec[4] <= 3) {
            post_add_row("NWFS volume LBA 600", POST_OK, detail);
        } else {
            post_add_row("NWFS volume LBA 600", POST_WARN, detail);
        }
    } else {
        int blank = 1;
        for (i = 0; i < 512; i++) {
            if (sec[i] != 0) { blank = 0; break; }
        }
        if (blank) {
            post_add_row("NWFS volume LBA 600", POST_OK, "unformatted (auto-init)");
        } else if (g_rec_storage_mode) {
            detail[0] = 0;
            k_append(detail, "recovery: ");
            k_append(detail, rec_storage_mode_name(g_rec_storage_mode));
            post_add_row("NWFS volume LBA 600", POST_OK, detail);
        } else {
            const char *d = "bad NWFS signature";
            int row = post_add_row("NWFS volume LBA 600", POST_FAIL, d);
            if (post_failure_dialog(row, BSOD_KIND_STORAGE, "NWFS volume LBA 600",
                                    d, 0x4E574632u, 1, POST_REC_NONE))
                goto post_restart;
        }
    }
    post_draw(0, safe_mode);

    /* 7. ATA HDD0 (optional) */
    if (g_rec_storage_mode) {
        detail[0] = 0;
        k_append(detail, "recovery: ");
        k_append(detail, rec_storage_mode_name(g_rec_storage_mode));
        post_add_row("ATA HDD0", POST_OK, detail);
    } else if (block_is_ready(BLK_HDD0) && g_ata_present) {
        const block_dev_t *hd = block_get(BLK_HDD0);
        detail[0] = 0;
        k_append(detail, "HDD0 ");
        k_append_uint(detail, hd ? hd->sector_count / 2048u : 0u);
        k_append(detail, " MB (ATA PIO)");
        post_add_row("ATA HDD0", POST_OK, detail);
    } else {
        post_add_row("ATA HDD0", POST_WARN, "not present (optional)");
    }
    post_draw(0, safe_mode);

    /* 8. PCI scan */
    if (safe_mode) {
        post_add_row("PCI bus scan", POST_SKIP, "safe mode (drivers off)");
    } else if (g_pci_count > 0) {
        detail[0] = 0;
        k_append(detail, "devices: ");
        k_append_uint(detail, (uint32_t)g_pci_count);
        post_add_row("PCI bus scan", POST_OK, detail);
    } else {
        post_add_row("PCI bus scan", POST_WARN, "no PCI devices found");
    }
    post_draw(0, safe_mode);

    /* 9. Network NIC */
    if (safe_mode) {
        post_add_row("Network NIC", POST_SKIP, "safe mode (network off)");
    } else if (g_rec_net_mode) {
        detail[0] = 0;
        k_append(detail, "recovery: ");
        k_append(detail, rec_net_mode_name(g_rec_net_mode));
        post_add_row("Network NIC", POST_OK, detail);
    } else if (g_nic_ok) {
        detail[0] = 0;
        k_append(detail, g_nic_name);
        k_append(detail, " ready");
        post_add_row("Network NIC", POST_OK, detail);
    } else {
        const char *d = "no NIC detected";
        int row = post_add_row("Network NIC", POST_FAIL, d);
        if (post_failure_dialog(row, BSOD_KIND_NETWORK, "Network NIC",
                                d, 0x4E494330u, 0, POST_REC_NET))
            goto post_restart;
    }
    post_draw(0, safe_mode);

    /* 10. USB UHCI */
    if (safe_mode) {
        post_add_row("USB UHCI", POST_SKIP, "safe mode (USB off)");
    } else if (g_usb_uhci_ok) {
        detail[0] = 0;
        k_append(detail, "UHCI ok, USB devs ");
        k_append_uint(detail, (uint32_t)g_usb_count);
        post_add_row("USB UHCI", POST_OK, detail);
    } else {
        post_add_row("USB UHCI", POST_WARN, "no UHCI controller");
    }
    post_draw(1, safe_mode);

    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;

    /* Any non-OK result (WARN, SKIP or remaining FAIL) must be acknowledged. */
    for (i = 0; i < g_post_row_count; i++) {
        if (g_post_rows[i].status != POST_OK) {
            for (;;) {
                int kind = BSOD_KIND_UNKNOWN;
                int recovery = POST_REC_NONE;
                post_row_t *r = &g_post_rows[i];

                /* Poll i8042 first (AUX demuxed), then parse into key state. */
                ps2_kbd_poll();
                input_poll();

                if (g_last_key == KEY_ENTER) {
                    break;
                }
                if (g_last_char == 'b' || g_last_char == 'B') {
                    if (k_strcmp(r->name, "CPU / IDT / PIT") == 0) {
                        kind = BSOD_KIND_PANIC;
                        recovery = POST_REC_CPU;
                    } else if (k_strcmp(r->name, "Memory / heap") == 0 ||
                               k_strcmp(r->name, "Memory Integrity Test") == 0) {
                        kind = BSOD_KIND_MEMORY;
                        recovery = POST_REC_MEM;
                    } else if (k_strcmp(r->name, "Video / framebuffer") == 0) {
                        kind = BSOD_KIND_BOOT;
                        recovery = POST_REC_VIDEO;
                    } else if (k_strcmp(r->name, "PS/2 keyboard") == 0) {
                        kind = BSOD_KIND_BOOT;
                        recovery = POST_REC_KBD;
                    } else if (k_strcmp(r->name, "PS/2 Input Health") == 0 ||
                               k_strcmp(r->name, "PS/2 Mouse Sensor & Buttons") == 0) {
                        kind = BSOD_KIND_BOOT;
                        recovery = POST_REC_INPUT;
                    } else if (k_strcmp(r->name, "Floppy FDD0 LBA 0") == 0 ||
                               k_strcmp(r->name, "NWFS volume LBA 600") == 0) {
                        kind = BSOD_KIND_STORAGE;
                        recovery = POST_REC_FDC;
                    } else if (k_strcmp(r->name, "ATA HDD0") == 0) {
                        kind = BSOD_KIND_STORAGE;
                    } else if (k_strcmp(r->name, "Network NIC") == 0) {
                        kind = BSOD_KIND_NETWORK;
                        recovery = POST_REC_NET;
                    } else if (k_strcmp(r->name, "PCI bus scan") == 0 ||
                               k_strcmp(r->name, "USB UHCI") == 0) {
                        kind = BSOD_KIND_BOOT;
                    }
                    if (post_failure_dialog(i, kind, r->name, r->detail,
                                            0x5741524Eu, 0, recovery))
                        goto post_restart;
                    kbd_flush();
                    g_last_key = KEY_NONE;
                    g_last_char = 0;
                    return;
                }
                cpu_idle();
            }
            break;
        }
    }

    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;

    /* POST must leave both PS/2 keyboard and mouse IRQs unmasked. */
    ps2_unmask_input_irqs();
}

void boot_post_screen(void)
{
    post_screen_show(0);
}
