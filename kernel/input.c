#include <stdint.h>
#include "nw_input.h"
#include "nw_irq.h"
#include "nw_video.h"
#include "nw_lib.h"
#include "nw_io.h"
#include "drivers.h"

int g_mouse_x = 400;
int g_mouse_y = 300;

/* -------------------------------------------------------------------------- */
/* Input: PS/2 mouse + keyboard (bytes arrive via IRQ1/IRQ12 rings)           */
/* -------------------------------------------------------------------------- */

uint8_t g_mouse_buttons = 0;
int g_mouse_wheel = 0;
static int g_mouse_present = 0;
static int g_mouse_wheel_mode = 0;
static uint8_t g_mouse_packet[4];
int g_mouse_cycle = 0;
static int g_mouse_force_legacy = 0;
static int g_mouse_drop_bytes = 0;

static void mouse_clamp_pos(void) {
    int maxx = (int)g_fb_w - 1;
    int maxy = (int)g_fb_h - 1;
    if (g_sw > 0 && g_sh > 0 && g_scale > 0) {
        int lx = g_sw * g_scale - 1;
        int ly = g_sh * g_scale - 1;
        if (lx >= 0 && lx < maxx) maxx = lx;
        if (ly >= 0 && ly < maxy) maxy = ly;
    }
    if (maxx < 0) maxx = 0;
    if (maxy < 0) maxy = 0;
    if (g_mouse_x < 0) g_mouse_x = 0;
    if (g_mouse_y < 0) g_mouse_y = 0;
    if (g_mouse_x > maxx) g_mouse_x = maxx;
    if (g_mouse_y > maxy) g_mouse_y = maxy;
}

extern void mouse_drain_i8042(void);
static int mouse_write_cmd_ack(uint8_t cmd);
static void mouse_flush_output(void);

void mouse_set_force_legacy(int on) {
    uint8_t dummy;
    g_mouse_force_legacy = on ? 1 : 0;
    if (g_mouse_force_legacy) {
        g_mouse_wheel_mode = 0;
        g_mouse_cycle = 0;
        g_mouse_drop_bytes = 0;
        mouse_drain_i8042();
        while (mouse_ring_pop(&dummy)) {}
        /* Hardware switch: IntelliMouse 4-byte -> standard 3-byte. */
        (void)mouse_write_cmd_ack(0xF6); /* Set Defaults */
        (void)mouse_write_cmd_ack(0xF4); /* Enable Data Reporting */
        mouse_flush_output();
        while (mouse_ring_pop(&dummy)) {}
        g_mouse_wheel_mode = 0;
        g_mouse_cycle = 0;
    }
}

int g_last_key = KEY_NONE;
char g_last_char = 0;
int g_kbd_layout = 0; /* 0 = EN, 1 = RU (CP866) */

static uint8_t ru_to_upper(uint8_t c) {
    if (c >= 0xA0 && c <= 0xAF) return (uint8_t)(c - 0x20);
    if (c >= 0xE0 && c <= 0xEF) return (uint8_t)(c - 0x50);
    if (c == 0xF1) return 0xF0;
    return c;
}
static uint8_t ru_to_lower(uint8_t c) {
    if (c >= 0x80 && c <= 0x8F) return (uint8_t)(c + 0x20);
    if (c >= 0x90 && c <= 0x9F) return (uint8_t)(c + 0x50);
    if (c == 0xF0) return 0xF1;
    return c;
}
static int ru_is_letter(uint8_t c) {
    return (c >= 0x80 && c <= 0x9F) || (c >= 0xA0 && c <= 0xAF) ||
           (c >= 0xE0 && c <= 0xEF) || c == 0xF0 || c == 0xF1;
}

typedef struct { uint8_t key; char ch; } KeyEvent;
#define KEYQ_SIZE 32
static KeyEvent g_keyq[KEYQ_SIZE];
static volatile uint8_t g_keyq_head = 0, g_keyq_tail = 0;

static void keyq_push(uint8_t key, char ch) {
    uint8_t nh = (uint8_t)((g_keyq_head + 1) & (KEYQ_SIZE - 1));
    if (nh != g_keyq_tail) { g_keyq[g_keyq_head].key = key; g_keyq[g_keyq_head].ch = ch; g_keyq_head = nh; }
}
int keyq_pop(int *key, char *ch) {
    if (g_keyq_tail == g_keyq_head) return 0;
    *key = g_keyq[g_keyq_tail].key; *ch = g_keyq[g_keyq_tail].ch;
    g_keyq_tail = (uint8_t)((g_keyq_tail + 1) & (KEYQ_SIZE - 1));
    return 1;
}
void keyq_reset(void) { g_keyq_head = g_keyq_tail = 0; }
static void emit_key(int key, char ch) {
    g_last_key = key; g_last_char = ch;
    keyq_push((uint8_t)key, ch);
}

/* --- exported for drivers.c / net.c -------------------------------------- */
uint32_t nwos_ticks(void) { return g_ticks; }

static int kbd_shift = 0, kbd_caps = 0, kbd_e0 = 0, kbd_ctrl = 0;
static int kbd_alt = 0, kbd_alt_shift = 0;

static void kbd_update_layout_combo(void) {
    if (kbd_alt && kbd_shift) {
        if (!kbd_alt_shift) { g_kbd_layout = !g_kbd_layout; kbd_alt_shift = 1; }
    } else {
        kbd_alt_shift = 0;
    }
}

static uint8_t g_usb_kbd_prev[8];
static uint8_t g_usb_kbd_mods = 0;

static int usb_hid_usage_to_char(uint8_t usage, int shift, int caps, int layout, char *ch_out, int *key_out) {
    /* letters */
    if (usage >= 0x04 && usage <= 0x1D) {
        static const uint8_t ru_letters[26] = {
            0xE4,0xA8,0xE1,0xA2,0xE3,0xA0,0xAF,0xE0,0xE8,0xAE,0xAB,0xA4,0xEC,
            0xE2,0xE9,0xA7,0xA9,0xAA,0xEB,0xA5,0xA3,0xAC,0xE6,0xE7,0xAD,0xEF
        };
        uint8_t c;
        int up = shift ^ caps;
        if (layout) {
            c = ru_letters[usage - 0x04];
            if (up) c = ru_to_upper(c);
        } else {
            c = (uint8_t)('a' + (usage - 0x04));
            if (up) c = (uint8_t)(c - 'a' + 'A');
        }
        *ch_out = (char)c; *key_out = KEY_CHAR; return 1;
    }
    /* numbers */
    if (usage >= 0x1E && usage <= 0x27) {
        static const char nrm[] = "1234567890";
        static const char sft[] = "!@#$%^&*()";
        char c = shift ? sft[usage - 0x1E] : nrm[usage - 0x1E];
        *ch_out = c; *key_out = KEY_CHAR; return 1;
    }
    switch (usage) {
        case 0x28: *key_out = KEY_ENTER; *ch_out = '\n'; return 1;
        case 0x29: *key_out = KEY_ESC; *ch_out = 0; return 1;
        case 0x2A: *key_out = KEY_BACKSPACE; *ch_out = '\b'; return 1;
        case 0x2B: *key_out = KEY_TAB; *ch_out = '\t'; return 1;
        case 0x2C: *key_out = KEY_CHAR; *ch_out = ' '; return 1;
        case 0x2D: *key_out = KEY_CHAR; *ch_out = shift ? '_' : '-'; return 1;
        case 0x2E: *key_out = KEY_CHAR; *ch_out = shift ? '+' : '='; return 1;
        case 0x2F: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0x95 : 0xE5) : (shift ? '{' : '['); return 1;
        case 0x30: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0x9A : 0xEA) : (shift ? '}' : ']'); return 1;
        case 0x31: *key_out = KEY_CHAR; *ch_out = shift ? '|' : '\\'; return 1;
        case 0x33: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0x86 : 0xA6) : (shift ? ':' : ';'); return 1;
        case 0x34: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0x9D : 0xED) : (shift ? '"' : '\''); return 1;
        case 0x35: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0xF0 : 0xF1) : (shift ? '~' : '`'); return 1;
        case 0x36: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0x81 : 0xA1) : (shift ? '<' : ','); return 1;
        case 0x37: *key_out = KEY_CHAR; *ch_out = layout ? (char)(shift ? 0x9E : 0xEE) : (shift ? '>' : '.'); return 1;
        case 0x38: *key_out = KEY_CHAR; *ch_out = layout ? (shift ? ',' : '.') : (shift ? '?' : '/'); return 1;
        case 0x39: /* Caps Lock */ return 0;
        case 0x4A: *key_out = KEY_HOME; *ch_out = 0; return 1;
        case 0x4B: *key_out = KEY_PGUP; *ch_out = 0; return 1;
        case 0x4C: *key_out = KEY_DELETE; *ch_out = 0; return 1;
        case 0x4D: *key_out = KEY_END; *ch_out = 0; return 1;
        case 0x4E: *key_out = KEY_PGDN; *ch_out = 0; return 1;
        case 0x4F: *key_out = KEY_RIGHT; *ch_out = 0; return 1;
        case 0x50: *key_out = KEY_LEFT; *ch_out = 0; return 1;
        case 0x51: *key_out = KEY_DOWN; *ch_out = 0; return 1;
        case 0x52: *key_out = KEY_UP; *ch_out = 0; return 1;
        default: return 0;
    }
}

void nwos_usb_kbd_report(const uint8_t *r, int len) {
    uint8_t mods, prev_mods;
    int shift, ctrl, alt, i;
    if (!r || len < 8) return;
    mods = r[0];
    prev_mods = g_usb_kbd_mods;
    shift = (mods & 0x22) != 0; /* LSHIFT/RSHIFT */
    ctrl = (mods & 0x11) != 0;  /* LCTRL/RCTRL */
    alt = (mods & 0x44) != 0;   /* LALT/RALT */
    if (alt && shift && !(((prev_mods & 0x44) != 0) && ((prev_mods & 0x22) != 0)))
        g_kbd_layout = !g_kbd_layout;
    /* handle caps lock toggle on press edge */
    for (i = 2; i < 8; i++) {
        uint8_t u = r[i];
        int was = 0, j;
        if (u == 0 || u == 1) continue; /* 1 = rollover */
        for (j = 2; j < 8; j++) if (g_usb_kbd_prev[j] == u) { was = 1; break; }
        if (was) continue;
        if (u == 0x39) { /* Caps Lock */
            kbd_caps = !kbd_caps;
            continue;
        }
        {
            char ch = 0; int key = KEY_NONE;
            if (usb_hid_usage_to_char(u, shift, kbd_caps, g_kbd_layout, &ch, &key)) {
                if (ctrl && key == KEY_CHAR) {
                    if (u == 0x0F) { emit_key(KEY_CTRL_L, 0); continue; }
                    if (u == 0x06) { emit_key(KEY_CTRL_C, 0); continue; }
                    if (u == 0x18) { emit_key(KEY_CTRL_U, 0); continue; }
                    continue;
                }
                emit_key(key, ch);
            }
        }
    }
    (void)prev_mods;
    memcpy(g_usb_kbd_prev, r, 8);
    g_usb_kbd_mods = mods;
}

void nwos_usb_mouse_report(const uint8_t *r, int len) {
    int dx, dy;
    uint8_t btn;
    if (!r || len < 3) return;
    btn = r[0] & 0x07;
    dx = (int8_t)r[1];
    dy = (int8_t)r[2];
    g_mouse_buttons = btn;
    g_mouse_present = 1;
    if (len >= 4) {
        int wh = (int)(int8_t)r[3];
        if (wh != 0) {
            g_mouse_wheel += wh;
            if (g_mouse_wheel > 60) g_mouse_wheel = 60;
            if (g_mouse_wheel < -60) g_mouse_wheel = -60;
        }
    }
    g_mouse_x += dx;
    g_mouse_y += dy;
    mouse_clamp_pos();
}

static const char keymap_normal[128] = {
    0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0,'\\',
    'z','x','c','v','b','n','m',',','.','/', 0,'*', 0,' ', 0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
static const char keymap_shift[128] = {
    0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0,
    'A','S','D','F','G','H','J','K','L',':','"','~', 0,'|',
    'Z','X','C','V','B','N','M','<','>','?', 0,'*', 0,' ', 0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};



/* Russian keyboard layout (ЙЦУКЕН), CP866 codes (PS/2 scan code set 1). */
static const uint8_t keymap_ru_normal[128] = {
    0x00, 0x1B, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x30, 0x2D, 0x3D, 0x08, 0x09,
    0xA9, 0xE6, 0xE3, 0xAA, 0xA5, 0xAD, 0xA3, 0xE8, 0xE9, 0xA7, 0xE5, 0xEA, 0x0A, 0x00, 0xE4, 0xEB,
    0xA2, 0xA0, 0xAF, 0xE0, 0xAE, 0xAB, 0xA4, 0xA6, 0xED, 0xF1, 0x00, 0x5C, 0xEF, 0xE7, 0xE1, 0xAC,
    0xA8, 0xE2, 0xEC, 0xA1, 0xEE, 0x2E, 0x00, 0x2A, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t keymap_ru_shift[128] = {
    0x00, 0x1B, 0x21, 0x40, 0x23, 0x24, 0x25, 0x5E, 0x26, 0x2A, 0x28, 0x29, 0x5F, 0x2B, 0x08, 0x09,
    0x89, 0x96, 0x93, 0x8A, 0x85, 0x8D, 0x83, 0x98, 0x99, 0x87, 0x95, 0x9A, 0x0A, 0x00, 0x94, 0x9B,
    0x82, 0x80, 0x8F, 0x90, 0x8E, 0x8B, 0x84, 0x86, 0x9D, 0xF0, 0x00, 0x7C, 0x9F, 0x97, 0x91, 0x8C,
    0x88, 0x92, 0x9C, 0x81, 0x9E, 0x2C, 0x00, 0x2A, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static int mouse_wait_write(void) {
    uint32_t t = 100000;
    while (t--) { if ((inb(0x64) & 2) == 0) return 1; }
    return 0;
}
static int mouse_wait_read(void) {
    uint32_t t = 100000;
    while (t--) { if ((inb(0x64) & 1) != 0) return 1; }
    return 0;
}
static int mouse_read_data(uint8_t *out) {
    if (!mouse_wait_read()) return 0;
    *out = inb(0x60);
    return 1;
}
static int mouse_write_cmd(uint8_t cmd) {
    if (!mouse_wait_write()) return 0;
    outb(0x64, 0xD4);
    if (!mouse_wait_write()) return 0;
    outb(0x60, cmd);
    return 1;
}
static int mouse_write_cmd_ack(uint8_t cmd) {
    uint8_t ack = 0;
    if (!mouse_write_cmd(cmd)) return 0;
    if (!mouse_read_data(&ack)) return 0;
    return (ack == 0xFA);
}

static void mouse_flush_output(void) {
    uint32_t guard = 1024;
    while (guard--) {
        uint8_t st = inb(0x64);
        if (st == 0xFF || (st & 0x01) == 0) break;
        (void)inb(0x60);
    }
}

/* Called once with interrupts still disabled. */
void mouse_init(void) {
    uint8_t status;

    g_mouse_present = 0;
    g_mouse_x = g_fb_w / 2;
    g_mouse_y = g_fb_h / 2;
    g_mouse_buttons = 0;
    g_mouse_wheel = 0;
    g_mouse_wheel_mode = 0;
    g_mouse_cycle = 0;
    g_mouse_drop_bytes = 0;

    /* GUI entry: drop stale i8042 bytes and buffered mouse packets. */
    mouse_drain_i8042();
    mouse_flush_output();
    {
        uint8_t dummy;
        while (mouse_ring_pop(&dummy)) {}
    }

    if (mouse_wait_write()) outb(0x64, 0xA8); /* enable aux port */
    if (mouse_wait_write()) outb(0x64, 0x20); /* read command byte */
    if (mouse_read_data(&status)) {
        status |= 0x02;           /* IRQ12 on aux data */
        status &= (uint8_t)~0x20; /* aux clock enabled */
        if (mouse_wait_write()) outb(0x64, 0x60);
        if (mouse_wait_write()) outb(0x60, status);
    }

    /* Safe sequence: defaults -> IntelliMouse wheel probe -> 200Hz -> enable */
    (void)mouse_write_cmd_ack(0xF6); /* set defaults */
    g_mouse_wheel_mode = 0;
    if (!g_mouse_force_legacy && mouse_write_cmd_ack(0xF3)) { /* magic sample-rate sequence: 200,100,80 */
        if (mouse_write_cmd_ack(200) && mouse_write_cmd_ack(0xF3) &&
            mouse_write_cmd_ack(100) && mouse_write_cmd_ack(0xF3) &&
            mouse_write_cmd_ack(80)) {
            uint8_t id = 0;
            if (mouse_write_cmd(0xF2) && mouse_read_data(&id) && id == 3)
                g_mouse_wheel_mode = 1;
        }
    }
    if (mouse_write_cmd_ack(0xF3)) { /* set sample rate */
        (void)mouse_write_cmd_ack(200); /* 200 Hz for smoother cursor */
    }
    (void)mouse_write_cmd_ack(0xF4); /* enable reporting LAST */

    /* Final drain: drop stale ACK/data bytes before IRQ1/IRQ12 start using the buffer */
    mouse_drain_i8042();
    mouse_flush_output();
    {
        uint8_t dummy;
        while (mouse_ring_pop(&dummy)) {}
    }
    g_mouse_cycle = 0;
    g_mouse_present = 1;
}

static void mouse_handle_byte(uint8_t b) {
    int pkt_len = g_mouse_wheel_mode ? 4 : 3;
    if (!g_mouse_present) { g_mouse_cycle = 0; g_mouse_drop_bytes = 0; return; }
    if (g_mouse_drop_bytes > 0) { g_mouse_drop_bytes--; return; }
    /* First byte of a PS/2 (3-byte) or IntelliMouse (4-byte) packet must
     * have bit 3 set and bits 6..7 clear. Invalid sync bytes are discarded;
     * overflow packets are skipped completely to keep packet alignment. */
    if (g_mouse_cycle <= 0 || g_mouse_cycle >= pkt_len) {
        g_mouse_cycle = 0;
        if ((b & 0x08) == 0) return;
        if ((b & 0xC0) != 0) {
            g_mouse_drop_bytes = pkt_len - 1;
            return;
        }
    }
    g_mouse_packet[g_mouse_cycle++] = b;
    if (g_mouse_cycle < pkt_len) return;
    g_mouse_cycle = 0;
    /* Packet byte 0 button bits: bit0=LMB (0x01), bit1=RMB (0x02),
     * bit2=MMB (0x04). Pass all three to the GUI unchanged. */
    g_mouse_buttons = g_mouse_packet[0] & 0x07;
    if (g_mouse_wheel_mode) {
        int w = g_mouse_packet[3] & 0x0F;
        if (w >= 8) w -= 16;
        g_mouse_wheel += w;
        if (g_mouse_wheel > 60) g_mouse_wheel = 60;
        if (g_mouse_wheel < -60) g_mouse_wheel = -60;
    }
    {
        int dx = (int)g_mouse_packet[1] - ((g_mouse_packet[0] << 4) & 0x100);
        int dy = (int)g_mouse_packet[2] - ((g_mouse_packet[0] << 3) & 0x100);
        g_mouse_x += dx;
        g_mouse_y -= dy;
        mouse_clamp_pos();
    }
}

/* IRQ1/IRQ12 drain: consume every available i8042 byte without waits.
 * AUX bytes are assembled into mouse packets and applied to g_mouse_x/y and
 * g_mouse_buttons directly in interrupt context; keyboard bytes still go to
 * the keyboard ring used by input_poll(). */
void ps2_input_irq_drain(void) {
    int guard = 64;
    while (guard-- > 0) {
        uint8_t st = inb(0x64);
        uint8_t data;
        if (st == 0xFF || (st & 0x01) == 0) break;
        data = inb(0x60);
        if (st & 0x20) {
            if (!g_usb_mouse_active) mouse_handle_byte(data);
        } else {
            kbd_ring_push(data);
        }
    }
}

static void keyboard_handle_byte(uint8_t sc) {
    if (sc == 0xE0) { kbd_e0 = 1; return; }
    if (kbd_e0) {
        kbd_e0 = 0;
        if (sc == 0x38) { kbd_alt = 1; kbd_update_layout_combo(); return; }
        if (sc == 0xB8) { kbd_alt = 0; kbd_update_layout_combo(); return; }
        if (sc == 0x1D) { kbd_ctrl = 1; return; }
        if (sc == 0x9D) { kbd_ctrl = 0; return; }
        if (sc & 0x80) return;
        if (sc == 0x48) { emit_key(KEY_UP, 0); return; }
        if (sc == 0x50) { emit_key(KEY_DOWN, 0); return; }
        if (sc == 0x4B) { emit_key(KEY_LEFT, 0); return; }
        if (sc == 0x4D) { emit_key(KEY_RIGHT, 0); return; }
        if (sc == 0x47) { emit_key(KEY_HOME, 0); return; }
        if (sc == 0x4F) { emit_key(KEY_END, 0); return; }
        if (sc == 0x49) { emit_key(KEY_PGUP, 0); return; }
        if (sc == 0x51) { emit_key(KEY_PGDN, 0); return; }
        if (sc == 0x53) { emit_key(KEY_DELETE, 0); return; }
        if (sc == 0x1C) { emit_key(KEY_ENTER, '\n'); return; }
        if (sc == 0x35) { emit_key(KEY_CHAR, '/'); return; }
        return;
    }
    if (sc & 0x80) {
        uint8_t r = sc & 0x7F;
        if (r == 0x2A || r == 0x36) { kbd_shift = 0; kbd_update_layout_combo(); }
        if (r == 0x1D) kbd_ctrl = 0;
        if (r == 0x38) { kbd_alt = 0; kbd_update_layout_combo(); }
        return;
    }
    if (sc == 0x2A || sc == 0x36) { kbd_shift = 1; kbd_update_layout_combo(); return; }
    if (sc == 0x38) { kbd_alt = 1; kbd_update_layout_combo(); return; }
    if (sc == 0x1D) { kbd_ctrl = 1; return; }
    if (sc == 0x3A) { kbd_caps = !kbd_caps; return; }
    if (sc == 0x01) { emit_key(KEY_ESC, 0); return; }
    if (sc == 0x1C) { emit_key(KEY_ENTER, '\n'); return; }
    if (sc == 0x0E) { emit_key(KEY_BACKSPACE, '\b'); return; }
    if (sc == 0x0F) { emit_key(KEY_TAB, '\t'); return; }
    if (sc == 0x02) { emit_key(kbd_shift ? KEY_CHAR : KEY_1, kbd_shift ? '!' : '1'); return; }
    if (sc == 0x03) { emit_key(kbd_shift ? KEY_CHAR : KEY_2, kbd_shift ? '@' : '2'); return; }
    if (sc == 0x04) { emit_key(kbd_shift ? KEY_CHAR : KEY_3, kbd_shift ? '#' : '3'); return; }

    {
        uint8_t ch = 0;
        if (sc < 128) {
            if (kbd_ctrl) {
                char en = keymap_normal[sc];
                if (en >= 'A' && en <= 'Z') en = (char)(en - 'A' + 'a');
                if (en == 'l') { emit_key(KEY_CTRL_L, 0); return; }
                if (en == 'c') { emit_key(KEY_CTRL_C, 0); return; }
                if (en == 'u') { emit_key(KEY_CTRL_U, 0); return; }
                return;
            }
            if (g_kbd_layout) {
                ch = kbd_shift ? keymap_ru_shift[sc] : keymap_ru_normal[sc];
                if (ru_is_letter(ch)) {
                    uint8_t lc = ru_to_lower(ch);
                    ch = (kbd_shift ^ kbd_caps) ? ru_to_upper(lc) : lc;
                }
            } else {
                char c = kbd_shift ? keymap_shift[sc] : keymap_normal[sc];
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
                    char lc = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
                    c = (kbd_shift ^ kbd_caps) ? (char)(lc - 'a' + 'A') : lc;
                }
                ch = (uint8_t)c;
            }
        }
        if (ch) emit_key(KEY_CHAR, (char)ch);
    }
}

/* Process all bytes delivered by the IRQ handlers. */
void input_poll(void) {
    uint8_t b;
    /* Poll USB HID first (UHCI schedules are software-driven). */
    drivers_poll();
    net_poll();
    while (kbd_ring_pop(&b)) {
        if (!g_usb_kbd_active) keyboard_handle_byte(b);
    }
    while (mouse_ring_pop(&b)) {
        if (!g_usb_mouse_active) mouse_handle_byte(b);
    }
}

void kbd_flush(void) {
    uint8_t b;
    while (kbd_ring_pop(&b)) { }
    while (mouse_ring_pop(&b)) { }
    keyq_reset();
    g_last_key = KEY_NONE;
    g_last_char = 0;
    g_mouse_wheel = 0;
    kbd_e0 = 0;
}
