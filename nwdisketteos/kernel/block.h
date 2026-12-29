#ifndef NW_BLOCK_H
#define NW_BLOCK_H

#include <stdint.h>

#define BLK_FDD0 0
#define BLK_HDD0 1
#define BLK_DEV_COUNT 2

#define BLK_SECTOR_SIZE 512

typedef struct {
    const char *name;
    uint8_t     present;
    uint8_t     writable;
    uint8_t     type; /* 0=fdd,1=hdd */
    uint32_t    sector_count;
} block_dev_t;

void block_init(void);
const block_dev_t *block_get(int dev);
int block_read(int dev, uint32_t lba, uint8_t *buf, int count);
int block_write(int dev, uint32_t lba, const uint8_t *buf, int count);
int block_is_ready(int dev);

#endif
