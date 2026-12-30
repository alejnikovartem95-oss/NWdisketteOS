#include <stdint.h>
#include <stddef.h>
#include "nw_lib.h"
#include "nw_io.h"
#include "nw_video.h"
#include "nw_irq.h"
#include "nw_input.h"
#include "nw_ui.h"
#include "nw_boot.h"
#include "ps2.h"
#include "nw_apps.h"
extern int login_screen_active;
#include "nw_shell.h"
#include "drivers.h"
#include "block.h"
#include "mem.h"

static int g_full_drivers_inited = 0;

static void ensure_full_drivers(void) {
    if (g_full_drivers_inited) return;
    /* Normal boot only: init PCI/USB controllers + RTL8139 NIC. */
    drivers_init();
    /* IRQ12 (PS/2 mouse) is unmasked strictly when GUI enters, via ps2_mouse_init_gui(). */
    g_full_drivers_inited = 1;
}

/* Enter the GUI: the login screen is always active at start. */
static void launch_gui_os(void) {
    login_screen_active = 1;
    g_last_key = KEY_NONE;
    g_last_char = 0;
    /* PS/2 mouse is enabled exactly once, strictly at GUI entry. */
    ps2_unmask_input_irqs();
    ps2_mouse_init_gui();
    boot_nwdisketteos();
}

/* -------------------------------------------------------------------------- */
/* Driver Recovery & Diagnostics graphical screen (POST failure [1])          */
/* -------------------------------------------------------------------------- */

static int rec_contains(const char *s, const char *sub) {
    int i, j;
    if (!s || !sub) return 0;
    for (i = 0; s[i]; i++) {
        if (s[i] == sub[0]) {
            for (j = 0; sub[j] && s[i + j] == sub[j]; j++) {}
            if (!sub[j]) return 1;
        }
    }
    return 0;
}

static void rec_copy(char *dst, int cap, const char *src) {
    int i = 0;
    if (!dst || cap <= 0) return;
    if (src) while (i < cap - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void rec_speaker(int on) {
    if (on) {
        outb(0x43, 0xB6);
        outb(0x42, 0x34);
        outb(0x42, 0x12);
        outb(0x61, (uint8_t)(inb(0x61) | 0x03));
    } else {
        outb(0x61, (uint8_t)(inb(0x61) & (uint8_t)~0x03));
    }
}

static int rec_run_test(int family, int idx) {
    static uint8_t sec[512];
    char d[64];
    if (family == 1) { /* PS/2 */
        if (idx == 0) return ps2_input_health_check(d, (int)sizeof(d));
        if (idx == 1) return ps2_post_test();
        if (inb(0x64) == 0xFF) return 0;
        ps2_drain_aux();
        return inb(0x64) != 0xFF;
    }
    if (family == 2) { /* Storage */
        if (idx == 0) {
            if (!g_ata_present || !block_is_ready(BLK_HDD0)) return 0;
            return block_read(BLK_HDD0, 0, sec, 1);
        }
        if (idx == 1) return block_read(BLK_HDD0, 0, sec, 1);
        return block_read(BLK_FDD0, 0, sec, 1);
    }
    if (family == 3) { /* Sound */
        if (idx == 0) {
            uint8_t v = inb(0x61);
            rec_speaker(0);
            return inb(0x61) != 0xFF && (v != 0xFF);
        }
        if (idx == 1) {
            rec_speaker(1);
            sleep_ms(60);
            rec_speaker(0);
            return 1;
        }
        return 1; /* Silent mode requires no sound hardware. */
    }
    if (family == 4) { /* Network */
        if (idx == 0) return g_nic_ok;
        if (idx == 1) return g_pci_count > 0;
        return 0;
    }
    return 0;
}

static void rec_draw_screen(const char *component, const char *detail,
                            const char *const *names, const int *state, int count,
                            int family, int progress, int done, int found, int critical) {
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = sw >= 760 ? 48 : 24;
    int y, i;
    const char *recs[5];
    int nrec = 0;

    fill_screen(0x06101Fu);
    fill_rect(0, 0, sw, 70, 0x0A1B33u);
    fill_rect(0, 70, sw, 2, 0x2B6CB0u);
    draw_text_t(margin, 20, "Driver Recovery & Diagnostics", 0x56D4E8u, 2);
    draw_text_t(margin, 86, "Failed component:", 0x93C5FDu, 1);
    draw_text_t(margin + 152, 86, component ? component : "Unknown", 0xFFFFFFu, 1);
    if (detail && detail[0]) draw_text_t(margin, 108, detail, 0x7C8BA6u, 1);

    draw_text_t(margin, 142, "Fallback driver tests:", 0x93C5FDu, 1);
    y = 166;
    for (i = 0; i < 3; i++) {
        const char *stxt = "[  --  ]";
        uint32_t col = 0x506680u;
        if (i < count) {
            if (state[i] == 1) { stxt = "[TESTING...]"; col = 0xF6C177u; }
            else if (state[i] == 2) { stxt = "[  OK  ]"; col = 0x5CE68Au; }
            else if (state[i] == 3) { stxt = "[ FAIL ]"; col = 0xFF6B6Bu; }
            else { stxt = "[ WAIT ]"; col = 0x7C8BA6u; }
            draw_text_t(margin + 8, y, names[i], i == found ? 0xFFFFFFu : 0xD7E0EEu, 1);
            draw_text_t(margin + 360, y, stxt, col, 1);
        }
        y += 26;
    }

    draw_progress_bar(margin, 250, 520, 14, progress,
                      0x56D4E8u, 0x0B1E36u, 0x2B6CB0u);

    draw_text_t(margin, 286, "Troubleshooting recommendations:", 0xF6C177u, 1);
    if (family == 1) {
        recs[nrec++] = "- Check PS/2 mouse/keyboard connector in BIOS or on motherboard.";
        recs[nrec++] = "- Enable Legacy USB / PS2 emulation in BIOS setup.";
        recs[nrec++] = "- Reconnect keyboard/mouse and avoid USB adapters.";
    } else if (family == 2) {
        recs[nrec++] = "- Check SATA/IDE/floppy cable and power connector.";
        recs[nrec++] = "- Enable ATA / Legacy storage mode in BIOS setup.";
        recs[nrec++] = "- Try another floppy disk image or storage device.";
    } else if (family == 3) {
        recs[nrec++] = "- Check PC speaker/buzzer connection on motherboard.";
        recs[nrec++] = "- Enable onboard audio / PC speaker in BIOS setup.";
    } else if (family == 4) {
        recs[nrec++] = "- Check Ethernet cable and switch/router link LED.";
        recs[nrec++] = "- Enable onboard LAN in BIOS setup.";
    } else {
        recs[nrec++] = "- Check hardware connection and BIOS settings.";
        recs[nrec++] = "- Critical component failure cannot be skipped.";
    }
    for (i = 0; i < nrec; i++) draw_text_t(margin, 310 + i * 22, recs[i], 0xC7D2E5u, 1);

    if (done) {
        int by = sh - 92;
        fill_rect(margin, by - 10, sw - margin * 2, 1, 0x1E3A5Fu);
        if (found >= 0) {
            draw_text_t(margin, by, "Working driver found:", 0x5CE68Au, 1);
            draw_text_t(margin + 168, by, names[found], 0xFFFFFFu, 1);
            draw_text_t(margin, by + 24,
                        "[Enter / 1] Continue boot with selected driver      [2] Power Off",
                        0x93C5FDu, 1);
        } else if (critical) {
            draw_text_t(margin, by,
                        "No fallback driver found. Critical component cannot be skipped.",
                        0xFF6B6Bu, 1);
            draw_text_t(margin, by + 24, "[2] Power Off", 0x93C5FDu, 1);
        } else {
            draw_text_t(margin, by, "No fallback driver found.", 0xF6C177u, 1);
            draw_text_t(margin, by + 24,
                        "[1] Ignore and continue      [2] Power Off", 0x93C5FDu, 1);
        }
    }
    swap_buffers();
}

int post_driver_recovery_screen(const char *component, const char *detail,
                                int recovery_kind, int critical,
                                char *chosen, int chosen_cap) {
    const char *names[3];
    int state[3];
    int count = 0, family = 0, i;
    int found = -1, progress = 0;

    if (chosen && chosen_cap > 0) chosen[0] = 0;
    for (i = 0; i < 3; i++) { names[i] = ""; state[i] = 0; }

    if (recovery_kind == 1 || rec_contains(component, "PS/2") ||
        rec_contains(component, "PS2")) {
        family = 1;
        names[0] = "IntelliMouse 4-byte mode";
        names[1] = "Standard PS/2 3-byte mode";
        names[2] = "Polling mode without IRQ12";
        count = 3;
    } else if (recovery_kind == 2 || rec_contains(component, "Floppy") ||
               rec_contains(component, "NWFS") || rec_contains(component, "ATA") ||
               rec_contains(component, "Disk") || rec_contains(component, "Storage")) {
        family = 2;
        names[0] = "ATA / AHCI native mode";
        names[1] = "Safe PIO fallback";
        names[2] = "Floppy BIOS fallback";
        count = 3;
    } else if (rec_contains(component, "Audio") || rec_contains(component, "Sound") ||
               rec_contains(component, "Speaker")) {
        family = 3;
        names[0] = "PC Speaker";
        names[1] = "Single Beep fallback";
        names[2] = "Silent mode";
        count = 3;
    } else if (recovery_kind == 3 || rec_contains(component, "NIC") ||
               rec_contains(component, "Network")) {
        family = 4;
        names[0] = "Native NIC driver";
        names[1] = "PCI scan fallback";
        names[2] = "Manual network mode";
        count = 3;
    }

    rec_draw_screen(component, detail, names, state, count, family, 0, 0, -1, critical);
    for (i = 0; i < count; i++) {
        int ok;
        state[i] = 1;
        rec_draw_screen(component, detail, names, state, count, family,
                        (i * 100) / count, 0, -1, critical);
        sleep_ms(120);
        ok = rec_run_test(family, i);
        state[i] = ok ? 2 : 3;
        progress = ((i + 1) * 100) / count;
        rec_draw_screen(component, detail, names, state, count, family,
                        progress, 0, -1, critical);
        sleep_ms(100);
        if (ok) { found = i; break; }
    }
    if (found >= 0) progress = 100;
    if (count == 0) progress = 100;

    rec_draw_screen(component, detail, names, state, count, family,
                    progress, 1, found, critical);

    for (;;) {
        ps2_kbd_poll();
        input_poll();
        if (g_last_key == KEY_2 || g_last_char == '2') {
            kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
            return 0;
        }
        if (g_last_key == KEY_ENTER || g_last_key == KEY_1 || g_last_char == '1') {
            if (found >= 0) {
                if (family == 1) {
                    if (found == 2) outb(0xA1, (uint8_t)(inb(0xA1) | 0x10));
                    else ps2_unmask_input_irqs();
                }
                rec_copy(chosen, chosen_cap, names[found]);
                kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
                return 1;
            }
            if (!critical) {
                kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
                return 1;
            }
        }
        g_last_key = KEY_NONE;
        g_last_char = 0;
        cpu_idle();
    }
}

void kernel_main(void) {
    extern uint8_t __bss_start[], __bss_end[];
    int selected = 0;
    int need_redraw = 1;

    __asm__ __volatile__("cli");
    memset(__bss_start, 0, (size_t)(__bss_end - __bss_start));
    video_init_from_bootloader();
    irq_install();     /* IDT + PIC remap + 1 kHz PIT, CPU still has IF=0 */
    ps2_kbd_init();    /* keyboard-only early init; IRQ12 stays masked */
    kbd_flush();
    g_mouse_cycle = 0;
    clock_update(1);
    /* Enable basic IRQs (timer, keyboard, cascade, floppy). NIC/USB are
     * initialized later only when normal boot is selected (safe mode skips them). */
    outb(0x21, (uint8_t)~(0x01 | 0x02 | 0x04 | 0x40)); /* IRQ0,1,2,6 */
    outb(0xA1, (uint8_t)~0x10); /* keep IRQ12 open; AUX clock stays off until GUI */
    __asm__ __volatile__("sti" ::: "memory");

    /* Real pre-boot scan (memory, FDC/ATA, boot/NWFS, devices) before menu. */
    preboot_scan_screen();

    for (;;) {
        if (need_redraw) {
            draw_console_menu(selected);
            need_redraw = 0;
        }

        ps2_kbd_poll();
        input_poll();
        if (g_last_key == KEY_NONE) {
            cpu_idle();
            continue;
        }

        if (g_last_key == KEY_UP) {
            selected = (selected == 0) ? 6 : selected - 1;
            need_redraw = 1;
        } else if (g_last_key == KEY_DOWN) {
            selected = (selected == 6) ? 0 : selected + 1;
            need_redraw = 1;
        } else if (g_last_key == KEY_1) {
            selected = 0; screen_bad_sectors();
            kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_key == KEY_2 || g_last_char == '2') {
            selected = 1; screen_sector_map();
            kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_key == KEY_3 || g_last_char == '3') {
            selected = 2; screen_recovery();
            kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_char == '4') {
            selected = 3; screen_file_recovery();
            kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_char == '5') {
            selected = 4; screen_install_hdd();
            kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_char == '6') {
            g_safe_mode = 0;
            ensure_full_drivers();
            post_screen_show(g_safe_mode);
            launch_gui_os();
            kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0;
            cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_char == '7') {
            g_safe_mode = 1;
            g_scale = 1; g_sw = 800; g_sh = 600; /* VESA 800x600 only */
            post_screen_show(g_safe_mode);
            launch_gui_os();
            kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0;
            cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_key == KEY_ENTER) {
            if (selected == 0) { screen_bad_sectors(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 1) { screen_sector_map(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 2) { screen_recovery(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 3) { screen_file_recovery(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 4) { screen_install_hdd(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 5) { g_safe_mode = 0; ensure_full_drivers(); post_screen_show(g_safe_mode); launch_gui_os(); kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0; cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 6) { g_safe_mode = 1; g_scale = 1; g_sw = 800; g_sh = 600; post_screen_show(g_safe_mode); launch_gui_os(); kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0; cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
        } else if (g_last_key == KEY_ESC) {
            selected = 0; need_redraw = 1;
        }

        g_last_key = KEY_NONE;
        g_last_char = 0;
    }
}
