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

extern int post_recovery_save_component(int family, int found);
extern int post_recovery_apply_vm_package(void);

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

/* -------------------------------------------------------------------------- */
/* CPUID hypervisor detection + VM driver profiles                            */
/* -------------------------------------------------------------------------- */

enum {
    NW_HV_REAL = 0,
    NW_HV_QEMU = 1,
    NW_HV_VBOX = 2,
    NW_HV_VMWARE = 3,
    NW_HV_BOCHS = 4,
    NW_HV_OTHER = 5
};

static void nw_cpuid(uint32_t leaf, uint32_t *a, uint32_t *b,
                     uint32_t *c, uint32_t *d) {
    uint32_t eax, ebx, ecx, edx;
    __asm__ __volatile__(
        "pushl %%ebx\n\t"
        "cpuid\n\t"
        "movl %%ebx, %%esi\n\t"
        "popl %%ebx\n\t"
        : "=a"(eax), "=S"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(leaf), "c"(0)
        : "memory");
    *a = eax; *b = ebx; *c = ecx; *d = edx;
}

static int rec_has_prefix(const char *s, const char *p) {
    while (*p) {
        if (*s++ != *p++) return 0;
    }
    return 1;
}

static int rec_has_sub(const char *s, const char *p) {
    int i, j;
    for (i = 0; s[i]; i++) {
        for (j = 0; p[j] && s[i + j] == p[j]; j++) {}
        if (!p[j]) return 1;
    }
    return 0;
}

static int g_hv_id = -1;
static char g_hv_name[24];

static void rec_detect_hypervisor(void) {
    uint32_t a = 0, b = 0, c = 0, d = 0;
    int hvbit, leaf_ok;
    char sig[13];
    int i;

    if (g_hv_id >= 0) return;
    g_hv_id = NW_HV_REAL;
    rec_copy(g_hv_name, (int)sizeof(g_hv_name), "Real PC");

    nw_cpuid(1, &a, &b, &c, &d);
    hvbit = (c & (1u << 31)) != 0;

    nw_cpuid(0x40000000u, &a, &b, &c, &d);
    leaf_ok = (a >= 0x40000000u) ? 1 : 0;
    for (i = 0; i < 4; i++) {
        sig[i]      = (char)((b >> (i * 8)) & 0xFF);
        sig[4 + i]  = (char)((c >> (i * 8)) & 0xFF);
        sig[8 + i]  = (char)((d >> (i * 8)) & 0xFF);
    }
    sig[12] = 0;

    if (hvbit || leaf_ok) {
        if (rec_has_prefix(sig, "TCGTCGTCGTCG") ||
            rec_has_prefix(sig, "QEMUQEMUQEMU") ||
            rec_has_prefix(sig, "KVMKVMKVM")) {
            g_hv_id = NW_HV_QEMU;
            rec_copy(g_hv_name, (int)sizeof(g_hv_name), "QEMU/KVM");
        } else if (rec_has_prefix(sig, "VBoxVBoxVBox")) {
            g_hv_id = NW_HV_VBOX;
            rec_copy(g_hv_name, (int)sizeof(g_hv_name), "VirtualBox");
        } else if (rec_has_prefix(sig, "VMwareVMware")) {
            g_hv_id = NW_HV_VMWARE;
            rec_copy(g_hv_name, (int)sizeof(g_hv_name), "VMware");
        } else if (rec_has_prefix(sig, "BochsBochs") ||
                   rec_has_sub(sig, "Bochs")) {
            g_hv_id = NW_HV_BOCHS;
            rec_copy(g_hv_name, (int)sizeof(g_hv_name), "Bochs");
        } else {
            g_hv_id = NW_HV_OTHER;
            rec_copy(g_hv_name, (int)sizeof(g_hv_name), "Virtual Machine");
        }
    }
}

int nw_hypervisor_id(void) {
    rec_detect_hypervisor();
    return g_hv_id;
}

const char *nw_hypervisor_name(void) {
    rec_detect_hypervisor();
    return g_hv_name;
}

/* Scale-2 wrapped text for early recovery screens; returns next y. */
static int rec_wrap_text(int x, int y, const char *s, uint32_t color,
                         int max_chars, int line_h) {
    if (!s || max_chars <= 0) return y;
    while (*s) {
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
        s += n;
        while (*s == ' ') s++;
    }
    return y;
}

static void rec_append(char *dst, int cap, const char *src) {
    int n = 0;
    if (!dst || cap <= 0) return;
    while (n < cap - 1 && dst[n]) n++;
    rec_copy(dst + n, cap - n, src);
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
        /* Primary PCI NIC first, then hardware-independent loopback and
         * offline fallbacks. Never probe non-existent PCI ports here. */
        if (idx == 0) return g_nic_ok;
        if (idx == 1) return 1; /* Loopback Virtual NIC 127.0.0.1 */
        return 1;               /* Offline Mode (network disabled) */
    }
    if (family == 5) { /* VM GPU */
        if (idx == 0) {
            return g_fb_w >= 640 && g_fb_h >= 480 &&
                   g_fb_pitch >= g_fb_w * (int)g_fb_bpp_bytes;
        }
        if (idx == 1) {
            if (video_set_mode(800, 600)) return 1;
            return g_fb_w >= 640 && g_fb_h >= 480;
        }
        return g_fb_w >= 640 && g_fb_h >= 480;
    }
    if (family == 6) { /* VM CPU & Timer */
        if (idx == 0) {
            uint32_t a, b, c, d;
            nw_cpuid(1, &a, &b, &c, &d);
            if ((d & (1u << 4)) == 0) return 0; /* CPUID TSC bit */
            {
                uint32_t lo1, hi1, lo2, hi2;
                volatile int spin = 2000;
                __asm__ __volatile__("rdtsc" : "=a"(lo1), "=d"(hi1));
                while (spin-- > 0) {}
                __asm__ __volatile__("rdtsc" : "=a"(lo2), "=d"(hi2));
                return (lo2 != lo1 || hi2 != hi1);
            }
        }
        if (idx == 1) {
            uint32_t t0 = ms_now();
            uint32_t dt;
            sleep_ms(25);
            dt = (uint32_t)(ms_now() - t0);
            return dt >= 5u && dt <= 300u;
        }
        return 0;
    }
    if (family == 7) { /* VM Memory */
        uint32_t total = 0, used = 0, freeb = 0;
        kmem_stats(&total, &used, &freeb);
        if (idx == 0)
            return total >= 32u * 1024u * 1024u && used <= total && freeb <= total;
        if (idx == 1) {
            void *p = kmalloc(4096);
            if (!p) return 0;
            kfree(p);
            return total > 0 && used <= total;
        }
        return 0;
    }
    if (family == 8) { /* VM Keyboard & Mouse */
        if (idx == 0) {
            if (inb(0x64) == 0xFF) return 0;
            if (ps2_input_health_check(d, (int)sizeof(d))) return 1;
            return inb(0x64) != 0xFF;
        }
        if (idx == 1) {
            if (inb(0x64) == 0xFF) return 0;
            ps2_drain_aux();
            return inb(0x64) != 0xFF;
        }
        if (idx == 2) {
            if (inb(0x64) == 0xFF) return 0;
            ps2_drain_aux();
            return ps2_post_test() || inb(0x64) != 0xFF;
        }
        return 0;
    }
    return 0;
}

static void rec_draw_screen(const char *component, const char *detail,
                            const char *const *names, const int *state, int count,
                            int family, int progress, int done, int found, int critical) {
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = sw >= 760 ? 24 : 12;
    int max_chars = (sw - margin * 2) / 16;
    int stat_x = sw - margin - 12 * 16;
    int y, i;
    const char *recs[5];
    int nrec = 0;
    char line[160];

    if (max_chars < 8) max_chars = 8;
    fill_screen(0x06101Fu);
    fill_rect(0, 0, sw, 58, 0x0A1B33u);
    fill_rect(0, 58, sw, 2, 0x2B6CB0u);
    draw_text_t(margin, 8, "Driver Recovery & Diagnostics", 0x56D4E8u, 2);

    y = 66;
    rec_copy(line, (int)sizeof(line), "Failed component: ");
    rec_append(line, (int)sizeof(line), component ? component : "Unknown");
    y = rec_wrap_text(margin, y, line, 0xFFFFFFu, max_chars, 20);
    if (detail && detail[0]) {
        rec_copy(line, (int)sizeof(line), detail);
        y = rec_wrap_text(margin, y, line, 0x7C8BA6u, max_chars, 20);
    }
    rec_copy(line, (int)sizeof(line), "Hypervisor: ");
    rec_append(line, (int)sizeof(line), nw_hypervisor_name());
    y = rec_wrap_text(margin, y, line, 0x93C5FDu, max_chars, 20);
    y += 4;

    draw_text_t(margin, y, "Fallback driver tests:", 0x93C5FDu, 2);
    y += 22;
    for (i = 0; i < 3; i++) {
        const char *stxt = "[  --  ]";
        uint32_t col = 0x506680u;
        if (i < count) {
            if (state[i] == 1) { stxt = "[TESTING...]"; col = 0xF6C177u; }
            else if (state[i] == 2) { stxt = "[  OK  ]"; col = 0x5CE68Au; }
            else if (state[i] == 3) { stxt = "[ FAIL ]"; col = 0xFF6B6Bu; }
            else { stxt = "[ WAIT ]"; col = 0x7C8BA6u; }
            draw_text_t(margin + 8, y, names[i], i == found ? 0xFFFFFFu : 0xD7E0EEu, 2);
            draw_text_t(stat_x, y, stxt, col, 2);
        }
        y += 24;
    }

    draw_progress_bar(margin, y + 2, (sw - margin * 2) > 520 ? 520 : (sw - margin * 2),
                      14, progress, 0x56D4E8u, 0x0B1E36u, 0x2B6CB0u);
    y += 22;

    draw_text_t(margin, y, "Troubleshooting recommendations:", 0xF6C177u, 2);
    y += 22;
    if (family == 1) {
        recs[nrec++] = "- Check PS/2 mouse/keyboard connector or BIOS.";
        recs[nrec++] = "- Enable Legacy USB / PS2 emulation in BIOS.";
        recs[nrec++] = "- Reconnect keyboard/mouse without USB adapters.";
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
        recs[nrec++] = "- If no NIC: Loopback 127.0.0.1 or Offline mode.";
    } else if (family == 5) {
        recs[nrec++] = "- VM GPU: use VBE Safe 800x600x32 first.";
        recs[nrec++] = "- Fallback to VGA 640x480 if VBE is rejected.";
        recs[nrec++] = "- Check video memory size in hypervisor settings.";
    } else if (family == 6) {
        recs[nrec++] = "- Slow VM: use PIT 8254 Safe Timer (no busy waits).";
        recs[nrec++] = "- Check that the timer advances in 25 ms.";
    } else if (family == 7) {
        recs[nrec++] = "- Low-Memory Cap keeps RAM inside hypervisor limits.";
        recs[nrec++] = "- Check VM RAM size (at least 32 MB).";
    } else if (family == 8) {
        recs[nrec++] = "- VM input driver drains hypervisor i8042 buffers.";
        recs[nrec++] = "- Choose Polling if IRQ12 is lost in the VM.";
        recs[nrec++] = "- Enable legacy keyboard/mouse in BIOS setup.";
    } else {
        recs[nrec++] = "- Check hardware connection and BIOS settings.";
        recs[nrec++] = "- Critical component failure cannot be skipped.";
    }
    for (i = 0; i < nrec; i++)
        y = rec_wrap_text(margin, y, recs[i], 0xC7D2E5u, max_chars, 20);

    if (done) {
        fill_rect(margin, sh - 82, sw - margin * 2, 1, 0x1E3A5Fu);
        if (found >= 0) {
            rec_copy(line, (int)sizeof(line), "Working driver: ");
            rec_append(line, (int)sizeof(line), names[found]);
            (void)rec_wrap_text(margin, sh - 60, line, 0x5CE68Au, max_chars, 20);
            draw_text_t(margin, sh - 22,
                        "[Enter/1] Continue  [2] Off  [V] VM Package",
                        0x93C5FDu, 2);
        } else if (critical) {
            (void)rec_wrap_text(margin, sh - 88,
                                "No fallback driver found. Critical component cannot be skipped.",
                                0xFF6B6Bu, max_chars, 20);
            draw_text_t(margin, sh - 22,
                        "[V] VM Package  [2] Power Off",
                        0x93C5FDu, 2);
        } else {
            draw_text_t(margin, sh - 60, "No fallback driver found.",
                        0xF6C177u, 2);
            draw_text_t(margin, sh - 22,
                        "[1] Ignore  [2] Power Off  [V] VM Package",
                        0x93C5FDu, 2);
        }
    } else {
        draw_text_t(margin, sh - 22, "[V] Apply VM driver package",
                    0x93C5FDu, 2);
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

    if (recovery_kind == 5 || rec_contains(component, "Video")) {
        family = 5;
        names[0] = "VBE Linear Framebuffer";
        names[1] = "VM Safe VBE 800x600x32";
        names[2] = "VGA Fallback 640x480";
        count = 3;
    } else if (recovery_kind == 6 || rec_contains(component, "CPU") ||
               rec_contains(component, "Timer") || rec_contains(component, "PIT")) {
        family = 6;
        names[0] = "APIC/TSC";
        names[1] = "PIT 8254 Safe Timer";
        count = 2;
    } else if (recovery_kind == 7 || rec_contains(component, "Memory") ||
               rec_contains(component, "heap") || rec_contains(component, "RAM")) {
        family = 7;
        names[0] = "E820 Full";
        names[1] = "Low-Memory Cap";
        count = 2;
    } else if (recovery_kind == 8 || rec_contains(component, "Input") ||
               rec_contains(component, "Mouse")) {
        family = 8;
        names[0] = "Standard PS/2 IRQ";
        names[1] = "VM Mouse Sync";
        names[2] = "Polling without IRQ";
        count = 3;
    } else if (recovery_kind == 1 || rec_contains(component, "PS/2") ||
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
        names[0] = "Primary PCI NIC (e1000/RTL8139)";
        names[1] = "Loopback Virtual NIC 127.0.0.1";
        names[2] = "Offline Mode (network off)";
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
        if (g_last_char == 'v' || g_last_char == 'V') {
            (void)post_recovery_apply_vm_package();
            rec_copy(chosen, chosen_cap, "VM Driver Package");
            kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
            return 1;
        }
        if (g_last_key == KEY_2 || g_last_char == '2') {
            kbd_flush(); g_last_key = KEY_NONE; g_last_char = 0;
            return 0;
        }
        if (g_last_key == KEY_ENTER || g_last_key == KEY_1 || g_last_char == '1') {
            if (found >= 0) {
                (void)post_recovery_save_component(family, found);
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
