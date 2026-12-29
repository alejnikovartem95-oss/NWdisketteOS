#ifndef NW_ATA_H
#define NW_ATA_H

#include <stdint.h>

/* ATA controller I/O ports */
#define ATA_PRIMARY_DATA    0x1F0
#define ATA_PRIMARY_ERROR   0x1F1
#define ATA_PRIMARY_SECTOR  0x1F2
#define ATA_PRIMARY_LBA_LO  0x1F3
#define ATA_PRIMARY_LBA_MID 0x1F4
#define ATA_PRIMARY_LBA_HI  0x1F5
#define ATA_PRIMARY_DRIVE   0x1F6
#define ATA_PRIMARY_STATUS  0x1F7
#define ATA_PRIMARY_CMD     0x1F7
#define ATA_PRIMARY_CTRL    0x3F6

#define ATA_SECONDARY_DATA    0x170
#define ATA_SECONDARY_ERROR   0x171
#define ATA_SECONDARY_SECTOR  0x172
#define ATA_SECONDARY_LBA_LO  0x173
#define ATA_SECONDARY_LBA_MID 0x174
#define ATA_SECONDARY_LBA_HI  0x175
#define ATA_SECONDARY_DRIVE   0x176
#define ATA_SECONDARY_STATUS  0x177
#define ATA_SECONDARY_CMD     0x177

/* ATA status register bit definitions */
#define ATA_SR_ERR    0x01
#define ATA_SR_DRQ    0x08
#define ATA_SR_DF     0x20
#define ATA_SR_DRDY   0x40
#define ATA_SR_BSY    0x80

/* ATA commands */
#define ATA_CMD_IDENTIFY      0xEC
#define ATA_CMD_READ_SECTORS  0x20
#define ATA_CMD_WRITE_SECTORS 0x30
#define ATA_CMD_CHECK_POWER   0xE5
#define ATA_CMD_RESET         0x08
#define ATA_CMD_FLUSH_CACHE   0xE7

/* ATA PIO driver (primary master) */
extern int g_ata_present;
extern uint32_t g_ata_sectors;
extern char g_ata_model[41];

int ata_init(void);
uint32_t ata_get_sector_count(void);
int ata_identify(uint8_t drive, uint16_t *model, uint32_t *capacity_sectors);
int ata_read_lba(uint32_t lba, uint8_t count, void *buf);
int ata_write_lba(uint32_t lba, uint8_t count, const void *buf);

/* Legacy sector API (kept for compatibility) */
uint8_t ata_wait_ready(uint8_t port, int timeout_ms);
int ata_read_sectors(uint8_t drive, uint32_t lba, uint8_t *buf, uint32_t count);
int ata_write_sectors(uint8_t drive, uint32_t lba, const uint8_t *buf, uint32_t count);
void ata_select_controller(int ctrl);

#endif /* NW_ATA_H */
