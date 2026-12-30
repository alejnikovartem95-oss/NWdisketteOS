/*
 * NWdisketteOS v1.0 - kernel/ps2.c
 *
 * Isolated PS/2 input module: i8042 controller, PS/2 keyboard and PS/2
 * mouse (100 Hz). No other kernel file performs i8042 port I/O.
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

/* -------------------------------------------------------------------------- */
/* Bounded i8042 helpers                                                      */
/* -------------------------------------------------------------------------- */

static int ps2_wait_inbuf(void)
{
    uint32_t t = 100000;
    while (t--) {
        if ((inb(PS2_STAT_PORT) & 0x02) == 0) return 1;
    }
    return 0;
}

static int ps2_wait_outbuf(void)
{
    uint32_t t = 100000;
    while (t--) {
        if ((inb(PS2_STAT_PORT) & PS2_STAT_OBF) != 0) return 1;
    }
    return 0;
}

static void ps2_flush_output(void)
{
    uint32_t guard = 128;
    while ((inb(PS2_STAT_PORT) & PS2_STAT_OBF) != 0 && guard--) {
        (void)inb(PS2_DATA_PORT);
    }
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

    /* Enable keyboard port/clock and IRQ1, keep translation, disable AUX
     * clock and AUX IRQ so no mouse traffic arrives before the GUI. */
    cb = ps2_read_cmd_byte(0x45);
    cb = (uint8_t)((cb | 0x41) & ~0x12); /* IRQ1 + translation, kbd clock on */
    cb = (uint8_t)(cb | 0x20);            /* disable AUX clock for now */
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

void ps2_kbd_poll(void)
{
    int n = 16;
    while (n-- > 0) {
        uint32_t flags;
        uint8_t st, data;

        __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
        st = inb(PS2_STAT_PORT);
        if ((st & PS2_STAT_OBF) == 0) {
            if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
            break;
        }
        data = inb(PS2_DATA_PORT);
        /* Only real keyboard bytes go to the keyboard ring; AUX bytes are
         * discarded in text mode / Boot Menu. */
        if ((st & (PS2_STAT_OBF | PS2_STAT_AUX)) == PS2_STAT_OBF) {
            kbd_ring_push(data);
        }
        if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
    }
}

/* -------------------------------------------------------------------------- */
/* PS/2 mouse setup for GUI (100 Hz, bounded timeouts)                        */
/* -------------------------------------------------------------------------- */

static int ps2_mouse_send_cmd(uint8_t cmd)
{
    int tries = 8;
    if (!ps2_wait_inbuf()) return 0;
    outb(PS2_STAT_PORT, 0xD4);
    if (!ps2_wait_inbuf()) return 0;
    outb(PS2_DATA_PORT, cmd);
    while (tries-- > 0) {
        if (!ps2_wait_outbuf()) return 0;
        if (inb(PS2_DATA_PORT) == 0xFA) return 1; /* ACK */
    }
    return 0;
}

void ps2_mouse_init_gui(void)
{
    uint8_t cb;

    if (g_ps2_mouse_inited) return;
    g_ps2_mouse_inited = 1;

    /* Reset shared cursor/button state in input.c. */
    mouse_init();

    /* Clear output buffer (hard bounded limit). */
    ps2_flush_output();

    /* Enable auxiliary PS/2 mouse port. */
    if (ps2_wait_inbuf()) outb(PS2_STAT_PORT, 0xA8);

    /* Save/restore Command Byte: keyboard IRQ1 + translation + mouse IRQ12,
     * both port clocks enabled. Sequence: (cb | 0x43) & ~0x30. */
    cb = ps2_read_cmd_byte(0x47);
    cb = (uint8_t)((cb | 0x43) & ~0x30);
    ps2_write_cmd_byte(cb);

    /* Mouse commands with hard timeouts: defaults -> 100 Hz -> enable
     * data reporting last. */
    (void)ps2_mouse_send_cmd(0xF6);
    if (ps2_mouse_send_cmd(0xF3)) { /* set sample rate */
        (void)ps2_mouse_send_cmd(100);
    }
    (void)ps2_mouse_send_cmd(0xF4); /* enable reporting */

    /* Drain leftover ACK/report bytes (bounded). */
    ps2_flush_output();

    /* Unmask IRQ0 (timer), IRQ1 (keyboard), IRQ2 (cascade), IRQ12 (mouse). */
    outb(0x21, (uint8_t)(inb(0x21) & ~0x07));
    outb(0xA1, (uint8_t)(inb(0xA1) & ~(1 << 4)));
    __asm__ __volatile__("sti" ::: "memory");
}

/* -------------------------------------------------------------------------- */
/* GUI non-blocking poll                                                      */
/* -------------------------------------------------------------------------- */

void ps2_gui_poll(void)
{
    int n = 16;
    while (n-- > 0) {
        uint32_t flags;
        uint8_t st, data;

        /* Atomic status+data snapshot with respect to IRQ1/IRQ12. */
        __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
        st = inb(PS2_STAT_PORT);
        if ((st & PS2_STAT_OBF) == 0) {
            if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
            break;
        }
        data = inb(PS2_DATA_PORT);
        if ((st & (PS2_STAT_OBF | PS2_STAT_AUX)) == PS2_STAT_OBF) {
            kbd_ring_push(data);
        } else if ((st & (PS2_STAT_OBF | PS2_STAT_AUX)) ==
                   (PS2_STAT_OBF | PS2_STAT_AUX)) {
            mouse_ring_push(data);
        }
        if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
    }
}
