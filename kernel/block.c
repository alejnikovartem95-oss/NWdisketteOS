#include "block.h"
#include "drivers.h"

static block_dev_t g_devs[BLK_DEV_COUNT];

static int block_ata_read(uint32_t lba, uint8_t *buf, int count)
{
    uint8_t *p = buf;
    int done = 0;

    while (done < count) {
        int chunk = count - done;
        if (chunk > 255) chunk = 255;
        if (ata_read_lba(lba + (uint32_t)done, (uint8_t)chunk, p) != 0) return 0;
        p += chunk * BLK_SECTOR_SIZE;
        done += chunk;
    }
    return 1;
}

static int block_ata_write(uint32_t lba, const uint8_t *buf, int count)
{
    const uint8_t *p = buf;
    int done = 0;

    while (done < count) {
        int chunk = count - done;
        if (chunk > 255) chunk = 255;
        if (ata_write_lba(lba + (uint32_t)done, (uint8_t)chunk, p) != 0) return 0;
        p += chunk * BLK_SECTOR_SIZE;
        done += chunk;
    }
    return 1;
}

void block_init(void)
{
    /* Probe ATA PIO primary master via IDENTIFY DEVICE */
    int hdd_ok = ata_init();

    /* FDD0 – floppy (unchanged) */
    g_devs[BLK_FDD0].name = "FDD0";
    g_devs[BLK_FDD0].present = g_fdc_ok ? 1 : 1;
    g_devs[BLK_FDD0].writable = 1;
    g_devs[BLK_FDD0].type = 0;
    g_devs[BLK_FDD0].sector_count = 2880; /* 1.44 MB */

    /* HDD0 – ATA PIO primary master (28-bit LBA) */
    g_devs[BLK_HDD0].name = "HDD0";
    g_devs[BLK_HDD0].present = hdd_ok ? 1 : 0;
    g_devs[BLK_HDD0].writable = hdd_ok ? 1 : 0;
    g_devs[BLK_HDD0].type = 1;
    g_devs[BLK_HDD0].sector_count = hdd_ok ? ata_get_sector_count() : 0;
}

const block_dev_t *block_get(int dev)
{
    if (dev < 0 || dev >= BLK_DEV_COUNT) return 0;
    return &g_devs[dev];
}

int block_is_ready(int dev)
{
    const block_dev_t *d = block_get(dev);
    if (!d) return 0;
    if (dev == BLK_FDD0) return 1; /* FDC/BIOS path handles readiness */
    return d->present ? 1 : 0;
}

int block_read(int dev, uint32_t lba, uint8_t *buf, int count)
{
    const block_dev_t *d = block_get(dev);
    if (!d || !d->present || !buf || count <= 0) return 0;
    if (dev == BLK_FDD0) {
        if (lba + (uint32_t)count > d->sector_count) return 0;
        return fdc_read_lba(lba, buf, count);
    }
    if (dev == BLK_HDD0) {
        if (lba >= d->sector_count || (uint32_t)count > d->sector_count - lba) return 0;
        return block_ata_read(lba, buf, count);
    }
    return 0;
}

int block_write(int dev, uint32_t lba, const uint8_t *buf, int count)
{
    const block_dev_t *d = block_get(dev);
    if (!d || !d->present || !d->writable || !buf || count <= 0) return 0;
    if (dev == BLK_FDD0) {
        if (lba + (uint32_t)count > d->sector_count) return 0;
        return fdc_write_lba(lba, buf, count);
    }
    if (dev == BLK_HDD0) {
        if (lba >= d->sector_count || (uint32_t)count > d->sector_count - lba) return 0;
        return block_ata_write(lba, buf, count);
    }
    return 0;
}
