/*
 * NWdisketteOS - legacy ATA sector API compatibility layer.
 *
 * The ATA PIO driver itself lives in kernel/drivers.c; this file maps the
 * older drive-numbered callers onto the primary-master LBA28 implementation.
 */

#include "ata.h"
#include "drivers.h"

int ata_read_sectors(uint8_t drive, uint32_t lba, uint8_t *buf, uint32_t count)
{
    uint32_t done = 0;
    /* Legacy numbering: 1 = primary master (0 is also accepted). */
    if (drive != 0 && drive != 1) return 0;
    if (count > 0x7FFFFFFFu) return 0;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > 255u) chunk = 255u;
        if (ata_read_lba(lba + done, (uint8_t)chunk, buf + done * 512u) != 0) return 0;
        done += chunk;
    }
    return (int)count;
}

int ata_write_sectors(uint8_t drive, uint32_t lba, const uint8_t *buf, uint32_t count)
{
    uint32_t done = 0;
    if (drive != 0 && drive != 1) return 0;
    if (count > 0x7FFFFFFFu) return 0;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > 255u) chunk = 255u;
        if (ata_write_lba(lba + done, (uint8_t)chunk, buf + done * 512u) != 0) return 0;
        done += chunk;
    }
    return (int)count;
}

uint8_t ata_wait_ready(uint8_t port, int timeout_ms)
{
    (void)port;
    (void)timeout_ms;
    return 1;
}

void ata_select_controller(int ctrl)
{
    (void)ctrl;
}
