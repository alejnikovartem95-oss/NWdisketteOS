/*
 * NWdisketteOS v1.0 - kernel/bsod.c
 *
 * Blue Screen of Death (BSOD) variants for fatal CPU exceptions, explicit
 * kernel panics, memory/storage/boot/network/GUI errors. The screen always
 * explains the problem (type, code, details, registers when available) and
 * lets the user reboot with R/Enter or halt with any other key.
 */

#include <stdint.h>
#include "nw_bsod.h"
#include "nw_video.h"
#include "nw_lib.h"
#include "nw_input.h"
#include "nw_irq.h"
#include "ps2.h"
#include "mem.h"
#include "drivers.h"

int g_panic_occurred = 0;

static void bsod_hex(char *out, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    int i;
    out[0] = '0';
    out[1] = 'x';
    for (i = 0; i < 8; i++) out[2 + i] = hex[(v >> (28 - i * 4)) & 0xF];
    out[10] = 0;
}

static void bsod_kv(char *line, const char *label, uint32_t v)
{
    char hx[12];
    k_strcpy(line, label);
    bsod_hex(hx, v);
    k_append(line, hx);
}

static const char *bsod_exc_name(uint32_t v)
{
    switch (v) {
        case 0:  return "#DE Divide Error";
        case 1:  return "#DB Debug";
        case 2:  return "NMI Interrupt";
        case 3:  return "#BP Breakpoint";
        case 4:  return "#OF Overflow";
        case 5:  return "#BR BOUND Range";
        case 6:  return "#UD Invalid Opcode";
        case 7:  return "#NM Device Not Available";
        case 8:  return "#DF Double Fault";
        case 9:  return "Coprocessor Segment Overrun";
        case 10: return "#TS Invalid TSS";
        case 11: return "#NP Segment Not Present";
        case 12: return "#SS Stack-Segment Fault";
        case 13: return "#GP General Protection";
        case 14: return "#PF Page Fault";
        case 16: return "#MF x87 FPU Error";
        case 17: return "#AC Alignment Check";
        case 18: return "#MC Machine Check";
        case 19: return "#XM SIMD Exception";
        case 20: return "#VE Virtualization";
        case 30: return "#SX Security Exception";
        default: return "Reserved / Unknown";
    }
}

static void bsod_kind_info(int kind, const char **tag, const char **title,
                           const char **hint, uint32_t *accent)
{
    *accent = 0x7DD3FCu;
    switch (kind) {
        case BSOD_KIND_EXCEPTION:
            *tag = "EXCEPTION";
            *title = "CPU EXCEPTION";
            *hint = "Hint: CPU fault. Note EIP/CS and reboot; use Safe Mode if it repeats.";
            *accent = 0x93C5FDu;
            break;
        case BSOD_KIND_PANIC:
            *tag = "PANIC";
            *title = "KERNEL PANIC";
            *hint = "Hint: Reboot. If this repeats, note the message/code and use Safe Mode.";
            *accent = 0xFCA5A5u;
            break;
        case BSOD_KIND_MEMORY:
            *tag = "MEMORY";
            *title = "MEMORY ERROR";
            *hint = "Hint: Memory exhausted or heap corrupt. Close apps or reboot.";
            *accent = 0xFCD34Du;
            break;
        case BSOD_KIND_STORAGE:
            *tag = "STORAGE";
            *title = "STORAGE ERROR";
            *hint = "Hint: Disk/NWFS error. Reboot, run fsck or use Boot Menu recovery.";
            *accent = 0xFDBA74u;
            break;
        case BSOD_KIND_BOOT:
            *tag = "BOOT";
            *title = "BOOT ERROR";
            *hint = "Hint: Boot check failed. Reboot and choose Recovery tools in Boot Menu.";
            *accent = 0xFDE68Au;
            break;
        case BSOD_KIND_NETWORK:
            *tag = "NETWORK";
            *title = "NETWORK ERROR";
            *hint = "Hint: Network fault. Check RTL8139 adapter and DHCP/network config.";
            *accent = 0x86EFACu;
            break;
        case BSOD_KIND_GUI:
            *tag = "GUI";
            *title = "GUI ERROR";
            *hint = "Hint: GUI fault. Reboot; try Safe Mode from Boot Menu if it repeats.";
            *accent = 0xC4B5FDu;
            break;
        default:
            *tag = "STOP";
            *title = "SYSTEM STOP";
            *hint = "Hint: Unknown fatal error. Reboot; if it repeats, use Safe Mode.";
            *accent = 0x7DD3FCu;
            break;
    }
}

static int bsod_margin(int sw)
{
    return sw >= 900 ? 48 : 16;
}

static int bsod_max_chars(int x)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int mc = (sw - bsod_margin(sw) - x) / 16;
    if (mc < 8) mc = 8;
    return mc;
}

/* Scale-2 text wrapping so long BSOD/POST lines never leave the screen. */
static int bsod_wrap_draw(int x, int y, const char *s, uint32_t color,
                          int max_chars, int line_h)
{
    if (!s || max_chars <= 0) return y;
    while (*s) {
        int n = 0, k, i;
        char buf[192];
        while (s[n] && n < max_chars) n++;
        if (s[n]) {
            k = n;
            while (k > 0 && s[k] != ' ') k--;
            if (k > 0) n = k;
        }
        if (n <= 0) break;
        if (n > 191) n = 191;
        for (i = 0; i < n; i++) buf[i] = s[i];
        buf[n] = 0;
        draw_text_t(x, y, buf, color, 2);
        y += line_h;
        s += n;
        while (*s == ' ') s++;
    }
    return y;
}

static int bsod_wrap_count(const char *s, int max_chars)
{
    int lines = 0;
    if (!s || max_chars <= 0) return 0;
    while (*s) {
        int n = 0, k;
        while (s[n] && n < max_chars) n++;
        if (s[n]) {
            k = n;
            while (k > 0 && s[k] != ' ') k--;
            if (k > 0) n = k;
        }
        if (n <= 0) break;
        lines++;
        s += n;
        while (*s == ' ') s++;
    }
    return lines;
}

static void bsod_line(int x, int *y, const char *text, uint32_t color)
{
    *y = bsod_wrap_draw(x, *y, text, color, bsod_max_chars(x), 22);
}

static void bsod_draw(int kind, const char *title, const char *detail,
                      uint32_t code, const bsod_regs_t *regs)
{
    const char *tag, *def_title, *hint;
    uint32_t accent;
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = bsod_margin(sw);
    int sub_x = margin + 96;
    int y;
    char line[160];
    char hx[12];

    bsod_kind_info(kind, &tag, &def_title, &hint, &accent);
    if (!title || !title[0]) title = def_title;

    fill_screen(0x082A75u);
    fill_rect(0, 0, sw, 8, accent);
    fill_rect(0, 8, sw, 52, 0x051A4Du);
    draw_text_t(margin, 22, "NWdisketteOS - Blue Screen of Death", 0xDCE9FFu, 2);
    {
        int tx = sw - margin - k_strlen(tag) * 16;
        if (tx < margin) tx = margin;
        draw_text_t(tx, 22, tag, accent, 2);
    }
    draw_text_t(margin, 70, ":(", 0xFFFFFFu, 4);
    draw_text_t(sub_x, 72, title, 0xFFFFFFu, 2);
    (void)bsod_wrap_draw(sub_x, 94,
                         "System halted to prevent data corruption.",
                         0xC7D7FFu, bsod_max_chars(sub_x), 20);
    fill_rect(margin, 120, sw - margin * 2, 1, 0x6EA8FFu);
    y = 128;

    if (kind == BSOD_KIND_EXCEPTION && regs) {
        line[0] = 0;
        k_append(line, "Vector: ");
        bsod_hex(hx, regs->vector);
        k_append(line, hx);
        k_append(line, "  ");
        k_append(line, bsod_exc_name(regs->vector));
        bsod_line(margin, &y, line, 0xFFFFFFu);

        bsod_kv(line, "Error code: ", regs->err);
        bsod_line(margin, &y, line, 0xFFFFFFu);

        line[0] = 0;
        k_append(line, "EIP: ");
        bsod_hex(hx, regs->eip); k_append(line, hx);
        k_append(line, "  CS: ");
        bsod_hex(hx, regs->cs); k_append(line, hx);
        k_append(line, "  EFLAGS: ");
        bsod_hex(hx, regs->eflags); k_append(line, hx);
        bsod_line(margin, &y, line, 0xFFFFFFu);

        bsod_kv(line, "CR2: ", regs->cr2);
        bsod_line(margin, &y, line, 0xFFFFFFu);

        line[0] = 0;
        k_append(line, "EAX="); bsod_hex(hx, regs->eax); k_append(line, hx);
        k_append(line, " EBX="); bsod_hex(hx, regs->ebx); k_append(line, hx);
        k_append(line, " ECX="); bsod_hex(hx, regs->ecx); k_append(line, hx);
        k_append(line, " EDX="); bsod_hex(hx, regs->edx); k_append(line, hx);
        bsod_line(margin, &y, line, 0xDCE9FFu);

        line[0] = 0;
        k_append(line, "ESI="); bsod_hex(hx, regs->esi); k_append(line, hx);
        k_append(line, " EDI="); bsod_hex(hx, regs->edi); k_append(line, hx);
        k_append(line, " EBP="); bsod_hex(hx, regs->ebp); k_append(line, hx);
        k_append(line, " ESP="); bsod_hex(hx, regs->esp); k_append(line, hx);
        bsod_line(margin, &y, line, 0xDCE9FFu);
    } else {
        if (detail && detail[0]) {
            line[0] = 0;
            k_append(line, "Message: ");
            k_append(line, detail);
            bsod_line(margin, &y, line, 0xFFFFFFu);
        }
        bsod_kv(line, "Code: ", code);
        bsod_line(margin, &y, line, 0xFFFFFFu);

        if (kind == BSOD_KIND_PANIC) {
            if (regs) {
                line[0] = 0;
                k_append(line, "EIP: ");
                bsod_hex(hx, regs->eip); k_append(line, hx);
                k_append(line, " ESP: ");
                bsod_hex(hx, regs->esp); k_append(line, hx);
                k_append(line, " EBP: ");
                bsod_hex(hx, regs->ebp); k_append(line, hx);
                bsod_line(margin, &y, line, 0xDCE9FFu);
            }
            bsod_line(margin, &y, "Type: kernel_panic() (no CPU exception frame).", 0xC7D7FFu);
        } else if (kind == BSOD_KIND_MEMORY) {
            uint32_t total = 0, used = 0, freeb = 0;
            kmem_stats(&total, &used, &freeb);
            line[0] = 0;
            k_append(line, "Heap total: "); k_append_uint(line, total / 1024u); k_append(line, " KB");
            k_append(line, " used: "); k_append_uint(line, used / 1024u); k_append(line, " KB");
            k_append(line, " free: "); k_append_uint(line, freeb / 1024u); k_append(line, " KB");
            bsod_line(margin, &y, line, 0xDCE9FFu);
            bsod_line(margin, &y, "Check: kmalloc() returned 0 or heap metadata is invalid.", 0xC7D7FFu);
        } else if (kind == BSOD_KIND_STORAGE) {
            bsod_line(margin, &y, "Device: FDD0 / NWFS LBA 600, data 601..728.", 0xDCE9FFu);
            bsod_line(margin, &y, "Check: floppy, FDC retries, nwsh fsck, Boot Menu recovery.", 0xC7D7FFu);
        } else if (kind == BSOD_KIND_BOOT) {
            line[0] = 0;
            k_append(line, "Video: "); k_append_uint(line, (uint32_t)g_fb_w);
            k_append_ch(line, 'x'); k_append_uint(line, (uint32_t)g_fb_h);
            k_append(line, " pitched "); k_append_uint(line, g_fb_pitch);
            k_append(line, " bytes");
            bsod_line(margin, &y, line, 0xDCE9FFu);
            bsod_line(margin, &y, "Check: Boot Menu -> Recovery tools / Disk scan.", 0xC7D7FFu);
        } else if (kind == BSOD_KIND_NETWORK) {
            line[0] = 0;
            k_append(line, "NIC: "); k_append(line, g_nic_ok ? g_nic_name : "not detected");
            k_append(line, " PCI devices: "); k_append_uint(line, (uint32_t)g_pci_count);
            bsod_line(margin, &y, line, 0xDCE9FFu);
            bsod_line(margin, &y, "Check: RTL8139, network config, DHCP/IP settings.", 0xC7D7FFu);
        } else if (kind == BSOD_KIND_GUI) {
            line[0] = 0;
            k_append(line, "Video mode: "); k_append_uint(line, (uint32_t)g_fb_w);
            k_append_ch(line, 'x'); k_append_uint(line, (uint32_t)g_fb_h);
            k_append(line, " logical "); k_append_uint(line, (uint32_t)g_sw);
            k_append_ch(line, 'x'); k_append_uint(line, (uint32_t)g_sh);
            bsod_line(margin, &y, line, 0xDCE9FFu);
            bsod_line(margin, &y, "Check: reboot or try Safe Mode (800x600).", 0xC7D7FFu);
        } else {
            bsod_line(margin, &y, "The kernel could not recover from this condition.", 0xC7D7FFu);
        }
    }

    (void)bsod_wrap_draw(margin, sh - 100, hint, 0xB9D7FFu,
                         bsod_max_chars(margin), 20);
    draw_text_t(margin, sh - 48,
                "Press R/Enter to reboot. Any other key halts.",
                0xFFFFFFu, 2);
    line[0] = 0;
    k_append(line, "T: "); k_append_uint(line, ms_now());
    k_append(line, "ms  V: "); k_append_uint(line, (uint32_t)g_fb_w);
    k_append_ch(line, 'x'); k_append_uint(line, (uint32_t)g_fb_h);
    k_append(line, "  K: "); k_append_uint(line, kernel_size_bytes());
    k_append(line, "B");
    draw_text_t(margin, sh - 22, line, 0x8FB8FFu, 2);
    swap_buffers();
}

static const char BSOD_POST_OPT1[] =
    "[1] \200\242\342\256\242\256\341\341\342\240\255\256\242\253\245\255\250\245"
    " (reinit / fallback driver)";
static const char BSOD_POST_OPT2[] =
    "[2] \217\340\256\244\256\253\246\250\342\354 \241\245\247 \252\256\254\257\256\255\245\255\342\240"
    " (non-critical only)";
static const char BSOD_POST_CRIT_MSG[] =
    "\215\245\244\256\341\342\343\257\255\256: \252\340\250\342\250\347\245\341\252\250\251 \252\256\254\257\256\255\245\255\342";

static void bsod_post_draw(const bsod_post_info_t *info, const char *notice,
                           uint32_t notice_color)
{
    int sw = g_sw > 0 ? g_sw : 800;
    int sh = g_sh > 0 ? g_sh : 600;
    int margin = bsod_margin(sw);
    int sub_x = margin + 96;
    int y, box_y, box_h, opt_max, lines;
    const char *title = "POST COMPONENT FAILURE";
    const char *component = "unknown component";
    const char *detail = "component check failed";
    char line[160];

    if (info) {
        if (info->title && info->title[0]) title = info->title;
        if (info->component && info->component[0]) component = info->component;
        if (info->detail && info->detail[0]) detail = info->detail;
    }

    fill_screen(0x082A75u);
    fill_rect(0, 0, sw, 8, 0xFF6B6Bu);
    fill_rect(0, 8, sw, 52, 0x051A4Du);
    draw_text_t(margin, 22, "NWdisketteOS - POST Failure / BSOD", 0xDCE9FFu, 2);
    {
        const char *tag = "POST";
        int tx = sw - margin - k_strlen(tag) * 16;
        if (tx < margin) tx = margin;
        draw_text_t(tx, 22, tag, 0xFF9B9Bu, 2);
    }
    draw_text_t(margin, 70, ":(", 0xFFFFFFu, 4);
    draw_text_t(sub_x, 72, title, 0xFFFFFFu, 2);
    (void)bsod_wrap_draw(sub_x, 94,
                         "A component failed the Power-On Self-Test.",
                         0xC7D7FFu, bsod_max_chars(sub_x), 20);
    fill_rect(margin, 134, sw - margin * 2, 1, 0x6EA8FFu);

    y = 142;
    line[0] = 0;
    k_append(line, "Component: ");
    k_append(line, component);
    bsod_line(margin, &y, line, 0xFFFFFFu);

    line[0] = 0;
    k_append(line, "Error: ");
    k_append(line, detail);
    bsod_line(margin, &y, line, 0xFFFFFFu);

    bsod_kv(line, "Code: ", info ? info->code : 0u);
    bsod_line(margin, &y, line, 0xFFFFFFu);

    if (info && info->critical) {
        bsod_line(margin, &y, "Status: CRITICAL (cannot skip).", 0xFF9B9Bu);
    } else {
        bsod_line(margin, &y, "Status: NON-CRITICAL (can skip).", 0x86EFACu);
    }

    y += 6;
    opt_max = bsod_max_chars(margin + 14);
    lines = bsod_wrap_count(BSOD_POST_OPT1, opt_max) +
            bsod_wrap_count(BSOD_POST_OPT2, opt_max) + 2;
    box_h = 16 + lines * 22;
    box_y = y;
    fill_rect(margin, box_y, sw - margin * 2, box_h, 0x061E55u);
    draw_rect(margin, box_y, sw - margin * 2, box_h, 0x6EA8FFu);
    y = box_y + 8;
    y = bsod_wrap_draw(margin + 14, y, BSOD_POST_OPT1, 0xFFFFFFu, opt_max, 22);
    y = bsod_wrap_draw(margin + 14, y, BSOD_POST_OPT2,
                       (info && info->critical) ? 0x8FA8D8u : 0xFFFFFFu,
                       opt_max, 22);
    draw_text_t(margin + 14, y, "[3] Reboot", 0xFFFFFFu, 2);
    y += 22;
    draw_text_t(margin + 14, y, "[4] Power Off", 0xFFFFFFu, 2);
    y = box_y + box_h + 10;

    if (notice && notice[0]) {
        int nl = bsod_wrap_count(notice, bsod_max_chars(margin + 8));
        if (nl < 1) nl = 1;
        fill_rect(margin, y - 2, sw - margin * 2, nl * 22 + 6, 0x051A4Du);
        (void)bsod_wrap_draw(margin + 8, y + 1, notice, notice_color,
                             bsod_max_chars(margin + 8), 22);
    }

    draw_text_t(margin, sh - 22, "Select a recovery action with keys 1-4.",
                0x8FB8FFu, 2);
    swap_buffers();
}

int bsod_post_menu(const bsod_post_info_t *info)
{
    const char *notice = info ? info->notice : 0;
    uint32_t notice_color = 0xFFB86Bu;
    uint8_t sc;

    kbd_flush();
    bsod_post_draw(info, notice, notice_color);
    for (;;) {
        ps2_kbd_poll();
        while (kbd_ring_pop(&sc)) {
            if (sc & 0x80) continue; /* key release */
            if (sc == 0x02) return BSOD_POST_AUTO;
            if (sc == 0x03) {
                if (info && info->critical) {
                    notice = BSOD_POST_CRIT_MSG;
                    notice_color = 0xFF6B6Bu;
                    bsod_post_draw(info, notice, notice_color);
                    continue;
                }
                return BSOD_POST_CONTINUE;
            }
            if (sc == 0x04) return BSOD_POST_REBOOT;
            if (sc == 0x05) return BSOD_POST_POWEROFF;
        }
        __asm__ __volatile__("pause");
    }
}

static void bsod_halt_forever(void)
{
    __asm__ __volatile__("cli");
    for (;;) __asm__ __volatile__("hlt");
}

__attribute__((noreturn))
void bsod_show(int kind, const char *title, const char *detail,
               uint32_t code, const bsod_regs_t *regs)
{
    uint8_t sc;
    __asm__ __volatile__("cli");
    g_panic_occurred = 1;
    bsod_draw(kind, title, detail, code, regs);
    kbd_flush();
    for (;;) {
        ps2_kbd_poll();
        while (kbd_ring_pop(&sc)) {
            if (sc == 0x13 || sc == 0x1C) { /* R or Enter */
                ps2_system_reset();
            }
            bsod_halt_forever();
        }
        __asm__ __volatile__("pause");
    }
}

__attribute__((noreturn))
void bsod_exception(uint32_t vector, uint32_t err, const bsod_regs_t *regs)
{
    const char *title = (vector == 14) ? "PAGE FAULT" : "CPU EXCEPTION";
    bsod_show(BSOD_KIND_EXCEPTION, title, bsod_exc_name(vector), err, regs);
}

__attribute__((noreturn))
void kernel_panic(const char *msg, uint32_t err_code)
{
    bsod_regs_t r;
    uint32_t eip, esp, ebp;
    __asm__ __volatile__("call 1f\n1:\n\tpopl %0" : "=r"(eip));
    __asm__ __volatile__("movl %%esp, %0" : "=r"(esp));
    __asm__ __volatile__("movl %%ebp, %0" : "=r"(ebp));
    r.vector = 0; r.err = 0;
    r.eip = eip; r.cs = 0x08; r.eflags = 0;
    r.eax = r.ebx = r.ecx = r.edx = 0;
    r.esi = r.edi = 0; r.ebp = ebp; r.esp = esp;
    r.cr2 = 0;
    bsod_show(BSOD_KIND_PANIC, "KERNEL PANIC",
              (msg && msg[0]) ? msg : "Unspecified kernel panic",
              err_code, &r);
}
