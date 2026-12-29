#include <stdint.h>
#include "boot_menu.h"
#include "nw_boot.h"
#include "ata.h"
#include "block.h"
#include "nwfs.h"
#include "drivers.h"
#include "nw_input.h"
#include "nw_ui.h"
#include "nw_video.h"
#include "nw_io.h"
#include "nw_lib.h"

int g_safe_mode = 0;
uint32_t g_last_error = 0;

#define BM_BG      0x07111Fu
#define BM_PANEL   0x0F1B2Eu
#define BM_BORDER  0x3A6EA5u

static void bm_center(int y, const char *s, uint32_t color, int scale)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int x = (sw - k_strlen(s) * 8 * scale) / 2;
    if (x < 0) x = 0;
    draw_text_t(x, y, s, color, scale);
}

static void bm_begin(const char *title)
{
    int sw = g_sw > 0 ? g_sw : 800;
    fill_screen(BM_BG);
    fill_rect(0, 0, sw, 4, BM_BORDER);
    draw_text_t(24, 20, title, 0x56D4E8u, 2);
    draw_rect(20, 48, sw - 40, 1, BM_BORDER);
}

static void bm_end(void)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    (void)sw;
    draw_text_t(24, sh - 24, "Press any key to return to the boot menu...", 0x7C8BA6u, 1);
    swap_buffers();
    wait_key_simple();
}

void wait_key_simple(void)
{
    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;
    for (;;) {
        input_poll();
        if (g_last_key != KEY_NONE || g_last_char != 0) break;
        cpu_idle();
    }
    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;
}

void draw_console_menu(int selected)
{
    static const char *items[7] = {
        "1. Disk scan / bad sectors",
        "2. Sector map",
        "3. Recovery tools",
        "4. File recovery",
        "5. Install to HDD",
        "6. Boot NWdisketteOS",
        "7. Boot NWdisketteOS (safe mode)"
    };
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int panel_w, panel_h, panel_x, panel_y, row_x, row_w, row_y, row_h;
    int i, y, foot_y;

    if (selected < 0 || selected > 6) selected = 0;

    panel_w = sw - 80;
    if (panel_w > 680) panel_w = 680;
    if (panel_w < 300) panel_w = sw - 20;
    panel_h = sh < 520 ? 350 : 410;
    panel_x = (sw - panel_w) / 2;
    panel_y = (sh - panel_h) / 2 - 10;
    if (panel_y < 64) panel_y = 64;
    if (panel_y + panel_h > sh - 30) panel_y = sh - panel_h - 30;
    if (panel_y < 8) panel_y = 8;

    fill_screen(BM_BG);
    fill_rect(0, 0, sw, 5, BM_BORDER);
    bm_center(panel_y - 44, "NWdisketteOS Boot Menu", 0x56D4E8u, 2);
    bm_center(panel_y - 20, "Select an action (Up/Down + Enter, or press 1-7)", 0xD7E0EEu, 1);

    draw_bevel(panel_x, panel_y, panel_w, panel_h, BM_PANEL, 0x2B4466u, 0x050A12u);

    row_x = panel_x + 20;
    row_w = panel_w - 40;
    row_y = panel_y + 20;
    row_h = 30;
    for (i = 0; i < 7; i++) {
        y = row_y + i * row_h;
        if (i == selected) {
            fill_rect(row_x, y, row_w, row_h, 0x1D4ED8u);
            draw_rect(row_x, y, row_w, row_h, 0x8AB4FFu);
            draw_text_t(row_x + 14, y + 11, items[i], 0xFFFFFFu, 1);
        } else {
            draw_text_t(row_x + 14, y + 11, items[i], 0xD7E0EEu, 1);
        }
    }

    foot_y = row_y + 7 * row_h + 12;
    if (foot_y + 34 <= panel_y + panel_h) {
        char line[128];
        line[0] = 0;
        k_append(line, "Floppy A: 1.44 MB    HDD0: ");
        if (block_is_ready(BLK_HDD0)) {
            const block_dev_t *hd = block_get(BLK_HDD0);
            if (hd) {
                k_append_uint(line, hd->sector_count / 2048u);
                k_append(line, " MB (");
                k_append_uint(line, hd->sector_count);
                k_append(line, " sectors)");
            } else {
                k_append(line, "ready");
            }
        } else {
            k_append(line, "not present");
        }
        draw_text_t(row_x, foot_y, line, 0x7C8BA6u, 1);
        if (g_ata_model[0]) {
            line[0] = 0;
            k_append(line, "ATA model: ");
            k_append(line, g_ata_model);
            draw_text_t(row_x, foot_y + 16, line, 0x5CE68Au, 1);
        }
    }

    bm_center(panel_y + panel_h + 14, "Esc: redraw menu", 0x7C8BA6u, 1);
    swap_buffers();
}

void screen_bad_sectors(void)
{
    const block_dev_t *fdd = block_get(BLK_FDD0);
    char line[128];
    uint8_t sec[512];
    int ok;
    bm_begin("Disk scan / bad sectors");
    line[0] = 0;
    k_append(line, "Floppy A (FDD0): ");
    if (fdd) {
        k_append(line, fdd->present ? "present" : "missing");
        k_append(line, ", ");
        k_append_uint(line, fdd->sector_count);
        k_append(line, " sectors (1.44 MB)");
    } else {
        k_append(line, "not registered");
    }
    draw_text_t(32, 76, line, 0xD7E0EEu, 1);
    ok = block_read(BLK_FDD0, 0, sec, 1);
    draw_text_t(32, 100, ok ? "Boot sector LBA 0 read: OK" : "Boot sector LBA 0 read: FAILED",
                ok ? 0x5CE68Au : 0xFF7B72u, 1);
    draw_text_t(32, 124, "Full surface scan is available from the OS recovery tools.", 0x7C8BA6u, 1);
    bm_end();
}

void screen_sector_map(void)
{
    static const char *map[] = {
        "LBA 0          : Boot sector / BPB",
        "LBA 1-4        : Stage2 bootloader",
        "LBA 5-...      : Kernel image",
        "LBA 600        : NWFS directory",
        "LBA 601-728    : NWFS file data slots",
        "LBA 1000-...   : Kernel backup copy",
        "LBA 2879       : Service recovery record"
    };
    int i;
    bm_begin("Floppy sector map");
    for (i = 0; i < 7; i++)
        draw_text_t(32, 72 + i * 22, map[i], i == 0 ? 0x56D4E8u : 0xD7E0EEu, 1);
    bm_end();
}

void screen_recovery(void)
{
    const block_dev_t *hd = block_get(BLK_HDD0);
    char line[128];
    bm_begin("Recovery tools");
    draw_text_t(32, 72, "System recovery information:", 0xF6C177u, 1);
    draw_text_t(32, 96, "  - Boot sector and kernel backup are stored on floppy.", 0xD7E0EEu, 1);
    draw_text_t(32, 116, "  - Service record at LBA 2879 contains kernel CRC.", 0xD7E0EEu, 1);
    line[0] = 0;
    k_append(line, "  - ATA HDD0: ");
    if (hd && hd->present && block_is_ready(BLK_HDD0)) {
        k_append(line, "ready, ");
        k_append_uint(line, hd->sector_count);
        k_append(line, " sectors (");
        k_append_uint(line, hd->sector_count / 2048u);
        k_append(line, " MB)");
    } else {
        k_append(line, "not available");
    }
    draw_text_t(32, 136, line, (hd && hd->present) ? 0x5CE68Au : 0xFF7B72u, 1);
    if (g_ata_model[0]) {
        line[0] = 0;
        k_append(line, "  - Model: ");
        k_append(line, g_ata_model);
        draw_text_t(32, 156, line, 0x7C8BA6u, 1);
    }
    draw_text_t(32, 196, "Use nwsh commands: hddinfo, hdd_test, clone_test", 0x7C8BA6u, 1);
    bm_end();
}

void screen_file_recovery(void)
{
    static nwfs_entry_t entries[NWFS_MAX_FILES];
    int n, i;
    char line[128];
    bm_begin("File recovery (NWFS)");
    n = nwfs_list(entries, NWFS_MAX_FILES);
    if (n <= 0) {
        draw_text_t(32, 80, n < 0 ? "Cannot read NWFS directory." : "NWFS directory is empty.", 0xF6C177u, 1);
    } else {
        line[0] = 0;
        k_append(line, "NWFS files found: ");
        k_append_uint(line, (uint32_t)n);
        draw_text_t(32, 72, line, 0x56D4E8u, 1);
        for (i = 0; i < n && i < NWFS_MAX_FILES; i++) {
            if (i >= 14) break;
            line[0] = 0;
            k_append(line, "  /");
            k_append(line, nwfs_dir_name(entries[i].dir));
            k_append_ch(line, '/');
            k_append(line, entries[i].name);
            k_append(line, "  ");
            k_append_uint(line, entries[i].size);
            k_append(line, " bytes");
            draw_text_t(32, 98 + i * 18, line, 0xD7E0EEu, 1);
        }
    }
    bm_end();
}

void screen_install_hdd(void)
{
    const block_dev_t *hd = block_get(BLK_HDD0);
    char line[128];
    bm_begin("Install NWdisketteOS to HDD");
    line[0] = 0;
    k_append(line, "Target: BLK_HDD0 (ATA primary master): ");
    if (hd && hd->present && block_is_ready(BLK_HDD0)) {
        k_append(line, "ready");
    } else {
        k_append(line, "not available");
    }
    draw_text_t(32, 76, line, (hd && hd->present) ? 0x5CE68Au : 0xFF7B72u, 1);
    if (hd && hd->present && block_is_ready(BLK_HDD0)) {
        line[0] = 0;
        k_append(line, "Capacity: ");
        k_append_uint(line, hd->sector_count);
        k_append(line, " sectors (");
        k_append_uint(line, hd->sector_count / 2048u);
        k_append(line, " MB)");
        draw_text_t(32, 98, line, 0xD7E0EEu, 1);
        if (g_ata_model[0]) {
            line[0] = 0;
            k_append(line, "Model: ");
            k_append(line, g_ata_model);
            draw_text_t(32, 118, line, 0x7C8BA6u, 1);
        }
        draw_text_t(32, 150, "After booting, use nwsh: clone_test / nwfs clone tools.", 0x7C8BA6u, 1);
    } else {
        draw_text_t(32, 108, "Attach build/hdd.img as IDE primary master and reboot.", 0x7C8BA6u, 1);
    }
    bm_end();
}

void boot_step1_scan(void) { /* boot animation stage kept minimal */ }
void boot_step2_logs(void) { /* boot animation stage kept minimal */ }
