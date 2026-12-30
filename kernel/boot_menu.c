#include <stdint.h>
#include <string.h>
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
#include "nw_irq.h"
#include "ps2.h"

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
        ps2_kbd_poll();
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
    uint32_t t0, t1;
    int bad = 0, good = 0;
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
    /* Real sector-by-sector scan via FDC */
    t0 = nwos_ticks();
    bad = 0; good = 0;
    if (fdd && fdd->present) {
        for (uint32_t lba = 0; lba < fdd->sector_count; lba++) {
            ps2_kbd_poll();
            if (!fdc_read_lba(lba, sec, 1)) {
                bad++;
            } else {
                good++;
            }
        }
    }
    t1 = nwos_ticks();
    draw_text_t(32, 124, "Full surface scan completed.", 0x7C8BA6u, 1);
    /* Report */
    {
        char rline[128];
        rline[0] = 0;
        k_append(rline, "Result: "); k_append_uint(rline, good); k_append(rline, " good, "); k_append_uint(rline, bad); k_append(rline, " bad sectors");
        draw_text_t(32, 140, rline, bad > 0 ? 0xFF7B72u : 0x5CE68Au, 1);
        {
            char eline[128];
            uint32_t elapsed = t1 - t0;
            eline[0] = 0;
            k_append(eline, "Elapsed: "); k_append_uint(eline, elapsed / 1000); k_append(eline, ".");
            k_append_uint(eline, elapsed % 1000); k_append(eline, "s");
            k_append(eline, " speed ~"); k_append_uint(eline, (good * 512) / (elapsed / 1000)); k_append(eline, " B/s");
            draw_text_t(32, 156, eline, 0x7C8BA6u, 1);
        }
    }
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
    for (i = 0; i < 7; i++) {
        ps2_kbd_poll();
        draw_text_t(32, 72 + i * 22, map[i], i == 0 ? 0x56D4E8u : 0xD7E0EEu, 1);
    }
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
    const block_dev_t *fd = block_get(BLK_FDD0);
    char line[128];
    uint8_t buf[512];
    uint32_t lba;
    uint32_t kernel_sectors;
    uint32_t need_sectors;
    int y;
    int ok;

    bm_begin("Install NWdisketteOS to HDD");
    y = 72;

    /* Stage 0: check source and target devices */
    line[0] = 0;
    k_append(line, "Source: BLK_FDD0 (floppy): ");
    if (fd && fd->present && block_is_ready(BLK_FDD0)) {
        k_append(line, "ready (");
        k_append_uint(line, fd->sector_count);
        k_append(line, " sectors)");
    } else {
        k_append(line, "not available");
    }
    draw_text_t(32, y, line, (fd && fd->present) ? 0x5CE68Au : 0xFF7B72u, 1);
    y += 20;

    line[0] = 0;
    k_append(line, "Target: BLK_HDD0 (ATA primary master): ");
    if (hd && hd->present && block_is_ready(BLK_HDD0)) {
        k_append(line, "ready");
    } else {
        k_append(line, "not available");
    }
    draw_text_t(32, y, line, (hd && hd->present && block_is_ready(BLK_HDD0)) ? 0x5CE68Au : 0xFF7B72u, 1);
    y += 20;

    if (!(fd && fd->present && block_is_ready(BLK_FDD0))) {
        draw_text_t(32, y, "Error: source floppy BLK_FDD0 is not ready. Installation aborted.", 0xFF7B72u, 1);
        bm_end();
        return;
    }

    if (!(hd && hd->present && block_is_ready(BLK_HDD0))) {
        draw_text_t(32, y, "Error: target HDD BLK_HDD0 is not ready. Installation aborted.", 0xFF7B72u, 1);
        draw_text_t(32, y + 18, "Attach build/hdd.img as IDE primary master and reboot.", 0x7C8BA6u, 1);
        bm_end();
        return;
    }

    line[0] = 0;
    k_append(line, "HDD capacity: ");
    k_append_uint(line, hd->sector_count);
    k_append(line, " sectors (");
    k_append_uint(line, hd->sector_count / 2048u);
    k_append(line, " MB)");
    draw_text_t(32, y, line, 0xD7E0EEu, 1);
    y += 20;

    if (g_ata_model[0]) {
        line[0] = 0;
        k_append(line, "ATA model: ");
        k_append(line, g_ata_model);
        draw_text_t(32, y, line, 0x7C8BA6u, 1);
        y += 20;
    }

    kernel_sectors = NWFS_DIR_LBA - 5; /* LBA 5..599 */
    need_sectors = 1000 + kernel_sectors; /* up to end of backup kernel */

    if (hd->sector_count < need_sectors) {
        line[0] = 0;
        k_append(line, "Error: HDD too small (need at least ");
        k_append_uint(line, need_sectors);
        k_append(line, " sectors). Installation aborted.");
        draw_text_t(32, y, line, 0xFF7B72u, 1);
        bm_end();
        return;
    }

    line[0] = 0;
    k_append(line, "Required sectors: ");
    k_append_uint(line, need_sectors);
    k_append(line, " (boot+stage2+kernel+backup). Size OK.");
    draw_text_t(32, y, line, 0x5CE68Au, 1);
    y += 28;

    draw_text_t(32, y, "Press ENTER to start installation, or ESC to cancel.", 0xF6C177u, 1);
    swap_buffers();

    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;
    for (;;) {
        input_poll();
        if (g_last_key == KEY_ENTER || g_last_char == '\n' || g_last_char == '\r') break;
        if (g_last_key == KEY_ESC || g_last_char == 27) {
            draw_text_t(32, y + 20, "Installation cancelled by user.", 0xF6C177u, 1);
            bm_end();
            return;
        }
        cpu_idle();
    }
    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;

    y += 24;
    draw_text_t(32, y, "Starting installation...", 0x56D4E8u, 1);
    y += 22;
    swap_buffers();

    /* Stage 1: copy boot sector LBA 0 */
    draw_text_t(32, y, "[1/5] Copying boot sector (LBA 0)...", 0xD7E0EEu, 1);
    swap_buffers();
    ok = (block_read(BLK_FDD0, 0, buf, 1) == 1) && (block_write(BLK_HDD0, 0, buf, 1) == 1);
    draw_text_t(360, y, ok ? "OK" : "FAILED", ok ? 0x5CE68Au : 0xFF7B72u, 1);
    y += 20;
    swap_buffers();
    if (!ok) {
        draw_text_t(32, y, "Error: failed to copy boot sector. Installation aborted.", 0xFF7B72u, 1);
        bm_end();
        return;
    }

    /* Stage 2: copy stage2 LBA 1..4 */
    draw_text_t(32, y, "[2/5] Copying stage2 (LBA 1..4)...", 0xD7E0EEu, 1);
    swap_buffers();
    ok = 1;
    for (lba = 1; lba <= 4 && ok; lba++) {
        if (block_read(BLK_FDD0, lba, buf, 1) != 1) ok = 0;
        else if (block_write(BLK_HDD0, lba, buf, 1) != 1) ok = 0;
    }
    draw_text_t(360, y, ok ? "OK" : "FAILED", ok ? 0x5CE68Au : 0xFF7B72u, 1);
    y += 20;
    swap_buffers();
    if (!ok) {
        draw_text_t(32, y, "Error: failed to copy stage2. Installation aborted.", 0xFF7B72u, 1);
        bm_end();
        return;
    }

    /* Stage 3: copy main kernel LBA 5 .. NWFS_DIR_LBA-1 */
    line[0] = 0;
    k_append(line, "[3/5] Copying kernel (LBA 5..");
    k_append_uint(line, NWFS_DIR_LBA - 1);
    k_append(line, ")...");
    draw_text_t(32, y, line, 0xD7E0EEu, 1);
    swap_buffers();
    ok = 1;
    for (lba = 5; lba < NWFS_DIR_LBA && ok; lba++) {
        if (block_read(BLK_FDD0, lba, buf, 1) != 1) ok = 0;
        else if (block_write(BLK_HDD0, lba, buf, 1) != 1) ok = 0;
    }
    draw_text_t(360, y, ok ? "OK" : "FAILED", ok ? 0x5CE68Au : 0xFF7B72u, 1);
    y += 20;
    swap_buffers();
    if (!ok) {
        draw_text_t(32, y, "Error: failed to copy kernel. Installation aborted.", 0xFF7B72u, 1);
        bm_end();
        return;
    }

    /* Stage 4: copy backup kernel LBA 1000 .. 1000+kernel_sectors-1 */
    line[0] = 0;
    k_append(line, "[4/5] Copying backup kernel (LBA 1000..");
    k_append_uint(line, 1000 + kernel_sectors - 1);
    k_append(line, ")...");
    draw_text_t(32, y, line, 0xD7E0EEu, 1);
    swap_buffers();
    ok = 1;
    for (lba = 0; lba < kernel_sectors && ok; lba++) {
        if (block_read(BLK_FDD0, 1000 + lba, buf, 1) != 1) ok = 0;
        else if (block_write(BLK_HDD0, 1000 + lba, buf, 1) != 1) ok = 0;
    }
    draw_text_t(440, y, ok ? "OK" : "FAILED", ok ? 0x5CE68Au : 0xFF7B72u, 1);
    y += 20;
    swap_buffers();
    if (!ok) {
        draw_text_t(32, y, "Error: failed to copy backup kernel. Installation aborted.", 0xFF7B72u, 1);
        bm_end();
        return;
    }

    /* Stage 5: clone NWFS (LBA 600..728) from FDD0 to HDD0 */
    draw_text_t(32, y, "[5/5] Cloning NWFS (LBA 600..728)...", 0xD7E0EEu, 1);
    swap_buffers();
    {
        char report[160];
        int rc;
        report[0] = 0;
        rc = nwfs_clone(BLK_FDD0, BLK_HDD0, 0, report, (int)sizeof(report)); /* real clone (not dry-run) */
        if (rc < 0) {
            draw_text_t(360, y, "FAILED", 0xFF7B72u, 1);
            y += 20;
            swap_buffers();
            if (report[0]) {
                draw_text_t(32, y, report, 0xFF7B72u, 1);
                y += 20;
            }
            draw_text_t(32, y, "Error: NWFS clone failed (errors/CRC). Installation aborted.", 0xFF7B72u, 1);
            bm_end();
            return;
        }
        draw_text_t(360, y, "OK", 0x5CE68Au, 1);
        y += 20;
        swap_buffers();
        if (report[0]) {
            draw_text_t(32, y, report, 0x7C8BA6u, 1);
            y += 20;
            swap_buffers();
        }
    }

    draw_text_t(32, y, "Installation complete: NWdisketteOS installed on HDD0.", 0x5CE68Au, 1);
    draw_text_t(32, y + 18, "Reboot the computer without the floppy disk to boot from HDD.", 0xF6C177u, 1);
    bm_end();
}

void boot_step1_scan(void) { /* boot animation stage kept minimal */ }
void boot_step2_logs(void) { /* boot animation stage kept minimal */ }

/* Real HDD installation: copy boot/stage2/kernel/NWFS from floppy to HDD */

/* Quick New Year POST diagnostic screen, shown once right before entering GUI. */
static void post_draw_floppy_hat(int fx, int fy, int s)
{
    uint32_t red   = 0xE03131u;
    uint32_t red_d = 0xB91C1Cu;
    uint32_t white = 0xF8FAFCu;
    int w = 28 * s, h = 30 * s;
    int i;

    /* shadow */
    fill_rect(fx + 2 * s, fy + 2 * s, w, h, 0x030812u);

    /* blue 3.5" floppy body + bevel */
    fill_rect(fx, fy, w, h, 0x2B63C4u);
    draw_rect(fx, fy, w, h, 0x0A1630u);
    fill_rect(fx + s, fy + s, w - 2 * s, 2, 0x6FA8FFu);
    fill_rect(fx + s, fy + s, 2, h - 2 * s, 0x6FA8FFu);
    fill_rect(fx + s, fy + h - s - 2, w - 2 * s, 2, 0x173A7Au);
    fill_rect(fx + w - s - 2, fy + s, 2, h - 2 * s, 0x173A7Au);

    /* metal shutter on top */
    fill_rect(fx + 7 * s, fy + 2 * s, 14 * s, 8 * s, 0xB9C6D8u);
    draw_rect(fx + 7 * s, fy + 2 * s, 14 * s, 8 * s, 0x5E6B7Eu);
    fill_rect(fx + 14 * s, fy + 3 * s, 4 * s, 5 * s, 0x1F2A3Au);

    /* white paper label with red/grey lines */
    fill_rect(fx + 3 * s, fy + 14 * s, 22 * s, 12 * s, 0xF4F7FBu);
    draw_rect(fx + 3 * s, fy + 14 * s, 22 * s, 12 * s, 0x8C99ACu);
    fill_rect(fx + 5 * s, fy + 16 * s, 12 * s, 2 * s, 0xD62828u);
    fill_rect(fx + 5 * s, fy + 20 * s, 16 * s, s, 0xA9B4C4u);
    fill_rect(fx + 5 * s, fy + 23 * s, 14 * s, s, 0xA9B4C4u);
    fill_rect(fx + 10 * s, fy + 27 * s, 8 * s, 2 * s, 0x0D1A33u);

    /* red New Year hat */
    fill_rect(fx + 13 * s, fy - 27 * s, 7 * s, 5 * s, red);
    fill_rect(fx + 9 * s,  fy - 22 * s, 12 * s, 5 * s, red);
    fill_rect(fx + 5 * s,  fy - 17 * s, 17 * s, 5 * s, red);
    fill_rect(fx + 1 * s,  fy - 12 * s, 22 * s, 5 * s, red);
    fill_rect(fx - 1 * s,  fy - 7 * s,  26 * s, 5 * s, red);
    /* soft fold shading */
    fill_rect(fx + 13 * s, fy - 27 * s, 2 * s, 5 * s, red_d);
    fill_rect(fx + 16 * s, fy - 17 * s, 3 * s, 5 * s, red_d);
    fill_rect(fx + 17 * s, fy - 7 * s,  3 * s, 5 * s, red_d);
    /* white fur trim with fluffy scallops */
    fill_rect(fx - 2 * s, fy - 3 * s, 32 * s, 5 * s, white);
    for (i = 0; i < 8; i++)
        fill_rect(fx - 2 * s + i * 4 * s, fy + s, 3 * s, 2 * s, 0xE4ECF7u);
    /* white pom-pom */
    {
        int cx = fx + 16 * s, cy = fy - 29 * s;
        fill_rect(cx - 3 * s, cy - 2 * s, 6 * s, 4 * s, white);
        fill_rect(cx - 2 * s, cy - 3 * s, 4 * s, 6 * s, white);
        fill_rect(cx - s, cy - s, 2 * s, 2 * s, 0xFFFFFFu);
    }
}

/* Pixel Christmas tree used by the New Year POST splash. */
static void post_draw_tree(int cx, int base_y, int s)
{
    int i, r;
    uint32_t greens[3] = { 0x15803Du, 0x16A34Au, 0x22C55Eu };
    /* trunk */
    fill_rect(cx - 4 * s, base_y - 8 * s, 8 * s, 10 * s, 0x7A4A1Eu);
    draw_rect(cx - 4 * s, base_y - 8 * s, 8 * s, 10 * s, 0x4A2A10u);
    /* three overlapping triangle tiers, bottom to top */
    for (i = 0; i < 3; i++) {
        int h = 18 * s;
        int bottom = base_y - (8 + i * 12) * s;
        int top = bottom - h;
        int half = (20 - i * 5) * s;
        for (r = 0; r < h; r++) {
            int w = (half * r) / (h > 1 ? h - 1 : 1);
            fill_rect(cx - w, top + r, w * 2 + 1, 1, greens[(r + i) & 1]);
        }
        draw_rect(cx - half, top, half * 2 + 1, 1, 0x0F5132u);
    }
    /* ornaments */
    fill_rect(cx - 12 * s, base_y - 18 * s, 3 * s, 3 * s, 0xEF4444u);
    fill_rect(cx + 9 * s,  base_y - 20 * s, 3 * s, 3 * s, 0xFACC15u);
    fill_rect(cx - 3 * s,  base_y - 30 * s, 3 * s, 3 * s, 0x60A5FAu);
    fill_rect(cx - 16 * s, base_y - 28 * s, 3 * s, 3 * s, 0xF472B6u);
    fill_rect(cx + 12 * s, base_y - 32 * s, 3 * s, 3 * s, 0xEF4444u);
    fill_rect(cx - 7 * s,  base_y - 42 * s, 3 * s, 3 * s, 0xFACC15u);
    /* golden star */
    fill_rect(cx - 3 * s, base_y - 52 * s, 6 * s, 3 * s, 0xFFD166u);
    fill_rect(cx - 2 * s, base_y - 55 * s, 4 * s, 9 * s, 0xFFE38Au);
    fill_rect(cx - 1 * s, base_y - 54 * s, 2 * s, 2 * s, 0xFFFFFFu);
}

void post_screen_show(int safe_mode)
{
    /* New Year POST splash - shown once right before entering the GUI. */
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int cx = sw / 2;
    int cy = sh / 2;
    int i;
    uint32_t seed = 0x4E574F53u ^ (uint32_t)sw ^ ((uint32_t)sh << 8);
    uint32_t dur = safe_mode ? 450u : 1100u;
    int px, py, pw, last_pct = -1;
    uint32_t start;

    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;

    /* winter night background with subtle vertical bands */
    fill_screen(0x07142Bu);
    for (i = 0; i < 10; i++) {
        int y0 = (sh * i) / 10;
        int y1 = (sh * (i + 1)) / 10;
        uint32_t c = 0x07142Bu + ((uint32_t)i * 0x000307u);
        fill_rect(0, y0, sw, y1 - y0, c);
    }
    /* string of festive lights along the top */
    for (i = 8; i < sw - 8; i += 24) {
        uint32_t lc = (i % 3 == 0) ? 0xFF4D6Du : ((i % 3 == 1) ? 0xFFD166u : 0x4ADE80u);
        fill_rect(i, 10, 6, 6, lc);
        fill_rect(i + 1, 11, 2, 2, 0xFFFFFFu);
    }
    fill_rect(0, 17, sw, 1, 0x35516Bu);
    /* snow hills */
    fill_rect(0, sh - 46, sw, 46, 0xEAF6FFu);
    fill_rect(0, sh - 46, sw, 4, 0xFFFFFFu);
    fill_rect(20, sh - 66, sw / 4, 22, 0xEAF6FFu);
    fill_rect(sw - 30 - sw / 4, sh - 72, sw / 4, 28, 0xF2F9FFu);
    /* falling snow (deterministic pattern) */
    for (i = 0; i < 70; i++) {
        int x, y;
        seed = seed * 1664525u + 1013904223u; x = (int)(seed % (uint32_t)sw);
        seed = seed * 1664525u + 1013904223u; y = (int)(seed % (uint32_t)sh);
        if (y > sh - 80) y = y % (sh > 80 ? sh - 80 : sh);
        fill_rect(x, y, (i & 3) == 0 ? 2 : 1, (i & 3) == 0 ? 2 : 1,
                  (i & 1) ? 0xFFFFFFu : 0xA9D4FFu);
    }

    /* festive artwork: floppy in a New Year hat + pixel tree */
    post_draw_floppy_hat(cx - 170, cy - 20, 3);
    post_draw_tree(cx + 150, cy + 70, 2);

    bm_center(cy + 92, "NWdisketteOS v1.0", 0xFFFFFFu, 2);
    bm_center(cy + 126, "Happy New Year 2027!", 0xFFE38Au, 2);
    bm_center(cy + 158, safe_mode ? "Safe mode: starting winter desktop..." : "Loading winter desktop...", 0xB9D7F2u, 1);

    pw = sw / 2;
    if (pw > 420) pw = 420;
    if (pw < 220) pw = sw - 80;
    px = (sw - pw) / 2;
    py = cy + 184;
    if (py + 14 > sh - 10) py = sh - 24;

    start = ms_now();
    for (;;) {
        uint32_t el = (uint32_t)(ms_now() - start);
        int pct = dur ? (int)(el * 100u / dur) : 100;
        if (pct > 100) pct = 100;
        if (pct != last_pct) {
            draw_progress_bar(px, py, pw, 14, pct, 0x22C55Eu, 0x0B1E36u, 0x7DD3FCu);
            swap_buffers();
            last_pct = pct;
        }
        ps2_kbd_poll();
        input_poll();
        if (g_last_key != KEY_NONE || g_last_char != 0) break;
        if (el >= dur) break;
        sleep_ms(15);
    }
    kbd_flush();
    g_last_key = KEY_NONE;
    g_last_char = 0;
}

void boot_post_screen(void)
{
    post_screen_show(0);
}static int install_hdd_copy(int *out_ok)
{
    const block_dev_t *fdd = block_get(BLK_FDD0);
    const block_dev_t *hd = block_get(BLK_HDD0);
    uint8_t buf[512];
    int ok = 1;
    uint32_t lba;
    *out_ok = 0; /* assume failure */

    if (!fdd || !fdd->present) { ok = 0; }
    if (!hd || !hd->present || !block_is_ready(BLK_HDD0)) { ok = 0; }

    if (!ok) return ok;

    /* 1. Copy MBR/boot sector (LBA 0) */
    if (block_read(BLK_FDD0, 0, buf, 1) != 1) { ok = 0; }
    else if (block_write(BLK_HDD0, 0, buf, 1) != 1) { ok = 0; }

    /* 2. Copy stage2 (LBA 1..4) */
    if (ok) {
        for (lba = 1; lba <= 4 && ok; lba++) {
            if (block_read(BLK_FDD0, lba, buf, 1) != 1) { ok = 0; }
            else if (block_write(BLK_HDD0, lba, buf, 1) != 1) { ok = 0; }
        }
    }

    /* 3. Copy kernel (LBA 5..) - copy first 780 sectors (kernel size) */
    if (ok) {
        for (lba = 5; lba < 5 + 780 && ok; lba++) {
            if (block_read(BLK_FDD0, lba, buf, 1) != 1) { ok = 0; }
            else if (block_write(BLK_HDD0, lba, buf, 1) != 1) { ok = 0; }
        }
    }

    /* 4. Copy backup kernel (LBA 1000) */
    if (ok) {
        if (block_read(BLK_FDD0, 1000, buf, 1) != 1) { ok = 0; }
        else if (block_write(BLK_HDD0, 1000, buf, 1) != 1) { ok = 0; }
    }

    /* 5. Clone NWFS filesystem (LBA 600..728) using nwfs_clone() */
    if (ok) {
        char report[160];
        int r = nwfs_clone(BLK_FDD0, BLK_HDD0, 0, report, (int)sizeof(report)); /* 0 = real clone */
        if (r < 0) { ok = 0; }
        else {
            /* Success - report via caller */
            *out_ok = 1;
        }
    }

    return ok;
}
