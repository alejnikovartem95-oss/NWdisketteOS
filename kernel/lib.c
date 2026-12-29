#include <stdint.h>
#include <stddef.h>
#include "nw_lib.h"
#include "nw_io.h"
#include "nw_irq.h"

/* -------------------------------------------------------------------------- */
/* Basic helpers                                                              */
/* -------------------------------------------------------------------------- */

void *memset(void *dst, int c, size_t n) { uint8_t *p = (uint8_t *)dst; while (n--) *p++ = (uint8_t)c; return dst; }
void *memcpy(void *dst, const void *src, size_t n) { uint8_t *d = (uint8_t *)dst; const uint8_t *s = (const uint8_t *)src; while (n--) *d++ = *s++; return dst; }

int k_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
int k_streq(const char *a, const char *b) { while (*a && *b) { if (*a != *b) return 0; a++; b++; } return *a == *b; }
int k_strbeg(const char *s, const char *prefix) {
    while (*prefix) { if (*s++ != *prefix++) return 0; }
    return 1;
}
void k_strcpy(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; }
void k_strncpy(char *d, const char *s, int n) { int i = 0; for (; i < n - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }
void k_strncat(char *d, const char *s, int n) { int i = 0; while (i < n - 1 && d[i]) i++; int j = 0; for (; j < n - 1 - i && s[j]; j++) d[i + j] = s[j]; d[i + j] = 0; }
void k_append(char *d, const char *s) { while (*d) d++; while (*s) *d++ = *s++; *d = 0; }
void k_append_ch(char *d, char c) { while (*d) d++; *d++ = c; *d = 0; }

void k_utoa(uint32_t v, char *out) {
    char tmp[12]; int i = 0, j = 0;
    if (v == 0) { out[0] = '0'; out[1] = 0; return; }
    while (v && i < 11) { tmp[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i > 0) out[j++] = tmp[--i];
    out[j] = 0;
}
void k_itoa(int v, char *out) {
    if (v < 0) { out[0] = '-'; k_utoa((uint32_t)(-v), out + 1); }
    else k_utoa((uint32_t)v, out);
}
void k_append_uint(char *d, uint32_t v) { char t[12]; k_utoa(v, t); k_append(d, t); }
void k_append_int(char *d, int v) { char t[12]; k_itoa(v, t); k_append(d, t); }
int point_in_rect(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

/* Power off the VM (ACPI S5 on QEMU/Bochs/VirtualBox). Never returns on success. */
void system_poweroff(void) {
    __asm__ __volatile__("cli");
    outw(0x604, 0x2000);   /* QEMU PIIX4 PM1a_CNT: SLP_EN | SLP_TYP=0 */
    outw(0xB004, 0x2000);  /* Bochs / old QEMU */
    outw(0x4004, 0x3400);  /* VirtualBox */
    for (;;) __asm__ __volatile__("cli; hlt");
}

int parse_uint_str(const char **ps) {
    const char *s = *ps;
    int v = 0, n = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') {
        if (n < 5) v = v * 10 + (*s - '0');
        n++; s++;
    }
    if (n == 0) return -1;
    *ps = s;
    return v;
}
int parse_resolution(const char *s, int *w, int *h) {
    int a, b;
    a = parse_uint_str(&s);
    if (a < 0) return 0;
    while (*s == ' ') s++;
    if (*s != 'x' && *s != 'X') return 0;
    s++;
    b = parse_uint_str(&s);
    if (b < 0) return 0;
    while (*s == ' ') s++;
    if (*s) return 0;
    *w = a; *h = b;
    return 1;
}

void fmt_uptime(char *out) {
    uint32_t sec = g_ticks / 1000u;
    uint32_t h = sec / 3600u, m = (sec / 60u) % 60u, s = sec % 60u;
    out[0] = 0;
    if (h) { k_append_uint(out, h); k_append(out, "h "); }
    if (h || m) { k_append_uint(out, m); k_append(out, "m "); }
    k_append_uint(out, s); k_append(out, "s");
}

uint32_t kernel_size_bytes(void) {
    extern uint8_t __kernel_start[], __kernel_end[];
    return (uint32_t)(__kernel_end - __kernel_start);
}

const char *const WDAY_NAMES[7] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
const char *const MONTH_NAMES[12] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};

int k_strcmp(const char *a, const char *b) {
    int i = 0;
    while (a[i] && b[i] && a[i] == b[i]) i++;
    return a[i] - b[i];
}

int k_strchr_idx(const char *s, int c) {
    int i = 0;
    while (s[i]) {
        if (s[i] == (char)c) return i;
        i++;
    }
    return -1;
}

int k_strncmp(const char *s1, const char *s2, int n) {
    int i = 0;
    while (i < n && s1[i] && s2[i] && s1[i] == s2[i]) i++;
    if (i < n) return s1[i] - s2[i];
    return 0;
}

void k_strchr_fill(char *d, const char *s, int c) {
    int i = 0;
    while (s[i] && s[i] != (char)c) {
        d[i] = s[i];
        i++;
    }
    d[i] = 0;
}
