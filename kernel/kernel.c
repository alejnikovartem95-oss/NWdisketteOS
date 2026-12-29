#include <stdint.h>
#include <stddef.h>
#include "nw_lib.h"
#include "nw_io.h"
#include "nw_video.h"
#include "nw_irq.h"
#include "nw_input.h"
#include "nw_ui.h"
#include "nw_boot.h"
#include "nw_apps.h"
#include "nw_shell.h"
#include "drivers.h"
extern int install_hdd_copy(int *out_ok); /* install NWdisketteOS to HDD0 */
#include "block.h"
#include "mem.h"

void kernel_main(void) {
    extern uint8_t __bss_start[], __bss_end[];
    int selected = 0;
    int need_redraw = 1;

    __asm__ __volatile__("cli");
    memset(__bss_start, 0, (size_t)(__bss_end - __bss_start));
    kmalloc_init();
    video_init_from_bootloader();
    irq_install();     /* IDT + PIC remap + 1 kHz PIT, CPU still has IF=0 */
    mouse_init();      /* polled init while interrupts are disabled */
    kbd_flush();
    g_mouse_cycle = 0;
    clock_update(1);
    /* In safe mode, skip non-essential drivers (network, USB) */
    if (!g_safe_mode) {
        outb(0x21, (uint8_t)~(0x01 | 0x02 | 0x04 | 0x40)); /* IRQ0,1,2,6 */
        outb(0xA1, (uint8_t)~(0x10));
    }
    __asm__ __volatile__("sti" ::: "memory");
    if (!g_safe_mode) {
        drivers_init();
    } else {
        /* Minimal init: only essentials, skip network/USB */
        /* Keep PS/2 mouse/keyboard already initialized above */
        speaker_beep(1000, 50); /* brief beep to confirm safe mode */
        g_scale = 1; /* 800x600 VESA mode */
        g_sw = 800;
        g_sh = 600;
    }
    block_init();
    if (!g_safe_mode) {
        outb(0x21, (uint8_t)~(0x01 | 0x02 | 0x04 | 0x40)); /* IRQ0,1,2,6 */
        outb(0xA1, (uint8_t)~(0x10));
    } else {
        /* Safe mode: disable video scaling beyond 800x600, no fancy UI */
        g_scale = 1;
    }

    for (;;) {
        if (need_redraw) {
            draw_console_menu(selected);
            need_redraw = 0;
        }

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
                        g_safe_mode = 0; boot_nwdisketteos();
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
            g_safe_mode = 0; boot_nwdisketteos();
            kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0;
            cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_char == '7') {
            g_safe_mode = 1; boot_nwdisketteos();
            kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0;
            cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue;
        } else if (g_last_key == KEY_ENTER) {
            if (selected == 0) { screen_bad_sectors(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 1) { screen_sector_map(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 2) { screen_recovery(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 3) { screen_file_recovery(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 4) { screen_install_hdd(); kbd_flush(); g_mouse_cycle = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 5) { g_safe_mode = 0; boot_nwdisketteos(); kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0; cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
            if (selected == 6) { g_safe_mode = 1; boot_nwdisketteos(); kbd_flush(); g_mouse_cycle = 0; g_mouse_buttons = 0; g_prev_mouse_buttons = 0; cursor_forget(); g_focus = -1; selected = 0; need_redraw = 1; g_last_key = KEY_NONE; g_last_char = 0; continue; }
        } else if (g_last_key == KEY_ESC) {
            selected = 0; need_redraw = 1;
        }

        g_last_key = KEY_NONE;
        g_last_char = 0;
    }
}
