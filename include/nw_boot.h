#ifndef NW_BOOT_H
#define NW_BOOT_H

#include <stdint.h>

extern int g_safe_mode;

void draw_console_menu(int selected);
void screen_bad_sectors(void);
void screen_sector_map(void);
void screen_recovery(void);
void screen_file_recovery(void);
void screen_install_hdd(void);
void boot_step1_scan(void);
void boot_step2_logs(void);
void post_screen_show(int safe_mode);
void preboot_scan_screen(void);
void boot_post_screen(void);
void boot_nwdisketteos(void);

void flush_logical_rect(int x, int y, int w, int h);
void draw_bios_topbar(const char *title);
void draw_bios_bottombar(const char *left, const char *right);
uint32_t crc32_simple(const uint8_t *p, uint32_t len);
uint32_t kernel_crc32(void);
void wait_key_simple(void);

#endif
