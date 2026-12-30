#include <stdint.h>
#include "nw_irq.h"
#include "nw_input.h"
#include "nw_io.h"
#include "nw_lib.h"
#include "task.h"
#include "nw_bsod.h"
#include "nw_elf.h"

/* -------------------------------------------------------------------------- */
/* Interrupt controller, PIT timebase, CMOS RTC                               */
/* -------------------------------------------------------------------------- */

#define IRQ_BASE 0x20
#define PIT_HZ 1193182u
#define PIT_DIV 1193u /* ~1000.15 Hz */

struct idt_entry { uint16_t off_lo, sel; uint8_t zero, flags; uint16_t off_hi; } __attribute__((packed));
struct idt_ptr { uint16_t limit; uint32_t base; } __attribute__((packed));

static struct idt_entry g_idt[256];
volatile uint32_t g_ticks = 0;

__asm__(
".text\n"
".global isr_default\n"
"isr_default:\n"
"  cli\n"
"  hlt\n"
"  jmp isr_default\n"
".macro IRQ_STUB n\n"
".global irq\\n\\()_stub\n"
"irq\\n\\()_stub:\n"
"  pusha\n"
"  pushl %esp\n"
"  pushl $\\n\n"
"  call irq_dispatch\n"
"  addl $8, %esp\n"
"  movl %eax, %esp\n"
"  popa\n"
"  iret\n"
".endm\n"
"IRQ_STUB 0\n"  "IRQ_STUB 1\n"  "IRQ_STUB 2\n"  "IRQ_STUB 3\n"
"IRQ_STUB 4\n"  "IRQ_STUB 5\n"  "IRQ_STUB 6\n"  "IRQ_STUB 7\n"
"IRQ_STUB 8\n"  "IRQ_STUB 9\n"  "IRQ_STUB 10\n" "IRQ_STUB 11\n"
"IRQ_STUB 12\n" "IRQ_STUB 13\n" "IRQ_STUB 14\n" "IRQ_STUB 15\n"
);

extern void isr_default(void);
#define DECL_IRQ(n) extern void irq##n##_stub(void);
DECL_IRQ(0) DECL_IRQ(1) DECL_IRQ(2) DECL_IRQ(3)
DECL_IRQ(4) DECL_IRQ(5) DECL_IRQ(6) DECL_IRQ(7)
DECL_IRQ(8) DECL_IRQ(9) DECL_IRQ(10) DECL_IRQ(11)
DECL_IRQ(12) DECL_IRQ(13) DECL_IRQ(14) DECL_IRQ(15)

typedef struct {
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
    uint32_t vec, err;
    uint32_t eip, cs, eflags;
} isr_frame_t;
void isr_exception_handler(isr_frame_t *f);

__asm__(
".text\n"
".macro EXC_N n\n"
".global isr_exc\\n\n"
"isr_exc\\n:\n"
"  cli\n"
"  pushl $0\n"
"  pushl $\\n\n"
"  pusha\n"
"  push %esp\n"
"  call isr_exception_handler\n"
"  add $4,%esp\n"
"  popa\n"
"  add $8,%esp\n"
"  iret\n"
".endm\n"
".macro EXC_E n\n"
".global isr_exc\\n\n"
"isr_exc\\n:\n"
"  cli\n"
"  pushl $\\n\n"
"  pusha\n"
"  push %esp\n"
"  call isr_exception_handler\n"
"  add $4,%esp\n"
"  popa\n"
"  add $8,%esp\n"
"  iret\n"
".endm\n"
"EXC_N 0\nEXC_N 1\nEXC_N 2\nEXC_N 3\nEXC_N 4\nEXC_N 5\nEXC_N 6\nEXC_N 7\n"
"EXC_E 8\nEXC_N 9\nEXC_E 10\nEXC_E 11\nEXC_E 12\nEXC_E 13\nEXC_E 14\nEXC_N 15\n"
"EXC_N 16\nEXC_E 17\nEXC_N 18\nEXC_N 19\nEXC_N 20\nEXC_E 21\nEXC_N 22\nEXC_N 23\n"
"EXC_N 24\nEXC_N 25\nEXC_N 26\nEXC_N 27\nEXC_N 28\nEXC_N 29\nEXC_E 30\nEXC_N 31\n"
);
#define DECL_EXC(n) extern void isr_exc##n(void);
DECL_EXC(0) DECL_EXC(1) DECL_EXC(2) DECL_EXC(3) DECL_EXC(4) DECL_EXC(5) DECL_EXC(6) DECL_EXC(7)
DECL_EXC(8) DECL_EXC(9) DECL_EXC(10) DECL_EXC(11) DECL_EXC(12) DECL_EXC(13) DECL_EXC(14) DECL_EXC(15)
DECL_EXC(16) DECL_EXC(17) DECL_EXC(18) DECL_EXC(19) DECL_EXC(20) DECL_EXC(21) DECL_EXC(22) DECL_EXC(23)
DECL_EXC(24) DECL_EXC(25) DECL_EXC(26) DECL_EXC(27) DECL_EXC(28) DECL_EXC(29) DECL_EXC(30) DECL_EXC(31)
static void (*const EXC_HANDLERS[32])(void) = {
    isr_exc0,isr_exc1,isr_exc2,isr_exc3,isr_exc4,isr_exc5,isr_exc6,isr_exc7,
    isr_exc8,isr_exc9,isr_exc10,isr_exc11,isr_exc12,isr_exc13,isr_exc14,isr_exc15,
    isr_exc16,isr_exc17,isr_exc18,isr_exc19,isr_exc20,isr_exc21,isr_exc22,isr_exc23,
    isr_exc24,isr_exc25,isr_exc26,isr_exc27,isr_exc28,isr_exc29,isr_exc30,isr_exc31
};

static void (*const IRQ_HANDLERS[16])(void) = {
    irq0_stub, irq1_stub, irq2_stub, irq3_stub, irq4_stub, irq5_stub, irq6_stub, irq7_stub,
    irq8_stub, irq9_stub, irq10_stub, irq11_stub, irq12_stub, irq13_stub, irq14_stub, irq15_stub
};

/* Single-producer / single-consumer byte rings filled from IRQ context. */
#define KBD_RING 128
static volatile uint8_t kbd_head = 0, kbd_tail = 0;
static volatile uint8_t kbd_buf[KBD_RING];
#define MOUSE_RING 128
static volatile uint8_t mouse_head = 0, mouse_tail = 0;
static volatile uint8_t mouse_buf[MOUSE_RING];

void kbd_ring_push(uint8_t b) {
    uint8_t nh = (uint8_t)((kbd_head + 1) & (KBD_RING - 1));
    if (nh != kbd_tail) { kbd_buf[kbd_head] = b; kbd_head = nh; }
}
int kbd_ring_pop(uint8_t *b) {
    if (kbd_tail == kbd_head) return 0;
    *b = kbd_buf[kbd_tail]; kbd_tail = (uint8_t)((kbd_tail + 1) & (KBD_RING - 1));
    return 1;
}
void mouse_ring_push(uint8_t b) {
    uint8_t nh = (uint8_t)((mouse_head + 1) & (MOUSE_RING - 1));
    if (nh != mouse_tail) { mouse_buf[mouse_head] = b; mouse_head = nh; }
}
int mouse_ring_pop(uint8_t *b) {
    if (mouse_tail == mouse_head) return 0;
    *b = mouse_buf[mouse_tail]; mouse_tail = (uint8_t)((mouse_tail + 1) & (MOUSE_RING - 1));
    return 1;
}

void isr_exception_handler(isr_frame_t *f) {
    bsod_regs_t r;
    uint32_t cr2 = 0;
    __asm__ __volatile__("movl %%cr2, %0" : "=r"(cr2));
    r.vector = f->vec;
    r.err = f->err;
    r.eip = f->eip;
    r.cs = f->cs;
    r.eflags = f->eflags;
    r.eax = f->eax;
    r.ebx = f->ebx;
    r.ecx = f->ecx;
    r.edx = f->edx;
    r.esi = f->esi;
    r.edi = f->edi;
    r.ebp = f->ebp;
    r.esp = f->esp_dummy;
    r.cr2 = cr2;
    if ((f->cs & 3u) == 3u && elf32_user_active())
        elf32_handle_fault(f->vec, f->err, f->eip, cr2);
    bsod_exception(f->vec, f->err, &r);
}

/* Called from the assembly stubs with interrupts disabled. */
uint32_t irq_dispatch(uint32_t irq, uint32_t current_esp) {
    if (irq == 0) {
        g_ticks++;
        outb(0x20, 0x20);
        return task_schedule(current_esp);
    } else if (irq == 1 || irq == 12) {
        /* Bounded drain shared by IRQ1/IRQ12. Always consume OBF and demux by
         * AUX bit 0x20: mouse bytes never enter the keyboard scancode path.
         * The 16-byte guard prevents a stuck/flooding i8042 from hanging IRQ. */
        int guard = 16;
        while (guard-- > 0) {
            uint8_t st = inb(0x64);
            uint8_t data;
            if (st == 0xFF || !(st & 0x01)) break;
            data = inb(0x60);
            if (st & 0x20) mouse_ring_push(data);
            else kbd_ring_push(data);
        }
        if (irq == 12) outb(0xA0, 0x20);
        outb(0x20, 0x20);
    } else if (irq == 2) {
        outb(0x20, 0x20);
    } else {
        if (irq >= 8) outb(0xA0, 0x20);
        outb(0x20, 0x20);
    }
    return current_esp;
}

static void idt_set_gate(int vec, void (*fn)(void)) {
    uint32_t off = (uint32_t)(uintptr_t)fn;
    g_idt[vec].off_lo = (uint16_t)(off & 0xFFFF);
    g_idt[vec].sel = 0x08;
    g_idt[vec].zero = 0;
    g_idt[vec].flags = 0x8E; /* present, ring 0, 32-bit interrupt gate */
    g_idt[vec].off_hi = (uint16_t)(off >> 16);
}

static void idt_set_gate_user(int vec, void (*fn)(void)) {
    uint32_t off = (uint32_t)(uintptr_t)fn;
    g_idt[vec].off_lo = (uint16_t)(off & 0xFFFF);
    g_idt[vec].sel = 0x08;
    g_idt[vec].zero = 0;
    g_idt[vec].flags = 0xEE; /* present, ring 3, 32-bit interrupt gate */
    g_idt[vec].off_hi = (uint16_t)(off >> 16);
}

/* int 0x80 syscall: eax=nr, ebx=arg1. Returns value in eax. */
typedef struct {
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
} syscall_regs_t;

uint32_t syscall_dispatch(syscall_regs_t *r) {
    switch (r->eax) {
        case 0: /* sys_exit */
            if (elf32_user_active()) elf32_user_exit(r->ebx);
            task_exit();
            return 0;
        case 1: /* sys_yield */ /* cooperative: real switch happens on next IRQ0; mark via yield flag not needed */ return 0;
        case 2: /* sys_getpid */ return (uint32_t)task_getpid();
        case 3: /* sys_write(ebx=buf, ecx=len) */ return elf32_user_write((const char *)(uintptr_t)r->ebx, r->ecx);
        default: return (uint32_t)-1;
    }
}

__asm__(
".text\n"
".global isr_sys80\n"
"isr_sys80:\n"
"  pusha\n"
"  push %esp\n"
"  call syscall_dispatch\n"
"  add $4, %esp\n"
"  movl %eax, 28(%esp)\n" /* overwrite saved EAX */
"  popa\n"
"  iret\n"
);
extern void isr_sys80(void);

void irq_install(void) {
    int i;
    struct idt_ptr idtr;
    for (i = 0; i < 256; i++) idt_set_gate(i, isr_default);
    for (i = 0; i < 32; i++) idt_set_gate(i, EXC_HANDLERS[i]);
    for (i = 0; i < 16; i++) idt_set_gate(IRQ_BASE + i, IRQ_HANDLERS[i]);
    idt_set_gate_user(0x80, isr_sys80);
    idtr.limit = (uint16_t)(sizeof(g_idt) - 1);
    idtr.base = (uint32_t)(uintptr_t)g_idt;
    __asm__ __volatile__("lidt %0" : : "m"(idtr));

    /* 8259A remap: IRQ0..7 -> 0x20..0x27, IRQ8..15 -> 0x28..0x2F */
    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();
    outb(0xA1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();
    outb(0x21, 0xFF); outb(0xA1, 0xFF);

    /* PIT channel 0: mode 3, ~1000 Hz millisecond timebase */
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(PIT_DIV & 0xFF));
    outb(0x40, (uint8_t)((PIT_DIV >> 8) & 0xFF));
    g_ticks = 0;

    /* unmask IRQ0 (timer), IRQ1 (keyboard), IRQ2 (cascade), IRQ12 (mouse) */
    outb(0x21, (uint8_t)~(0x01 | 0x02 | 0x04 | 0x40)); /* IRQ0,1,2,6 */
    outb(0xA1, (uint8_t)~(0x10));
}

uint32_t ms_now(void) { return g_ticks; }
void sleep_ms(uint32_t ms){
    uint32_t start = g_ticks;
    while((uint32_t)(g_ticks - start) < ms) { __asm__ __volatile__("hlt"); }
}

/* --- CMOS RTC ------------------------------------------------------------- */
static uint8_t cmos_read(uint8_t reg) { outb(0x70, reg); return inb(0x71); }
static int bcd2bin(int v) { return (v & 0x0F) + ((v >> 4) * 10); }

void rtc_read(int *hh, int *mm, int *ss, int *day, int *mon, int *year, int *wday) {
    uint8_t sec, min, hr, dy, mo, yr, wd, regb;
    do {
        while (cmos_read(0x0A) & 0x80) { }
        sec = cmos_read(0x00); min = cmos_read(0x02); hr = cmos_read(0x04);
        dy = cmos_read(0x07); mo = cmos_read(0x08); yr = cmos_read(0x09); wd = cmos_read(0x06);
    } while (sec != cmos_read(0x00));
    regb = cmos_read(0x0B);
    if ((regb & 0x04) == 0) {
        int pm = hr & 0x80;
        hr = (uint8_t)(bcd2bin(hr & 0x7F) | pm);
        sec = (uint8_t)bcd2bin(sec); min = (uint8_t)bcd2bin(min);
        dy = (uint8_t)bcd2bin(dy); mo = (uint8_t)bcd2bin(mo);
        yr = (uint8_t)bcd2bin(yr); wd = (uint8_t)bcd2bin(wd);
    }
    if ((regb & 0x02) == 0) {
        int pm = (hr & 0x80) != 0;
        int h = hr & 0x7F;
        if (h == 12) h = 0;
        if (pm) h += 12;
        hr = (uint8_t)h;
    }
    if (hr > 23) hr = 0;
    *hh = hr; *mm = min; *ss = sec; *day = dy; *mon = mo; *year = 2000 + yr;
    *wday = (wd >= 1 && wd <= 7) ? wd : 1;
}

#define STR_CLOCK_LEN 8
char g_clock_str[9] = "00:00:00";
static uint32_t g_clock_poll_ms = 0;

/* Returns 1 when the displayed HH:MM:SS changed. */
int clock_update(int force) {
    uint32_t now = ms_now();
    char buf[9];
    int h, m, s, d, mo, y, w, i, changed = 0;
    if (!force && (uint32_t)(now - g_clock_poll_ms) < 200) return 0;
    g_clock_poll_ms = now;
    rtc_read(&h, &m, &s, &d, &mo, &y, &w);
    buf[0] = (char)('0' + h / 10); buf[1] = (char)('0' + h % 10); buf[2] = ':';
    buf[3] = (char)('0' + m / 10); buf[4] = (char)('0' + m % 10); buf[5] = ':';
    buf[6] = (char)('0' + s / 10); buf[7] = (char)('0' + s % 10); buf[8] = 0;
    for (i = 0; i < 8; i++) if (buf[i] != g_clock_str[i]) { changed = 1; break; }
    if (changed) k_strcpy(g_clock_str, buf);
    return changed;
}

void input_poll(void);

/* Wait ms milliseconds, keeping input alive (IRQ driven sleep). */
void wait_ms(uint32_t ms) {
    uint32_t start = g_ticks;
    while ((uint32_t)(g_ticks - start) < ms) {
        input_poll();
        cpu_idle();
    }
}

/* Simulate floppy (1.44MB) I/O speed: ~45 KB/s effective average. */
void floppy_io_delay(uint32_t bytes, int write) {
    uint32_t ms = (bytes * 1000u) / 45000u;
    uint32_t seek_ms = 80;
    (void)write;
    if (ms < 30) ms = 30;
    ms += seek_ms;
    if (ms > 4000u) ms = 4000u;
    wait_ms(ms);
}
