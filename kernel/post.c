/*
 * NWdisketteOS v1.0 - kernel/post.c
 *
 * Real Power-On Self-Test (POST) screen shown before entering the GUI.
 * Unlike a decorative splash, every line is backed by an actual check:
 * PIT/IDT timebase, heap metadata, video framebuffer, PS/2 keyboard echo,
 * FDC boot sector read, NWFS directory signature, ATA HDD presence,
 * PCI scan, network NIC and UHCI USB controller status.
 *
 * Critical failures (heap, boot sector, corrupt NWFS) continue into the
 * matching Blue Screen of Death variant so the user sees what broke.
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

enum {
    POST_OK = 0,
    POST_WARN,
    POST_FAIL,
    POST_SKIP
};

#define POST_MAX_ROWS 10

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
        case POST_FAIL: return "[FAIL]";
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

static void post_draw(int complete, int safe_mode)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = sw >= 760 ? 48 : 24;
    int y, i;
    int stat_x, detail_x, detail_max;
    int pass = 0, warn = 0, fail = 0, skip = 0;
    int pct;

    fill_screen(0x06101Fu);
    fill_rect(0, 0, sw, 56, 0x0A1B33u);
    fill_rect(0, 56, sw, 2, 0x2B6CB0u);
    draw_text_t(margin, 16, "NWdisketteOS BIOS POST", 0x56D4E8u, 2);
    draw_text_t(sw - margin - (safe_mode ? 13 : 9) * 8, 24,
                safe_mode ? "SAFE MODE" : "NORMAL", safe_mode ? 0xF6C177u : 0x93C5FDu, 1);
    draw_text_t(margin, 72,
                "Power-On Self-Test: checking hardware and boot volume...",
                0xC7D2E5u, 1);
    fill_rect(margin, 94, sw - margin * 2, 1, 0x1E3A5Fu);

    stat_x = sw >= 760 ? 360 : 292;
    detail_x = stat_x + 72;
    detail_max = (sw - margin - detail_x) / 8;
    if (detail_max < 4) detail_max = 4;

    y = 112;
    for (i = 0; i < g_post_row_count; i++) {
        post_row_t *r = &g_post_rows[i];
        char det[68];
        int n = k_strlen(r->detail);
        draw_text_t(margin, y, r->name, 0xD7E0EEu, 1);
        draw_text_t(stat_x, y, post_status_text(r->status),
                    post_status_color(r->status), 1);
        if (n > detail_max) n = detail_max;
        if (n < 0) n = 0;
        {
            int j;
            for (j = 0; j < n; j++) det[j] = r->detail[j];
            det[n] = 0;
        }
        draw_text_t(detail_x, y, det, 0x7C8BA6u, 1);
        if (r->status == POST_OK) pass++;
        else if (r->status == POST_WARN) warn++;
        else if (r->status == POST_FAIL) fail++;
        else skip++;
        y += 28;
    }

    pct = complete ? 100 : (g_post_row_count * 100) / POST_MAX_ROWS;
    if (pct > 100) pct = 100;
    {
        int bw = sw - margin * 2;
        int by = sh > 520 ? 452 : sh - 96;
        if (by < y + 12) by = y + 8;
        if (by + 16 > sh - 54) by = sh - 70;
        draw_progress_bar(margin, by, bw > 520 ? 520 : bw, 14, pct,
                          0x22C55Eu, 0x0B1E36u, 0x7DD3FCu);
        if (complete) {
            char line[128];
            line[0] = 0;
            k_append(line, "POST complete: ");
            k_append_uint(line, (uint32_t)pass); k_append(line, " OK, ");
            k_append_uint(line, (uint32_t)warn); k_append(line, " warn, ");
            k_append_uint(line, (uint32_t)fail); k_append(line, " fail");
            if (skip) {
                k_append(line, ", ");
                k_append_uint(line, (uint32_t)skip); k_append(line, " skipped");
            }
            draw_text_t(margin, by + 24, line,
                        fail ? 0xFF6B6Bu : (warn ? 0xF6C177u : 0x5CE68Au), 1);
        }
    }
    draw_text_t(margin, sh - 30,
                "Real POST checks: PIT, heap, video, PS/2, FDC, NWFS, ATA, PCI, NIC, USB.",
                0x506680u, 1);
    swap_buffers();
}

static void post_add_row(const char *name, int status, const char *detail)
{
    post_row_t *r;
    if (g_post_row_count >= POST_MAX_ROWS) return;
    r = &g_post_rows[g_post_row_count++];
    r->name = name;
    r->status = status;
    k_strncpy(r->detail, detail ? detail : "", (int)sizeof(r->detail) - 1);
    r->detail[sizeof(r->detail) - 1] = 0;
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
    int margin = sw >= 760 ? 48 : 24;
    int i, y, pct;
    int bar_w = sw - margin * 2;
    int logo_w = 72 + 16 + 12 * 16; /* floppy icon + gap + title (scale 2) */
    int logo_x = (sw - logo_w) / 2;
    int detail_x = margin + 272;

    fill_screen(0x06101Fu);
    fill_rect(0, 0, sw, 108, 0x0A1B33u);
    fill_rect(0, 108, sw, 2, 0x2B6CB0u);
    draw_floppy_icon(logo_x, 18, 1, 0x2E6FE8u, 0xF2F6FCu, 0xC0C8D8u);
    draw_text_t(logo_x + 88, 34, "NWdisketteOS", 0x56D4E8u, 2);
    draw_text_t(logo_x + 88, 60, "PRE-BOOT SYSTEM SCAN", 0x93C5FDu, 1);

    y = 136;
    for (i = 0; i < PREBOOT_STEPS; i++) {
        if (i < completed) {
            draw_text_t(margin, y, preboot_step_name(i), 0xD7E0EEu, 1);
            draw_text_t(margin + 208, y, post_status_text(g_preboot_status[i]),
                        post_status_color(g_preboot_status[i]), 1);
            draw_text_t(detail_x, y, g_preboot_detail[i], 0x7C8BA6u, 1);
        } else {
            draw_text_t(margin, y, preboot_step_name(i), 0x506680u, 1);
            draw_text_t(margin + 208, y, "[ .. ]", 0x506680u, 1);
        }
        y += 30;
    }

    pct = completed * 100 / PREBOOT_STEPS;
    if (pct > 100) pct = 100;
    if (bar_w > 620) bar_w = 620;
    draw_progress_bar(margin, y + 16, bar_w, 18, pct,
                      0x22C55Eu, 0x0B1E36u, 0x7DD3FCu);
    {
        char pct_line[32];
        pct_line[0] = 0;
        k_append_uint(pct_line, (uint32_t)pct);
        k_append(pct_line, "% complete");
        draw_text_t(margin, y + 46, pct_line, 0x93C5FDu, 1);
    }
    draw_text_t(margin, sh - 30,
                "Real checks: heap, FDC/ATA, boot sector, NWFS superblock, devices.",
                0x506680u, 1);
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

void post_screen_show(int safe_mode)
{
    static uint8_t sec[512];
    int i;
    int critical_kind = -1;
    const char *critical_msg = 0;
    uint32_t critical_code = 0;
    char detail[64];

    g_post_row_count = 0;
    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;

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
            post_add_row("CPU / IDT / PIT", POST_FAIL, "PIT timer did not advance");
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
            post_add_row("Memory / heap", POST_FAIL, "heap metadata invalid");
            critical_kind = BSOD_KIND_MEMORY;
            critical_msg = "POST: heap metadata check failed";
            critical_code = 0x4D454D01u;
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
            post_add_row("Video / framebuffer", POST_FAIL, "invalid mode/pitch");
            critical_kind = BSOD_KIND_BOOT;
            critical_msg = "POST: framebuffer geometry is invalid";
            critical_code = 0x56494445u;
        }
    }
    post_draw(0, safe_mode);

    /* 4. PS/2 keyboard controller echo test */
    if (ps2_post_test()) {
        post_add_row("PS/2 keyboard", POST_OK, "controller echo 0xEE ok");
    } else {
        post_add_row("PS/2 keyboard", POST_FAIL, "keyboard echo failed");
    }
    post_draw(0, safe_mode);

    /* 5. Floppy boot sector */
    if (block_read(BLK_FDD0, 0, sec, 1)) {
        if (sec[510] == 0x55 && sec[511] == 0xAA) {
            post_add_row("Floppy FDD0 LBA 0", POST_OK, "boot signature 0x55AA");
        } else {
            post_add_row("Floppy FDD0 LBA 0", POST_WARN, "read ok, no 0x55AA");
        }
    } else {
        post_add_row("Floppy FDD0 LBA 0", POST_FAIL, "boot sector read failed");
        if (critical_kind < 0) {
            critical_kind = BSOD_KIND_BOOT;
            critical_msg = "POST: cannot read floppy boot sector LBA 0";
            critical_code = 0x46444330u;
        }
    }
    post_draw(0, safe_mode);

    /* 6. NWFS directory signature (read-only, never auto-formats) */
    if (!block_read(BLK_FDD0, NWFS_DIR_LBA, sec, 1)) {
        post_add_row("NWFS volume LBA 600", POST_FAIL, "directory read failed");
        if (critical_kind < 0) {
            critical_kind = BSOD_KIND_STORAGE;
            critical_msg = "POST: cannot read NWFS directory at LBA 600";
            critical_code = 0x4E574631u;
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
        } else {
            post_add_row("NWFS volume LBA 600", POST_FAIL, "bad NWFS signature");
            if (critical_kind < 0) {
                critical_kind = BSOD_KIND_STORAGE;
                critical_msg = "POST: NWFS signature missing at LBA 600";
                critical_code = 0x4E574632u;
            }
        }
    }
    post_draw(0, safe_mode);

    /* 7. ATA HDD0 (optional) */
    if (block_is_ready(BLK_HDD0) && g_ata_present) {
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
    } else if (g_nic_ok) {
        detail[0] = 0;
        k_append(detail, g_nic_name);
        k_append(detail, " ready");
        post_add_row("Network NIC", POST_OK, detail);
    } else {
        post_add_row("Network NIC", POST_WARN, "no NIC detected (optional)");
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

    if (critical_kind >= 0) {
        bsod_show(critical_kind, 0, critical_msg, critical_code, 0);
    }
}

void boot_post_screen(void)
{
    post_screen_show(0);
}
