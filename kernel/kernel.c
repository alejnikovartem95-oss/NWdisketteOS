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
extern int install_hdd_copy(int *out_ok); /* install NWdisketteOS to HDD0 */
extern void post_screen_show(int safe_mode);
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
    ps2_mouse_init_gui();
    boot_nwdisketteos();
}

void kernel_main(void) {
    extern uint8_t __bss_start[], __bss_end[];
    int selected = 0;
    int need_redraw = 1;

    __asm__ __volatile__("cli");
    memset(__bss_start, 0, (size_t)(__bss_end - __bss_start));
    kmalloc_init();
    video_init_from_bootloader();
    irq_install();     /* IDT + PIC remap + 1 kHz PIT, CPU still has IF=0 */
    ps2_kbd_init();    /* keyboard-only early init; IRQ12 stays masked */
    kbd_flush();
    g_mouse_cycle = 0;
    clock_update(1);
    /* Enable basic IRQs (timer, keyboard, cascade, floppy). NIC/USB are
     * initialized later only when normal boot is selected (safe mode skips them). */
    outb(0x21, (uint8_t)~(0x01 | 0x02 | 0x04 | 0x40)); /* IRQ0,1,2,6 */
    outb(0xA1, 0xFF); /* keep slave PIC masked for now; enabled on normal boot */
    __asm__ __volatile__("sti" ::: "memory");

    /* Minimal baseline: FDC + block devices. No RTL8139 / no USB here. */
    fdc_init();
    block_init();

    for (;;) {
        if (need_redraw) {
            draw_console_menu(selected);
            need_redraw = 0;
        }

        input_poll();
        ps2_kbd_poll();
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
            selected = 4;
            /* Run installation in a loop until done or cancelled */
            {
                int installed = 0;
                while (!installed) {
                    installed = install_hdd_copy(&installed);
                    if (!installed) {
                        /* Retry or cancel */
                        kbd_flush();
                        g_last_key = KEY_NONE;
                        g_last_char = 0;
                        /* Wait for key */
                        for (;;) {
                            ps2_kbd_poll();
                            input_poll();
                            if (g_last_key != KEY_NONE || g_last_char != 0) break;
                            cpu_idle();
                        }
                        if (g_last_key == KEY_ESC) break;
                        /* Retry on ENTER */
                        if (g_last_char != '\r' && g_last_char != KEY_ENTER) break;
                    } else {
                        term_put("Installation to HDD completed successfully!", TC_GREEN);
                        /* Verify by trying to boot from HDD */
                        g_safe_mode = 0; ensure_full_drivers(); post_screen_show(g_safe_mode); launch_gui_os();
                        kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0;
                        cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
                    }
                }
                if (!installed) {
                    term_put("Installation cancelled.", TC_AMBER);
                }
            }
            kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_char == '4') {
            selected = 3; screen_file_recovery();
        } else if (g_last_char == '6') {
            g_safe_mode = 0;
            post_screen_show(g_safe_mode);
            ensure_full_drivers();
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
