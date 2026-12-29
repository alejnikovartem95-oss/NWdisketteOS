#ifndef BOOT_MENU_H
#define BOOT_MENU_H

#include <stdint.h>

/* Disk geometry */
#define FLY_BYTE 0x1C
#define MAP_START_LBA 33

/* Recovery state */
extern int g_safe_mode;
extern uint32_t g_last_error;

/* Boot menu screen functions */
void draw_console_menu(int selected);
void screen_bad_sectors(void);
void screen_sector_map(void);
void screen_recovery(void);
void screen_file_recovery(void);
void screen_install_hdd(void);

/* Boot progression */
void boot_step1_scan(void);
void boot_step2_logs(void);
void boot_nwdisketteos(void);

/* Disk scanning */
void boot_disk_scan(void);
uint8_t boot_drive_status(void);

/* CRC check */
uint32_t boot_crc32(const uint8_t *p, uint32_t len);
uint32_t boot_kernel_crc32(void);

/* Utility */
void flush_logical_rect(int x, int y, int w, int h);
void draw_bios_topbar(const char *title);
void draw_bios_bottombar(const char *left, const char *right);
void wait_key_simple(void);

#endif /* BOOT_MENU_H */