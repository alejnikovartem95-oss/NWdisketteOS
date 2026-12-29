#ifndef NW_LIB_H
#define NW_LIB_H

#include <stddef.h>
#include <stdint.h>

void *memset(void *dst, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);

int k_strlen(const char *s);
int k_streq(const char *a, const char *b);
int k_strbeg(const char *s, const char *prefix);
void k_strcpy(char *d, const char *s);
void k_strncpy(char *d, const char *s, int n);
void k_append(char *d, const char *s);
void k_append_ch(char *d, char c);
void k_utoa(uint32_t v, char *out);
void k_itoa(int v, char *out);
void k_append_uint(char *d, uint32_t v);
void k_append_int(char *d, int v);
int k_strcmp(const char *a, const char *b);
int k_strchr_idx(const char *s, int c);
int k_strncmp(const char *s1, const char *s2, int n);
void k_strchr(char *d, const char *s, int c); /* fill until c found */
void k_strncat(char *d, const char *s, int n); /* append n chars from s to d */
int point_in_rect(int px, int py, int x, int y, int w, int h);

void fmt_uptime(char *out);
uint32_t kernel_size_bytes(void);
int parse_uint_str(const char **ps);
int parse_resolution(const char *s, int *w, int *h);
void system_poweroff(void);

extern const char *const WDAY_NAMES[7];
extern const char *const MONTH_NAMES[12];

#endif
