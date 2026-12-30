/*
 * NWdisketteOS v1.0 - kernel/ps2.c
 *
 * Isolated PS/2 input module: i8042 controller, PS/2 keyboard and PS/2
 * mouse (200 Hz, configured by mouse_init()). No other kernel file performs i8042 port I/O.
 */

#include <stdint.h>
#include "ps2.h"
#include "nw_io.h"
#include "nw_input.h"

/* Shared byte rings live in irq.c; input.c parses their contents. */
extern void kbd_ring_push(uint8_t b);
extern void mouse_ring_push(uint8_t b);

/* Shared input state reset helper (input.c) - sets cursor center/buttons. */
extern void mouse_init(void);

#define PS2_DATA_PORT 0x60
#define PS2_STAT_PORT 0x64
#define PS2_STAT_OBF  0x01
#define PS2_STAT_AUX  0x20

static int g_ps2_mouse_inited = 0;
static int g_ps2_recovery_polling = 0;

void ps2_set_recovery_mode(int mode)
{
    g_ps2_recovery_polling = (mode == 3) ? 1 : 0;
    if (g_ps2_recovery_polling) {
        outb(0xA1, (uint8_t)(inb(0xA1) | 0x10));
    }
}

/* -------------------------------------------------------------------------- */
/* Bounded i8042 helpers                                                      */
/* -------------------------------------------------------------------------- */

#define PS2_IO_TIMEOUT 1000000u

static int ps2_wait_inbuf(void)
{
    uint32_t t = PS2_IO_TIMEOUT;
    while (t--) {
        uint8_t st = inb(PS2_STAT_PORT);
        if (st == 0xFF) return 0;
        if ((st & 0x02) == 0) return 1;
    }
    return 0;
}

/* Wait for a controller/keyboard response (AUX=0). Any mouse byte that is
 * ahead of it is drained and discarded, never returned as a scancode/ACK. */
static int ps2_wait_outbuf(void)
{
    uint32_t t = PS2_IO_TIMEOUT;
    while (t--) {
        uint8_t st = inb(PS2_STAT_PORT);
        if (st == 0xFF) return 0;
        if ((st & PS2_STAT_OBF) == 0) continue;
        if (st & PS2_STAT_AUX) {
            (void)inb(PS2_DATA_PORT);
            continue;
        }
        return 1;
    }
    return 0;
}

/* Read out all pending bytes so stale keyboard/AUX data cannot block or
 * masquerade as a controller command response. */
static void ps2_flush_output(void)
{
    uint32_t guard = 1024;
    while (guard--) {
        uint8_t st = inb(PS2_STAT_PORT);
        if (st == 0xFF || (st & PS2_STAT_OBF) == 0) break;
        (void)inb(PS2_DATA_PORT);
    }
}

static void ps2_copy_detail(char *dst, int cap, const char *src)
{
    int i = 0;
    if (!dst || cap <= 0) return;
    if (src) {
        while (i < cap - 1 && src[i]) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = 0;
}

/* Boot Menu safety: if an AUX byte is waiting in the output buffer while
 * IRQ12 is masked, consume it so it cannot block keyboard processing. */
void ps2_drain_aux(void)
{
    uint32_t guard = 64;
    while (guard--) {
        uint8_t st = inb(PS2_STAT_PORT);
        if ((st & PS2_STAT_OBF) == 0) break;
        if ((st & PS2_STAT_AUX) != 0) {
            (void)inb(PS2_DATA_PORT);
        } else {
            break; /* leave keyboard byte for the keyboard path */
        }
    }
}

static uint8_t ps2_read_cmd_byte(uint8_t fallback)
{
    uint8_t cb = fallback;
    ps2_flush_output();
    if (ps2_wait_inbuf()) outb(PS2_STAT_PORT, 0x20);
    if (ps2_wait_outbuf()) cb = inb(PS2_DATA_PORT);
    return cb;
}

static void ps2_write_cmd_byte(uint8_t cb)
{
    if (ps2_wait_inbuf()) outb(PS2_STAT_PORT, 0x60);
    if (ps2_wait_inbuf()) outb(PS2_DATA_PORT, cb);
}

/* -------------------------------------------------------------------------- */
/* Keyboard-only initialization for early boot / Boot Menu                    */
/* -------------------------------------------------------------------------- */

void ps2_kbd_init(void)
{
    uint8_t cb;

    /* Guarantee IRQ12 is masked throughout text mode / Boot Menu. */
    outb(0xA1, (uint8_t)(inb(0xA1) | 0x10));

    /* Drain any stale keyboard/mouse bytes. */
    ps2_drain_aux();
    ps2_flush_output();

    /* Enable keyboard port/clock + IRQ1, keep translation and IRQ12 routing
     * enabled, but keep AUX clock disabled until the GUI initializes mouse. */
    cb = ps2_read_cmd_byte(0x45);
    cb = (uint8_t)(((cb | 0x43) & ~0x10) | 0x20);
    ps2_write_cmd_byte(cb);

    /* Enable keyboard scanning (0xF4). ACK is drained with a bounded wait. */
    if (ps2_wait_inbuf()) outb(PS2_DATA_PORT, 0xF4);
    if (ps2_wait_outbuf()) (void)inb(PS2_DATA_PORT);
    ps2_flush_output();

    /* Keep IRQ12 masked no matter what the controller returned. */
    outb(0xA1, (uint8_t)(inb(0xA1) | 0x10));
}

/* -------------------------------------------------------------------------- */
/* POST keyboard check and system reset                                       */
/* -------------------------------------------------------------------------- */

int ps2_post_test(void)
{
    uint32_t flags;
    uint8_t resp = 0;
    int ok = 0;

    __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
    ps2_flush_output();
    if (ps2_wait_inbuf()) {
        outb(PS2_DATA_PORT, 0xEE); /* echo command */
        if (ps2_wait_outbuf()) {
            resp = inb(PS2_DATA_PORT);
            if (resp == 0xEE) ok = 1;
        }
    }
    ps2_flush_output();
    if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
    return ok;
}

__attribute__((noreturn))
void ps2_system_reset(void)
{
    __asm__ __volatile__("cli");
    if (ps2_wait_inbuf()) outb(PS2_STAT_PORT, 0xFE);
    for (;;) __asm__ __volatile__("hlt");
}

/* -------------------------------------------------------------------------- */
/* Boot Menu / text-mode safe poll                                            */
/* -------------------------------------------------------------------------- */

void ps2_unmask_input_irqs(void)
{
    /* Unmask IRQ1 (keyboard) + cascade IRQ2 on master, IRQ12 (mouse) on slave.
     * A saved polling-mode recovery profile keeps IRQ12 masked. */
    outb(0x21, (uint8_t)(inb(0x21) & ~0x06u));
    if (g_ps2_recovery_polling)
        outb(0xA1, (uint8_t)(inb(0xA1) | 0x10u));
    else
        outb(0xA1, (uint8_t)(inb(0xA1) & ~0x10u));
}

void ps2_kbd_poll(void)
{
    int n = 32; /* bounded drain: prevents i8042 OBF overflow under mouse bursts */
    while (n-- > 0) {
        uint32_t flags;
        uint8_t st, data;

        __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
        st = inb(PS2_STAT_PORT);
        if (st == 0xFF || (st & PS2_STAT_OBF) == 0) {
            if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
            break;
        }
        data = inb(PS2_DATA_PORT);
        /* Demux strictly by AUX bit: mouse packets never become scancodes. */
        if (st & PS2_STAT_AUX) mouse_ring_push(data);
        else kbd_ring_push(data);
        if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
    }
}

/* Send a mouse command and wait (bounded) for its AUX ACK 0xFA. Keyboard
 * bytes are preserved; stale AUX data before ACK is discarded. */
static int ps2_mouse_probe_cmd(uint8_t cmd)
{
    uint32_t t = PS2_IO_TIMEOUT;
    if (!ps2_wait_inbuf()) return 0;
    outb(PS2_STAT_PORT, 0xD4);
    if (!ps2_wait_inbuf()) return 0;
    outb(PS2_DATA_PORT, cmd);
    while (t--) {
        uint8_t st = inb(PS2_STAT_PORT);
        uint8_t data;
        if (st == 0xFF) return 0;
        if ((st & PS2_STAT_OBF) == 0) continue;
        data = inb(PS2_DATA_PORT);
        if (st & PS2_STAT_AUX) {
            if (data == 0xFA) return 1;
        } else {
            kbd_ring_push(data);
        }
    }
    return 0;
}

int ps2_input_health_check(char *detail, int detail_cap)
{
    uint8_t st, cb, probe_cb;
    int irq1_cfg, irq12_cfg, pic_ok;

    if (detail && detail_cap > 0) detail[0] = 0;
    /* Drain stale port 0x60 data before probing; never issue 0xAA reset here
     * because it would wipe the mouse configuration. */
    ps2_flush_output();
    st = inb(PS2_STAT_PORT);
    if (st == 0xFF) {
        ps2_copy_detail(detail, detail_cap, "i8042 no response (status 0xFF)");
        return 0;
    }

    ps2_unmask_input_irqs();
    cb = ps2_read_cmd_byte(0xFF);
    if (cb == 0xFF) {
        ps2_copy_detail(detail, detail_cap, "i8042 command byte read timeout");
        return 0;
    }
    irq1_cfg = (cb & 0x01) != 0;
    irq12_cfg = (cb & 0x02) != 0;
    pic_ok = ((inb(0x21) & 0x02) == 0) && ((inb(0xA1) & 0x10) == 0);
    if (!irq1_cfg || !irq12_cfg || !pic_ok) {
        ps2_copy_detail(detail, detail_cap,
                        "IRQ1/IRQ12 masked (i8042 config or PIC)");
        return 0;
    }

    if (!ps2_post_test()) {
        ps2_copy_detail(detail, detail_cap, "i8042 keyboard echo failed");
        return 0;
    }

    /* Probe AUX/mouse command path with AUX clock temporarily enabled. */
    ps2_flush_output();
    probe_cb = (uint8_t)(cb & ~0x20u); /* enable AUX clock */
    ps2_write_cmd_byte(probe_cb);
    if (!ps2_mouse_probe_cmd(0xF2)) { /* identify: ACK without changing mode */
        ps2_flush_output();
        ps2_write_cmd_byte(cb);
        ps2_copy_detail(detail, detail_cap, "IRQ12/AUX mouse no ACK (0xFA)");
        return 0;
    }
    ps2_flush_output();     /* drain F2 device-ID byte after ACK */
    ps2_write_cmd_byte(cb); /* restore saved AUX clock state */
    ps2_flush_output();
    ps2_copy_detail(detail, detail_cap, "i8042 ok, IRQ1 + IRQ12 mouse ACK");
    return 1;
}

/* -------------------------------------------------------------------------- */
/* PS/2 mouse setup for GUI (200 Hz via mouse_init())                         */
/* -------------------------------------------------------------------------- */

void ps2_mouse_init_gui(void)
{
    if (g_ps2_mouse_inited) return;
    g_ps2_mouse_inited = 1;

    /* mouse_init() already resets cursor/buttons, detects IntelliMouse
     * (including wheel mode) and configures 200 Hz sample rate + reporting.
     * Do not send another reset/defaults or a 100 Hz command here, or the
     * wheel packet size and polling rate will be desynchronized. */
    mouse_init();

    /* Keep IRQ0/IRQ1/IRQ2 open and unmask IRQ12 (mouse). */
    outb(0x21, (uint8_t)(inb(0x21) & ~0x07));
    ps2_unmask_input_irqs();
    __asm__ __volatile__("sti" ::: "memory");
}

/* -------------------------------------------------------------------------- */
/* GUI non-blocking poll                                                      */
/* -------------------------------------------------------------------------- */

void ps2_gui_poll(void)
{
    int n = 32; /* bounded drain: prevents i8042 OBF overflow under mouse bursts */
    while (n-- > 0) {
        uint32_t flags;
        uint8_t st, data;

        /* Atomic status+data snapshot with respect to IRQ1/IRQ12. */
        __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
        st = inb(PS2_STAT_PORT);
        if (st == 0xFF || (st & PS2_STAT_OBF) == 0) {
            if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
            break;
        }
        data = inb(PS2_DATA_PORT);
        if (st & PS2_STAT_AUX) mouse_ring_push(data);
        else kbd_ring_push(data);
        if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
    }
}
