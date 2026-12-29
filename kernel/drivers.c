/*
 * NWdisketteOS v1.0 - kernel/drivers.c
 *
 * Driver core for the freestanding 32-bit kernel:
 *   - PCI bus enumeration (legacy 0xCF8/0xCFC config space, bridge walk)
 *   - device/driver binding table (VGA/DISPI, RTL8139, UHCI, Realtek Wi-Fi)
 *   - USB UHCI host controller (frame list + QH/TD schedules, polled)
 *   - USB enumeration: control transfers, device/config descriptors
 *   - USB HID boot keyboard and mouse (interrupt IN endpoints)
 *   - Realtek RTL8139 Ethernet MAC (RX ring, 4 TX descriptors, polled)
 *
 * The network protocol stack (ARP/IPv4/ICMP/UDP/DNS) lives in net.c.
 */

#include <stdint.h>
#include <stddef.h>
#include "drivers.h"

/* Provided by kernel.c */
extern uint32_t nwos_ticks(void);
extern void sleep_ms(uint32_t ms);
extern void nwos_usb_kbd_report(const uint8_t *r, int len);
extern void nwos_usb_mouse_report(const uint8_t *r, int len);
extern void *memcpy(void *dst, const void *src, size_t n);
extern void *memset(void *dst, int c, size_t n);

/* -------------------------------------------------------------------------- */
/* Port I/O and small helpers                                                 */
/* -------------------------------------------------------------------------- */

static inline void d_outb(uint16_t port, uint8_t val) { __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port)); }
static inline uint8_t d_inb(uint16_t port) { uint8_t r; __asm__ __volatile__("inb %1, %0" : "=a"(r) : "Nd"(port)); return r; }
static inline void d_outw(uint16_t port, uint16_t val) { __asm__ __volatile__("outw %0, %1" : : "a"(val), "Nd"(port)); }
static inline uint16_t d_inw(uint16_t port) { uint16_t r; __asm__ __volatile__("inw %1, %0" : "=a"(r) : "Nd"(port)); return r; }
static inline void d_outl(uint16_t port, uint32_t val) { __asm__ __volatile__("outl %0, %1" : : "a"(val), "Nd"(port)); }
static inline uint32_t d_inl(uint16_t port) { uint32_t r; __asm__ __volatile__("inl %1, %0" : "=a"(r) : "Nd"(port)); return r; }
static inline void d_insw(uint16_t port, void *buf, uint32_t words)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t n = words;
    __asm__ __volatile__("cld; rep insw" : "+D"(p), "+c"(n) : "d"(port) : "memory");
}
static inline void d_outsw(uint16_t port, const void *buf, uint32_t words)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t n = words;
    __asm__ __volatile__("cld; rep outsw" : "+S"(p), "+c"(n) : "d"(port) : "memory");
}

static inline void barrier(void) { __asm__ __volatile__("" ::: "memory"); }
static inline uint32_t ptr_phys(const void *p) { return (uint32_t)(uintptr_t)p; }

static void drv_delay_ms(uint32_t ms) {
    uint32_t t0 = nwos_ticks();
    uint32_t spins = 0;
    while ((uint32_t)(nwos_ticks() - t0) < ms) {
        __asm__ __volatile__("pause");
        if (++spins > ms * 20000u) break; /* safety if PIT ticks don't advance */
    }
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* -------------------------------------------------------------------------- */
/* Global device tables                                                       */
/* -------------------------------------------------------------------------- */

pci_dev_t g_pci[PCI_MAX_DEV];
int g_pci_count = 0;
usb_dev_t g_usb[USB_MAX_DEV];
int g_usb_count = 0;

int g_usb_uhci_ok = 0;
int g_usb_kbd_active = 0;
int g_usb_mouse_active = 0;

int g_nic_ok = 0;
const char *g_nic_name = "none";
uint8_t g_nic_mac[6];
uint32_t g_net_rx_frames = 0, g_net_tx_frames = 0, g_net_rx_bytes = 0, g_net_tx_bytes = 0, g_net_rx_errors = 0;

/* -------------------------------------------------------------------------- */
/* ATA PIO (28-bit LBA, primary master at 0x1F0)                              */
/* -------------------------------------------------------------------------- */

#define ATA_PIO_DATA     0x1F0
#define ATA_PIO_ERROR    0x1F1
#define ATA_PIO_COUNT    0x1F2
#define ATA_PIO_LBA_LO   0x1F3
#define ATA_PIO_LBA_MID  0x1F4
#define ATA_PIO_LBA_HI   0x1F5
#define ATA_PIO_DRIVE    0x1F6
#define ATA_PIO_STATUS   0x1F7
#define ATA_PIO_CMD      0x1F7
#define ATA_PIO_CTRL     0x3F6  /* alternate status / device control */

#define ATA_PIO_SR_ERR   0x01
#define ATA_PIO_SR_DRQ   0x08
#define ATA_PIO_SR_DF    0x20
#define ATA_PIO_SR_DRDY  0x40
#define ATA_PIO_SR_BSY   0x80

#define ATA_PIO_CMD_READ     0x20
#define ATA_PIO_CMD_WRITE    0x30
#define ATA_PIO_CMD_IDENTIFY 0xEC
#define ATA_PIO_CMD_FLUSH    0xE7

#define ATA_PIO_MAX_LBA28    0x0FFFFFFFu

int g_ata_present = 0;
uint32_t g_ata_sectors = 0;
char g_ata_model[41];

static void ata_pio_delay400(void)
{
    /* Reading the alternate status register four times costs ~400 ns on PATA. */
    (void)d_inb(ATA_PIO_CTRL);
    (void)d_inb(ATA_PIO_CTRL);
    (void)d_inb(ATA_PIO_CTRL);
    (void)d_inb(ATA_PIO_CTRL);
}

static void ata_pio_reset(void)
{
    /* Assert controller software reset (SRST=1), keep IRQs disabled (nIEN=1). */
    d_outb(ATA_PIO_CTRL, 0x06);
    ata_pio_delay400();
    drv_delay_ms(2);
    /* Release reset, keep polled mode. */
    d_outb(ATA_PIO_CTRL, 0x02);
    ata_pio_delay400();
    drv_delay_ms(2);
}

static int ata_pio_wait_not_busy(uint32_t timeout_ms)
{
    uint32_t t0 = nwos_ticks();
    uint32_t spins = 0;
    uint32_t limit = timeout_ms * 20000u + 1000u;

    for (;;) {
        uint8_t st = d_inb(ATA_PIO_STATUS);
        if (st == 0xFF) return -1; /* floating bus: no controller/drive */
        if (!(st & ATA_PIO_SR_BSY)) return (int)st;
        if ((uint32_t)(nwos_ticks() - t0) >= timeout_ms) return -1;
        if (++spins >= limit) return -1;
        __asm__ __volatile__("pause");
    }
}

static int ata_pio_wait_drq(uint32_t timeout_ms)
{
    uint32_t t0 = nwos_ticks();
    uint32_t spins = 0;
    uint32_t limit = timeout_ms * 20000u + 1000u;

    for (;;) {
        uint8_t st = d_inb(ATA_PIO_STATUS);
        if (st == 0xFF) return 0;
        if (st & (ATA_PIO_SR_ERR | ATA_PIO_SR_DF)) return 0;
        if (!(st & ATA_PIO_SR_BSY) && (st & ATA_PIO_SR_DRQ)) return 1;
        if ((uint32_t)(nwos_ticks() - t0) >= timeout_ms) return 0;
        if (++spins >= limit) return 0;
        __asm__ __volatile__("pause");
    }
}

static int ata_pio_finish(uint32_t timeout_ms)
{
    uint32_t t0 = nwos_ticks();
    uint32_t spins = 0;
    uint32_t limit = timeout_ms * 20000u + 1000u;

    for (;;) {
        uint8_t st = d_inb(ATA_PIO_STATUS);
        if (st == 0xFF) return 0;
        if (st & (ATA_PIO_SR_ERR | ATA_PIO_SR_DF)) return 0;
        if (!(st & (ATA_PIO_SR_BSY | ATA_PIO_SR_DRQ))) return 1;
        if ((uint32_t)(nwos_ticks() - t0) >= timeout_ms) return 0;
        if (++spins >= limit) return 0;
        __asm__ __volatile__("pause");
    }
}

static void ata_pio_parse_model(const uint16_t *id)
{
    int i, n = 0;

    for (i = 27; i <= 46 && n < 40; i++) {
        g_ata_model[n++] = (char)((id[i] >> 8) & 0xFF);
        g_ata_model[n++] = (char)(id[i] & 0xFF);
    }
    g_ata_model[n] = 0;
    while (n > 0 && (g_ata_model[n - 1] == ' ' || g_ata_model[n - 1] == 0)) {
        g_ata_model[--n] = 0;
    }
}

static int ata_pio_identify_primary(uint16_t *id_out)
{
    uint16_t id[256];
    uint8_t st;
    int i;

    /* Reset the controller, disable IDE interrupts (polled PIO), select master. */
    ata_pio_reset();
    d_outb(ATA_PIO_DRIVE, 0xA0); /* master, CHS/LBA bits defined by command */
    ata_pio_delay400();

    st = d_inb(ATA_PIO_STATUS);
    if (st == 0x00 || st == 0xFF) return 0; /* no drive on primary master */
    if (ata_pio_wait_not_busy(1000) < 0) return 0;

    /* IDENTIFY DEVICE (0xEC): taskfile LBA/count registers must be zero. */
    d_outb(ATA_PIO_COUNT, 0);
    d_outb(ATA_PIO_LBA_LO, 0);
    d_outb(ATA_PIO_LBA_MID, 0);
    d_outb(ATA_PIO_LBA_HI, 0);
    d_outb(ATA_PIO_CMD, ATA_PIO_CMD_IDENTIFY);
    ata_pio_delay400();

    st = d_inb(ATA_PIO_STATUS);
    if (st == 0x00) return 0; /* command aborted / no drive */
    if (!ata_pio_wait_drq(3000)) return 0;

    /* Non-zero LBA mid/high signature means ATAPI/SATA, not plain ATA. */
    if (d_inb(ATA_PIO_LBA_MID) != 0 || d_inb(ATA_PIO_LBA_HI) != 0) return 0;

    for (i = 0; i < 256; i++) id[i] = d_inw(ATA_PIO_DATA);
    ata_pio_delay400();
    if (!ata_pio_finish(1000)) return 0;

    if (id_out) {
        for (i = 0; i < 256; i++) id_out[i] = id[i];
    }
    ata_pio_parse_model(id);
    return 1;
}

int ata_identify(uint8_t drive, uint16_t *model, uint32_t *capacity_sectors)
{
    uint16_t id[256];
    uint32_t sectors;
    int i;

    if (capacity_sectors) *capacity_sectors = 0;
    /* Only the primary master is wired up. Accept 0 (ATA API) and 1 (legacy). */
    if (drive != 0 && drive != 1) return 0;
    if (!ata_pio_identify_primary(id)) return 0;

    /* LBA28 capacity is reported in words 60 (low) and 61 (high). */
    sectors = (uint32_t)id[60] | ((uint32_t)id[61] << 16);
    if (sectors > ATA_PIO_MAX_LBA28) sectors = ATA_PIO_MAX_LBA28;
    if (capacity_sectors) *capacity_sectors = sectors;
    if (model) {
        for (i = 0; i < 256; i++) model[i] = id[i];
    }
    return 1;
}

int ata_init(void)
{
    uint32_t sectors = 0;

    g_ata_present = 0;
    g_ata_sectors = 0;
    g_ata_model[0] = 0;

    if (ata_identify(0, 0, &sectors) && sectors > 0) {
        g_ata_present = 1;
        g_ata_sectors = sectors;
        return 1;
    }
    g_ata_model[0] = 0;
    return 0;
}

uint32_t ata_get_sector_count(void)
{
    return g_ata_sectors;
}

static int ata_pio_select_lba(uint32_t lba, uint8_t count, uint8_t cmd)
{
    if (lba > ATA_PIO_MAX_LBA28 || count == 0) return 0;
    if (ata_pio_wait_not_busy(1000) < 0) return 0;

    d_outb(ATA_PIO_DRIVE, (uint8_t)(0xE0u | ((lba >> 24) & 0x0Fu)));
    ata_pio_delay400();
    d_outb(ATA_PIO_COUNT, count);
    d_outb(ATA_PIO_LBA_LO, (uint8_t)(lba & 0xFFu));
    d_outb(ATA_PIO_LBA_MID, (uint8_t)((lba >> 8) & 0xFFu));
    d_outb(ATA_PIO_LBA_HI, (uint8_t)((lba >> 16) & 0xFFu));
    d_outb(ATA_PIO_CMD, cmd);
    ata_pio_delay400();
    return 1;
}

int ata_read_lba(uint32_t lba, uint8_t count, void *buf)
{
    uint8_t *dst = (uint8_t *)buf;
    int s;

    if (!g_ata_present || !buf || count == 0) return -1;
    if (lba > ATA_PIO_MAX_LBA28) return -1;
    if (lba >= g_ata_sectors || (uint32_t)count > g_ata_sectors - lba) return -1;

    if (!ata_pio_select_lba(lba, count, ATA_PIO_CMD_READ)) return -1;
    for (s = 0; s < (int)count; s++) {
        if (!ata_pio_wait_drq(3000)) return -1;
        d_insw(ATA_PIO_DATA, dst, 256);
        dst += ATA_PIO_SECTOR_SIZE;
    }
    ata_pio_delay400();
    if (!ata_pio_finish(3000)) return -1;
    return 0;
}

int ata_write_lba(uint32_t lba, uint8_t count, const void *buf)
{
    const uint8_t *src = (const uint8_t *)buf;
    int s;

    if (!g_ata_present || !buf || count == 0) return -1;
    if (lba > ATA_PIO_MAX_LBA28) return -1;
    if (lba >= g_ata_sectors || (uint32_t)count > g_ata_sectors - lba) return -1;

    if (!ata_pio_select_lba(lba, count, ATA_PIO_CMD_WRITE)) return -1;
    for (s = 0; s < (int)count; s++) {
        if (!ata_pio_wait_drq(3000)) return -1;
        d_outsw(ATA_PIO_DATA, src, 256);
        src += ATA_PIO_SECTOR_SIZE;
        ata_pio_delay400();
    }
    if (!ata_pio_finish(5000)) return -1;

    /* Flush the drive write cache so data is committed. */
    if (ata_pio_wait_not_busy(1000) < 0) return -1;
    d_outb(ATA_PIO_CMD, ATA_PIO_CMD_FLUSH);
    ata_pio_delay400();
    if (!ata_pio_finish(5000)) return -1;
    return 0;
}

/* -------------------------------------------------------------------------- */
/* PCI configuration space                                                    */
/* -------------------------------------------------------------------------- */

static uint32_t pci_cfg_addr(int bus, int slot, int func, int off) {
    return 0x80000000u | ((uint32_t)(bus & 0xFF) << 16) | ((uint32_t)(slot & 0x1F) << 11) |
           ((uint32_t)(func & 7) << 8) | (uint32_t)(off & 0xFC);
}
static uint32_t pci_read32(int bus, int slot, int func, int off) {
    d_outl(0xCF8, pci_cfg_addr(bus, slot, func, off));
    return d_inl(0xCFC);
}
static void pci_write32(int bus, int slot, int func, int off, uint32_t val) {
    d_outl(0xCF8, pci_cfg_addr(bus, slot, func, off));
    d_outl(0xCFC, val);
}
static uint16_t pci_read16(int bus, int slot, int func, int off) {
    uint32_t v = pci_read32(bus, slot, func, off & ~3);
    return (uint16_t)(v >> ((off & 2) * 8));
}
static uint8_t pci_read8(int bus, int slot, int func, int off) {
    uint32_t v = pci_read32(bus, slot, func, off & ~3);
    return (uint8_t)(v >> ((off & 3) * 8));
}
static void pci_write16(int bus, int slot, int func, int off, uint16_t val) {
    int sh = (off & 2) * 8;
    uint32_t v = pci_read32(bus, slot, func, off & ~3);
    v = (v & ~(0xFFFFu << sh)) | ((uint32_t)val << sh);
    pci_write32(bus, slot, func, off & ~3, v);
}

/* Human readable vendor name for lspci / Device Manager. */
static const char *pci_vendor_name(uint16_t v) {
    switch (v) {
        case 0x8086: return "Intel";
        case 0x10EC: return "Realtek";
        case 0x1234: return "QEMU/Bochs";
        case 0x1AF4: return "Red Hat";
        case 0x1B36: return "Red Hat";
        case 0x1022: return "AMD";
        case 0x10DE: return "NVIDIA";
        case 0x1002: return "AMD/ATI";
        case 0x14E4: return "Broadcom";
        case 0x168C: return "Qualcomm Atheros";
        case 0x104C: return "TI";
        case 0x1C5C: return "SK hynix";
        default: return "Unknown";
    }
}
const char *pci_vendor_str(uint16_t v) { return pci_vendor_name(v); }

static const char *realtek_pci_wifi(uint16_t dev) {
    switch (dev) {
        case 0xC821: return "Realtek RTL8821CE 802.11ac Wi-Fi";
        case 0xB822: return "Realtek RTL8822BE 802.11ac Wi-Fi";
        case 0xC822: return "Realtek RTL8822CE 802.11ac Wi-Fi";
        case 0x8852: return "Realtek RTL8852AE Wi-Fi 6";
        case 0xB723: return "Realtek RTL8723BE Wi-Fi";
        case 0xB821: return "Realtek RTL8821AE Wi-Fi";
        case 0x8179: return "Realtek RTL8188EE Wi-Fi";
        default: return 0;
    }
}

static void pci_bind_device(pci_dev_t *d) {
    d->label = "Generic PCI device";
    d->driver = "none";

    /* --- specific IDs first --- */
    if (d->vendor == 0x1234 && d->device == 0x1111) {
        d->label = "QEMU/Bochs stdvga (DISPI)"; d->driver = "bochs-dispi"; return;
    }
    if (d->vendor == 0x8086) {
        if (d->device == 0x1237) { d->label = "Intel 440FX host bridge"; d->driver = "bios"; return; }
        if (d->device == 0x7000) { d->label = "Intel PIIX3 ISA bridge"; d->driver = "bios"; return; }
        if (d->device == 0x7010) { d->label = "Intel PIIX3 IDE/ATA controller"; d->driver = "none (BIOS disk only)"; return; }
        if (d->device == 0x7111) { d->label = "Intel PIIX4 IDE/ATA controller"; d->driver = "none (BIOS disk only)"; return; }
        if (d->device == 0x7113) { d->label = "Intel PIIX4 ACPI bridge"; d->driver = "bios"; return; }
        if (d->device == 0x7020) { d->label = "Intel PIIX3 USB UHCI controller"; d->driver = "uhci"; return; }
        if (d->device == 0x7112) { d->label = "Intel PIIX4 USB UHCI controller"; d->driver = "uhci"; return; }
        if (d->device == 0x24CD) { d->label = "Intel 82801 USB UHCI controller"; d->driver = "uhci"; return; }
        if (d->device == 0x24DD) { d->label = "Intel 82801 USB EHCI controller"; d->driver = "none (EHCI not supported)"; return; }
        if (d->device == 0x100E || d->device == 0x100F || d->device == 0x10D3) { d->label = "Intel 8254x Ethernet"; d->driver = "none"; return; }
        if (d->device == 0x2922) { d->label = "Intel ICH9 SATA AHCI controller"; d->driver = "none"; return; }
    }
    if (d->vendor == 0x10EC) {
        if (d->device == 0x8139) { d->label = "Realtek RTL8139 Ethernet"; d->driver = "rtl8139"; return; }
        if (d->device == 0x8168 || d->device == 0x8169) { d->label = "Realtek RTL8168/8111 Gigabit Ethernet"; d->driver = "none"; return; }
        if (d->device == 0x8125) { d->label = "Realtek RTL8125 2.5GbE Ethernet"; d->driver = "none"; return; }
        {
            const char *w = realtek_pci_wifi(d->device);
            if (w) { d->label = w; d->driver = "none (needs rtw88 fw + 802.11)"; return; }
        }
    }
    if (d->vendor == 0x1AF4 && d->device == 0x1000) { d->label = "Virtio network"; d->driver = "none"; return; }

    /* --- class based fallbacks --- */
    if (d->class_code == 0x03) {
        d->driver = "vesa-vbe";
        if (d->vendor == 0x8086) d->label = "Intel GPU (VGA, VESA/VBE only)";
        else if (d->vendor == 0x10DE) d->label = "NVIDIA GPU (VGA, VESA/VBE only)";
        else if (d->vendor == 0x1002) d->label = "AMD/ATI GPU (VGA, VESA/VBE only)";
        else if (d->vendor == 0x1234) d->label = "QEMU VGA adapter (VESA/VBE)";
        else d->label = "VGA compatible display controller (VESA/VBE)";
        return;
    }
    if (d->class_code == 0x0C && d->subclass == 0x03) {
        if (d->prog_if == 0x00) { d->label = "USB UHCI controller"; d->driver = "uhci"; }
        else if (d->prog_if == 0x10) { d->label = "USB OHCI controller"; d->driver = "none (OHCI not supported)"; }
        else if (d->prog_if == 0x20) { d->label = "USB EHCI controller"; d->driver = "none (EHCI not supported)"; }
        else if (d->prog_if == 0x30) { d->label = "USB xHCI controller"; d->driver = "none (xHCI not supported)"; }
        else { d->label = "USB controller"; d->driver = "none"; }
        return;
    }
    if (d->class_code == 0x02) {
        if (d->subclass == 0x80) { d->label = "Wireless network controller"; d->driver = "none (no Wi-Fi driver)"; }
        else if (d->subclass == 0x00) { d->label = "Ethernet controller"; d->driver = "none"; }
        else { d->label = "Network controller"; d->driver = "none"; }
        return;
    }
    if (d->class_code == 0x06) {
        if (d->subclass == 0x00) { d->label = "PCI host bridge"; d->driver = "bios"; return; }
        if (d->subclass == 0x01) { d->label = "ISA bridge"; d->driver = "bios"; return; }
        if (d->subclass == 0x04) { d->label = "PCI-to-PCI bridge"; d->driver = "bios"; return; }
        if (d->subclass == 0x80) { d->label = "Other bridge device"; d->driver = "bios"; return; }
        d->label = "Bridge device"; d->driver = "bios"; return;
    }
    if (d->class_code == 0x01) {
        if (d->subclass == 0x01) { d->label = "IDE/ATA storage controller"; d->driver = "none (BIOS/PIO)"; return; }
        if (d->subclass == 0x02) { d->label = "Floppy disk controller"; d->driver = "fdc"; return; }
        if (d->subclass == 0x05) { d->label = "ATA controller (single DMA)"; d->driver = "none"; return; }
        if (d->subclass == 0x06) {
            if (d->prog_if == 0x01) d->label = "SATA AHCI controller";
            else d->label = "SATA controller";
            d->driver = "none";
            return;
        }
        if (d->subclass == 0x08) { d->label = "NVMe storage controller"; d->driver = "none"; return; }
        d->label = "Mass storage controller"; d->driver = "none"; return;
    }
    if (d->class_code == 0x04) {
        if (d->subclass == 0x01) { d->label = "Multimedia audio controller (AC'97)"; d->driver = "none"; return; }
        if (d->subclass == 0x03) { d->label = "HD Audio controller"; d->driver = "none"; return; }
        d->label = "Multimedia controller"; d->driver = "none"; return;
    }
    if (d->class_code == 0x07) {
        if (d->subclass == 0x00) { d->label = "Serial controller (16550)"; d->driver = "none"; return; }
        d->label = "Communication controller"; d->driver = "none"; return;
    }
    if (d->class_code == 0x0D) { d->label = "Wireless controller"; d->driver = "none (no Wi-Fi driver)"; return; }
    if (d->class_code == 0x08) { d->label = "System peripheral"; d->driver = "bios"; return; }
    if (d->class_code == 0x05) { d->label = "Memory controller"; d->driver = "bios"; return; }
}

static uint8_t pci_bus_seen[256];

static void pci_scan_bus(int bus, int depth) {
    int slot, func;
    int bridges[8], nbridge = 0;
    if (depth > 5 || pci_bus_seen[bus & 0xFF]) return;
    pci_bus_seen[bus & 0xFF] = 1;

    for (slot = 0; slot < 32; slot++) {
        uint32_t id = pci_read32(bus, slot, 0, 0x00);
        uint16_t vendor = (uint16_t)(id & 0xFFFF);
        int maxfunc = 1;
        if (vendor == 0xFFFF) continue;
        if (pci_read8(bus, slot, 0, 0x0E) & 0x80) maxfunc = 8;
        for (func = 0; func < maxfunc; func++) {
            pci_dev_t tmp;
            uint32_t cl, hdr;
            int i;
            if (func > 0) {
                id = pci_read32(bus, slot, func, 0x00);
                vendor = (uint16_t)(id & 0xFFFF);
                if (vendor == 0xFFFF) continue;
            }
            memset(&tmp, 0, sizeof(tmp));
            tmp.bus = (uint8_t)bus; tmp.slot = (uint8_t)slot; tmp.func = (uint8_t)func;
            tmp.vendor = vendor; tmp.device = (uint16_t)(id >> 16);
            cl = pci_read32(bus, slot, func, 0x08);
            tmp.rev = (uint8_t)(cl & 0xFF);
            tmp.prog_if = (uint8_t)((cl >> 8) & 0xFF);
            tmp.subclass = (uint8_t)((cl >> 16) & 0xFF);
            tmp.class_code = (uint8_t)((cl >> 24) & 0xFF);
            hdr = pci_read32(bus, slot, func, 0x0C);
            tmp.header_type = (uint8_t)((hdr >> 16) & 0xFF);
            tmp.irq_line = pci_read8(bus, slot, func, 0x3C);
            tmp.irq_pin = pci_read8(bus, slot, func, 0x3D);
            for (i = 0; i < 6; i++) tmp.bar[i] = pci_read32(bus, slot, func, 0x10 + 4 * i);
            pci_bind_device(&tmp);
            if (g_pci_count < PCI_MAX_DEV) g_pci[g_pci_count++] = tmp;

            if (tmp.class_code == 0x06 && tmp.subclass == 0x04 && nbridge < 8) {
                uint8_t sec = pci_read8(bus, slot, func, 0x19);
                if (sec && sec != bus) bridges[nbridge++] = sec;
            }
        }
    }
    for (func = 0; func < nbridge; func++) pci_scan_bus(bridges[func], depth + 1);
}

static void pci_scan(void) {
    memset(pci_bus_seen, 0, sizeof(pci_bus_seen));
    g_pci_count = 0;
    pci_scan_bus(0, 0);
}

/* -------------------------------------------------------------------------- */
/* USB UHCI host controller                                                   */
/* -------------------------------------------------------------------------- */

#define UHCI_CMD_RS       0x0001
#define UHCI_CMD_HCRESET  0x0002
#define UHCI_STS_HCHALTED 0x0020

#define UHCI_PORT_CCS     0x0001
#define UHCI_PORT_CSC     0x0002
#define UHCI_PORT_PE      0x0004
#define UHCI_PORT_PEC     0x0008
#define UHCI_PORT_LSDA    0x0100
#define UHCI_PORT_RESET   0x0200

#define UHCI_TD_ACTIVE    (1u << 23)
#define UHCI_TD_STALL     (1u << 22)
#define UHCI_TD_BABBLE    (1u << 20)
#define UHCI_TD_NAK       (1u << 19)
#define UHCI_TD_TIMEOUT   (1u << 18)
#define UHCI_TD_ERRCNT3   (3u << 27)
#define UHCI_TD_ERRS      (UHCI_TD_STALL | UHCI_TD_BABBLE | UHCI_TD_TIMEOUT)

#define USB_PID_OUT       0xE1
#define USB_PID_IN        0x69
#define USB_PID_SETUP     0x2D

typedef struct __attribute__((packed, aligned(16))) {
    volatile uint32_t link;
    volatile uint32_t ctrl;
    volatile uint32_t token;
    volatile uint32_t buf;
} uhci_td_t;

typedef struct __attribute__((packed, aligned(16))) {
    volatile uint32_t link;
    volatile uint32_t el_link;
} uhci_qh_t;

#define UHCI_QH_COUNT 4
static uhci_qh_t uhci_qh[UHCI_QH_COUNT] __attribute__((aligned(16)));
static uhci_td_t uhci_ctrl_td[3] __attribute__((aligned(16)));
static uhci_td_t uhci_kbd_td __attribute__((aligned(16)));
static uhci_td_t uhci_mouse_td __attribute__((aligned(16)));
static uint32_t uhci_frame_list[1024] __attribute__((aligned(4096)));
static uint32_t uhci_io = 0;
static uint8_t uhci_setup[8] __attribute__((aligned(16)));
static uint8_t uhci_ctrl_buf[512] __attribute__((aligned(16)));
static uint8_t uhci_cfg_buf[512] __attribute__((aligned(16)));
static uint8_t uhci_kbd_buf[8] __attribute__((aligned(16)));
static uint8_t uhci_mouse_buf[8] __attribute__((aligned(16)));

static uint8_t uhci_next_addr = 1;
static int uhci_kbd_addr = 0, uhci_kbd_ep = 0, uhci_kbd_toggle = 0, uhci_kbd_mps = 8;
static int uhci_mouse_addr = 0, uhci_mouse_ep = 0, uhci_mouse_toggle = 0, uhci_mouse_mps = 8;

static uint32_t uhci_token(uint8_t pid, int addr, int ep, int toggle, int maxlen) {
    uint32_t t = (uint32_t)pid | ((uint32_t)(addr & 0x7F) << 8) | ((uint32_t)(ep & 0x0F) << 15) |
                 ((uint32_t)(toggle & 1) << 19);
    int m = maxlen & 0x7FF;
    t |= (uint32_t)((m - 1) & 0x7FF) << 21;
    return t;
}

static void uhci_td_prepare(volatile uhci_td_t *td, uint32_t link, uint32_t token, uint32_t buf) {
    td->link = link;
    td->token = token;
    td->buf = buf;
    barrier();
    td->ctrl = UHCI_TD_ACTIVE | UHCI_TD_ERRCNT3;
    barrier();
}

static int uhci_ctrl(int addr, const uint8_t *setup, int len, int data_in, uint8_t *data) {
    volatile uhci_td_t *t0 = &uhci_ctrl_td[0];
    volatile uhci_td_t *t1 = &uhci_ctrl_td[1];
    volatile uhci_td_t *t2 = &uhci_ctrl_td[2];
    volatile uhci_td_t *last = t1;
    uint32_t t0tick;
    int got = 0;
    unsigned i;

    if (!g_usb_uhci_ok) return -1;
    if (len > 512) len = 512;

    uhci_qh[2].el_link = 1;
    barrier();
    for (i = 0; i < 8; i++) uhci_setup[i] = setup[i];
    if (len > 0 && data && !data_in) memcpy(uhci_ctrl_buf, data, (size_t)len);

    if (len > 0) {
        uhci_td_prepare(t0, ptr_phys((const void *)t1),
                        uhci_token(USB_PID_SETUP, addr, 0, 0, 8), ptr_phys(uhci_setup));
        uhci_td_prepare(t1, ptr_phys((const void *)t2),
                        uhci_token(data_in ? USB_PID_IN : USB_PID_OUT, addr, 0, 1, len),
                        ptr_phys(uhci_ctrl_buf));
        uhci_td_prepare(t2, 1, uhci_token(data_in ? USB_PID_OUT : USB_PID_IN, addr, 0, 1, 0), 0);
        last = t2;
    } else {
        uhci_td_prepare(t0, ptr_phys((const void *)t1),
                        uhci_token(USB_PID_SETUP, addr, 0, 0, 8), ptr_phys(uhci_setup));
        uhci_td_prepare(t1, 1, uhci_token(USB_PID_IN, addr, 0, 1, 0), 0);
        last = t1;
    }
    barrier();
    uhci_qh[2].el_link = ptr_phys((const void *)t0);
    barrier();

    t0tick = nwos_ticks();
    while (last->ctrl & UHCI_TD_ACTIVE) {
        if ((uint32_t)(nwos_ticks() - t0tick) > 500u) break;
    }
    uhci_qh[2].el_link = 1;
    barrier();

    if (last->ctrl & UHCI_TD_ACTIVE) return -1;
    if (t0->ctrl & UHCI_TD_ERRS) return -1;
    if (t1->ctrl & UHCI_TD_ERRS) return -1;
    if (len > 0 && (t2->ctrl & UHCI_TD_ERRS)) return -1;
    if (len > 0 && data_in) {
        got = ((int)(t1->ctrl & 0x7FF) + 1) & 0x7FF;
        if (got > len) got = len;
        if (data && got > 0) memcpy(data, uhci_ctrl_buf, (size_t)got);
    }
    return got;
}

static int usb_ctrl_msg(int addr, uint8_t bm, uint8_t req, uint16_t val, uint16_t idx,
                        uint16_t wlen, void *data) {
    uint8_t s[8];
    s[0] = bm; s[1] = req;
    s[2] = (uint8_t)(val & 0xFF); s[3] = (uint8_t)(val >> 8);
    s[4] = (uint8_t)(idx & 0xFF); s[5] = (uint8_t)(idx >> 8);
    s[6] = (uint8_t)(wlen & 0xFF); s[7] = (uint8_t)(wlen >> 8);
    return uhci_ctrl(addr, s, (int)wlen, (bm & 0x80) != 0, (uint8_t *)data);
}

static int usb_get_desc(int addr, uint8_t type, uint8_t index, void *buf, int len) {
    return usb_ctrl_msg(addr, 0x80, 6, (uint16_t)(((uint16_t)type << 8) | index), 0, (uint16_t)len, buf);
}

static void uhci_arm_int_td(volatile uhci_td_t *td, int qh_idx, int addr, int ep, int toggle, int mps) {
    if (mps < 1) mps = 8;
    if (mps > 8) mps = 8; /* boot HID reports are at most 8 bytes in our buffers */
    uhci_qh[qh_idx].el_link = 1;
    barrier();
    td->link = 1;
    td->token = uhci_token(USB_PID_IN, addr, ep, toggle, mps);
    td->buf = ptr_phys(qh_idx == 0 ? (const void *)uhci_kbd_buf : (const void *)uhci_mouse_buf);
    barrier();
    td->ctrl = UHCI_TD_ACTIVE | UHCI_TD_ERRCNT3;
    barrier();
    uhci_qh[qh_idx].el_link = ptr_phys((const void *)td);
    barrier();
}

static const char *realtek_usb_wifi(uint16_t pid) {
    switch (pid) {
        case 0x8179: return "Realtek RTL8188EU 802.11n Wi-Fi";
        case 0x8176: return "Realtek RTL8188CU 802.11n Wi-Fi";
        case 0x8186: return "Realtek RTL8192CU 802.11n Wi-Fi";
        case 0xB811: return "Realtek RTL8811AU 802.11ac Wi-Fi";
        case 0xB812: return "Realtek RTL8812AU 802.11ac Wi-Fi";
        case 0xB82C: return "Realtek RTL8822BU 802.11ac Wi-Fi";
        case 0xC811: return "Realtek RTL8811CU 802.11ac Wi-Fi";
        case 0xC820: return "Realtek RTL8821CU 802.11ac Wi-Fi";
        case 0xC822: return "Realtek RTL8822CU 802.11ac Wi-Fi";
        default: return 0;
    }
}

static void usb_register_device(int port, int addr, const uint8_t *dd, const uint8_t *cfg, int total,
                                int hid_kind) {
    usb_dev_t u;
    int have_if = 0;
    int hid_if = 0;
    uint8_t cur_if_class = 0, cur_if_sub = 0, cur_if_proto = 0, cur_if_num = 0;
    int off = 0;
    int r;

    memset(&u, 0, sizeof(u));
    u.addr = (uint8_t)addr; u.port = (uint8_t)port;
    u.vendor = rd16(dd + 8); u.product = rd16(dd + 10);
    u.dev_class = dd[4]; u.dev_subclass = dd[5]; u.dev_protocol = dd[6];
    u.label = "USB device"; u.driver = "none";

    /* configure first, then parse the active interface info for our table */
    r = usb_ctrl_msg(addr, 0x00, 9, 1, 0, 0, 0);
    u.configured = (r == 0) ? 1 : 0;

    while (off + 2 <= total) {
        int blen = cfg[off], btype = cfg[off + 1];
        if (blen < 2 || off + blen > total) break;
        if (btype == 4 && blen >= 9) {
            cur_if_num = cfg[off + 2];
            cur_if_class = cfg[off + 5]; cur_if_sub = cfg[off + 6]; cur_if_proto = cfg[off + 7];
            if (!have_if) {
                have_if = 1;
                u.interface_num = cur_if_num;
                u.if_class = cur_if_class; u.if_subclass = cur_if_sub; u.if_protocol = cur_if_proto;
            }
        } else if (btype == 5 && blen >= 7) {
            uint8_t ep_addr = cfg[off + 2], ep_attr = cfg[off + 3];
            int ep_mps = rd16(cfg + off + 4);
            if ((ep_attr & 3) == 3) { /* interrupt endpoint */
                if ((ep_addr & 0x80) && !(hid_if & 1) && cur_if_class == 3 && cur_if_sub == 1 &&
                    (cur_if_proto == 1 || cur_if_proto == 2)) {
                    u.interface_num = cur_if_num;
                    u.if_class = cur_if_class; u.if_subclass = cur_if_sub; u.if_protocol = cur_if_proto;
                    u.ep_in = (uint8_t)(ep_addr & 0x0F);
                    u.ep_in_mps = (uint16_t)ep_mps;
                    hid_if = 1 | (cur_if_proto == 2 ? 2 : 0);
                } else if ((ep_addr & 0x80) && u.ep_in == 0 && cur_if_class == 3) {
                    u.ep_in = (uint8_t)(ep_addr & 0x0F);
                    u.ep_in_mps = (uint16_t)ep_mps;
                }
            } else if ((ep_attr & 3) == 2) { /* bulk endpoint */
                if (!(ep_addr & 0x80) && u.ep_out == 0) u.ep_out = (uint8_t)(ep_addr & 0x0F);
                if ((ep_addr & 0x80) && u.ep_in == 0) u.ep_in = (uint8_t)(ep_addr & 0x0F);
            }
        }
        off += blen;
    }
    (void)hid_kind;

    if (u.dev_class == 9 || u.if_class == 9) {
        u.kind = USB_KIND_HUB; u.label = "USB hub"; u.driver = "none (hub unsupported)";
    } else if (hid_if & 1) {
        if (hid_if & 2) {
            u.kind = USB_KIND_MOUSE; u.label = "USB HID mouse";
            if (!g_usb_mouse_active && u.configured && u.ep_in) {
                u.driver = "usbhid-mouse";
                uhci_mouse_addr = addr; uhci_mouse_ep = u.ep_in; uhci_mouse_mps = u.ep_in_mps; uhci_mouse_toggle = 0;
                /* boot protocol: buttons, dx, dy (3 bytes) */
                usb_ctrl_msg(addr, 0x21, 0x0B, 0, u.interface_num, 0, 0);
                uhci_arm_int_td(&uhci_mouse_td, 1, uhci_mouse_addr, uhci_mouse_ep, 0, uhci_mouse_mps);
                g_usb_mouse_active = 1;
            } else u.driver = "none (HID mouse already bound)";
        } else {
            u.kind = USB_KIND_KBD; u.label = "USB HID keyboard";
            if (!g_usb_kbd_active && u.configured && u.ep_in) {
                u.driver = "usbhid-kbd";
                uhci_kbd_addr = addr; uhci_kbd_ep = u.ep_in; uhci_kbd_mps = u.ep_in_mps; uhci_kbd_toggle = 0;
                /* boot protocol: 8-byte report (modifiers, reserved, 6 keycodes) */
                usb_ctrl_msg(addr, 0x21, 0x0B, 0, u.interface_num, 0, 0);
                uhci_arm_int_td(&uhci_kbd_td, 0, uhci_kbd_addr, uhci_kbd_ep, 0, uhci_kbd_mps);
                g_usb_kbd_active = 1;
            } else u.driver = "none (HID keyboard already bound)";
        }
    } else if (u.vendor == 0x0BDA && u.dev_class == 0xE0) {
        u.kind = USB_KIND_BT; u.label = "Realtek Bluetooth Radio";
        u.driver = "none (no Bluetooth stack)";
    } else if (u.vendor == 0x0BDA) {
        const char *w = realtek_usb_wifi(u.product);
        u.kind = USB_KIND_WIFI;
        u.label = w ? w : "Realtek USB wireless device";
        u.driver = "none (needs rtw88 fw + 802.11)";
    } else if (u.if_class == 3) {
        u.kind = USB_KIND_HID; u.label = "USB HID device"; u.driver = "none";
    } else if (u.if_class == 8 || u.dev_class == 8) {
        u.kind = USB_KIND_MASS_STORAGE; u.label = "USB mass storage device"; u.driver = "none (mass storage stub)";
    } else if (u.if_class == 2 || u.if_class == 0x0A) {
        u.kind = USB_KIND_OTHER; u.label = "USB CDC/communications device"; u.driver = "none";
    } else if (u.if_class == 7) {
        u.kind = USB_KIND_OTHER; u.label = "USB printer"; u.driver = "none";
    } else if (u.if_class == 0xFF || u.dev_class == 0xFF) {
        u.label = "USB vendor-specific device"; u.driver = "none";
    } else if (u.dev_class == 0 && u.if_class == 0 && u.vendor == 0 && u.product == 0) {
        u.label = "Unknown USB device"; u.driver = "none";
    }

    if (g_usb_count < USB_MAX_DEV) g_usb[g_usb_count++] = u;
}

const char *usb_kind_string(uint8_t kind) {
    switch (kind) {
        case USB_KIND_OTHER: return "other";
        case USB_KIND_KBD: return "keyboard";
        case USB_KIND_MOUSE: return "mouse";
        case USB_KIND_WIFI: return "wifi";
        case USB_KIND_BT: return "bluetooth";
        case USB_KIND_HUB: return "hub";
        case USB_KIND_HID: return "hid";
        case USB_KIND_MASS_STORAGE: return "mass storage";
        default: return "unknown";
    }
}

static uint8_t uhci_port_present[6];
static uint32_t uhci_hotplug_tick = 0;

static void uhci_detach_port(int port) {
    int i, w = 0;
    /* Stop active HID polling if the bound device was on this port. */
    for (i = 0; i < g_usb_count; i++) {
        usb_dev_t *u = &g_usb[i];
        if (u->port != (uint8_t)port) continue;
        if (u->kind == USB_KIND_KBD && g_usb_kbd_active) {
            g_usb_kbd_active = 0;
            uhci_kbd_addr = 0; uhci_kbd_ep = 0; uhci_kbd_toggle = 0; uhci_kbd_mps = 8;
            uhci_qh[0].el_link = 1;
            uhci_kbd_td.ctrl = 0; uhci_kbd_td.link = 1;
        }
        if (u->kind == USB_KIND_MOUSE && g_usb_mouse_active) {
            g_usb_mouse_active = 0;
            uhci_mouse_addr = 0; uhci_mouse_ep = 0; uhci_mouse_toggle = 0; uhci_mouse_mps = 8;
            uhci_qh[1].el_link = 1;
            uhci_mouse_td.ctrl = 0; uhci_mouse_td.link = 1;
        }
    }
    /* Remove all USB table entries that belonged to this port. */
    for (i = 0; i < g_usb_count; i++) {
        if (g_usb[i].port == (uint8_t)port) continue;
        if (w != i) g_usb[w] = g_usb[i];
        w++;
    }
    g_usb_count = w;
}

static void uhci_port_reset_enable(int port) {
    uint16_t reg = (uint16_t)(uhci_io + 0x10 + 2 * port);
    uint16_t s = d_inw(reg);
    if (!(s & UHCI_PORT_CCS)) return;
    /* reset: keep CCS, clear change bits, set RESET for 55 ms */
    d_outw(reg, (uint16_t)((s | UHCI_PORT_CSC | UHCI_PORT_PEC) | UHCI_PORT_RESET));
    drv_delay_ms(55);
    s = d_inw(reg);
    d_outw(reg, (uint16_t)((s & ~UHCI_PORT_RESET) | UHCI_PORT_CSC | UHCI_PORT_PEC));
    drv_delay_ms(20);
    s = d_inw(reg);
    /* enable + clear change bits so we can detect future hotplug events */
    d_outw(reg, (uint16_t)((s | UHCI_PORT_PE) | UHCI_PORT_CSC | UHCI_PORT_PEC));
    drv_delay_ms(8);
}

static void uhci_enumerate_port(int port) {
    uint8_t dd[18];
    uint8_t cfg9[9];
    int addr, total, r;
    const char *wifi_name;

    r = usb_ctrl_msg(0, 0x80, 6, 0x0100, 0, 8, dd);
    if (r < 8) return;
    addr = uhci_next_addr & 0x7F;
    if (addr == 0) addr = 1;
    uhci_next_addr = (uint8_t)((addr + 1) & 0x7F);
    if (uhci_next_addr == 0) uhci_next_addr = 1;

    r = usb_ctrl_msg(0, 0x00, 5, (uint16_t)addr, 0, 0, 0); /* SET_ADDRESS */
    if (r < 0) return;
    drv_delay_ms(3);

    r = usb_get_desc(addr, 1, 0, dd, 18);
    if (r < 18) return;
    r = usb_get_desc(addr, 2, 0, cfg9, 9);
    if (r < 9) return;
    total = rd16(cfg9 + 2);
    if (total < 9) return;
    if (total > 512) total = 512;
    r = usb_get_desc(addr, 2, 0, uhci_cfg_buf, total);
    if (r < 9) return;
    if (r < total) total = r;

    /* quick pre-classification for logging in lsusb even when a HID bind fails */
    wifi_name = 0;
    if (rd16(dd + 8) == 0x0BDA) wifi_name = realtek_usb_wifi(rd16(dd + 10));
    (void)wifi_name;

    usb_register_device(port, addr, dd, uhci_cfg_buf, total, 0);
}

static void uhci_probe_port(int port) {
    uint16_t reg = (uint16_t)(uhci_io + 0x10 + 2 * port);
    uint16_t st = d_inw(reg);
    if (st == 0xFFFF || st == 0xFF7F) return; /* unimplemented port */
    if (!(st & UHCI_PORT_CCS)) return;
    uhci_port_reset_enable(port);
    st = d_inw(reg);
    if (!(st & UHCI_PORT_CCS) || !(st & UHCI_PORT_PE)) {
        /* Mark as seen to avoid reset storm; unplug/replug will retrigger. */
        uhci_port_present[port] = (st & UHCI_PORT_CCS) ? 1 : 0;
        return;
    }
    if (st & UHCI_PORT_LSDA) {
        /* Low-speed devices (1.5 Mbps) need low-speed TD handling; not supported yet. */
        if (g_usb_count < USB_MAX_DEV) {
            usb_dev_t *u = &g_usb[g_usb_count++];
            memset(u, 0, sizeof(*u));
            u->port = (uint8_t)port; u->low_speed = 1; u->kind = USB_KIND_OTHER;
            u->label = "Low-speed USB device"; u->driver = "none (low-speed not supported)";
        }
        uhci_port_present[port] = 1;
        return;
    }
    uhci_enumerate_port(port);
    /* Mark present even if enumeration failed to avoid repeated resets. */
    uhci_port_present[port] = 1;
}

static void uhci_hotplug_scan(void) {
    int port;
    uint32_t now = nwos_ticks();
    if (!g_usb_uhci_ok) return;
    /* Poll root-hub port status periodically (~1s) for basic hotplug. */
    if ((uint32_t)(now - uhci_hotplug_tick) < 1000u) return;
    uhci_hotplug_tick = now;

    for (port = 0; port < 6; port++) {
        uint16_t reg = (uint16_t)(uhci_io + 0x10 + 2 * port);
        uint16_t st = d_inw(reg);
        int connected;
        if (st == 0xFFFF || st == 0xFF7F) continue; /* unimplemented */
        connected = (st & UHCI_PORT_CCS) ? 1 : 0;

        /* Clear connect/status-change latches (RW1C) so we notice future transitions. */
        if (st & (UHCI_PORT_CSC | UHCI_PORT_PEC)) {
            uint16_t clr = (uint16_t)((st & ~UHCI_PORT_RESET) | UHCI_PORT_CSC | UHCI_PORT_PEC);
            d_outw(reg, clr);
            st = d_inw(reg);
            connected = (st & UHCI_PORT_CCS) ? 1 : 0;
        }

        if (connected && !uhci_port_present[port]) {
            /* New device attached: reset, enable and enumerate. */
            uhci_detach_port(port); /* defensive */
            uhci_probe_port(port);
        } else if (!connected && uhci_port_present[port]) {
            /* Device disconnected: detach and free slot state. */
            uhci_detach_port(port);
            uhci_port_present[port] = 0;
            /* Clear stale change bits after disconnect. */
            st = d_inw(reg);
            if (st & (UHCI_PORT_CSC | UHCI_PORT_PEC)) {
                d_outw(reg, (uint16_t)((st & ~UHCI_PORT_RESET) | UHCI_PORT_CSC | UHCI_PORT_PEC));
            }
        }
    }
}

static void uhci_init(pci_dev_t *pcidev) {
    uint32_t bar = pcidev->bar[4];
    int port, i;
    uint16_t cmd;

    if (!(bar & 1u)) return; /* UHCI needs an I/O BAR */
    uhci_io = bar & ~3u;
    cmd = pci_read16(pcidev->bus, pcidev->slot, pcidev->func, 0x04);
    pci_write16(pcidev->bus, pcidev->slot, pcidev->func, 0x04, (uint16_t)(cmd | 0x0005u));

    d_outw((uint16_t)(uhci_io + 0x00), 0x0000);
    drv_delay_ms(2);
    d_outw((uint16_t)(uhci_io + 0x00), UHCI_CMD_HCRESET);
    drv_delay_ms(20);
    d_outw((uint16_t)(uhci_io + 0x00), 0x0000);
    d_outw((uint16_t)(uhci_io + 0x02), 0x003F); /* clear status */
    d_outw((uint16_t)(uhci_io + 0x04), 0x0000); /* no interrupts, polled */
    d_outw((uint16_t)(uhci_io + 0x0C), 0x0040); /* SOF timing */

    memset(uhci_frame_list, 0, sizeof(uhci_frame_list));
    for (i = 0; i < 1024; i++) uhci_frame_list[i] = ptr_phys(&uhci_qh[0]) | 2u;
    for (i = 0; i < UHCI_QH_COUNT; i++) {
        uhci_qh[i].link = (i == UHCI_QH_COUNT - 1) ? 1u : (ptr_phys(&uhci_qh[i + 1]) | 2u);
        uhci_qh[i].el_link = 1u;
    }
    for (i = 0; i < 3; i++) {
        uhci_ctrl_td[i].link = 1; uhci_ctrl_td[i].ctrl = 0;
        uhci_ctrl_td[i].token = 0; uhci_ctrl_td[i].buf = 0;
    }
    uhci_kbd_td.link = 1; uhci_kbd_td.ctrl = 0; uhci_kbd_td.token = 0; uhci_kbd_td.buf = 0;
    uhci_mouse_td.link = 1; uhci_mouse_td.ctrl = 0; uhci_mouse_td.token = 0; uhci_mouse_td.buf = 0;
    for (i = 0; i < 6; i++) uhci_port_present[i] = 0;
    uhci_hotplug_tick = 0;
    barrier();

    d_outl((uint16_t)(uhci_io + 0x08), ptr_phys(uhci_frame_list));
    d_outw((uint16_t)(uhci_io + 0x06), 0x0000);
    d_outw((uint16_t)(uhci_io + 0x00), UHCI_CMD_RS);
    drv_delay_ms(10);

    g_usb_uhci_ok = 1;
    g_usb_kbd_active = 0;
    g_usb_mouse_active = 0;
    g_usb_count = 0;

    for (port = 0; port < 6; port++) {
        uint16_t st = d_inw((uint16_t)(uhci_io + 0x10 + 2 * port));
        if (st == 0xFFFF || st == 0xFF7F) continue; /* unimplemented port */
        if (!(st & UHCI_PORT_CCS)) { uhci_port_present[port] = 0; continue; }
        /* Probe resets/enables/enumerates and records port presence. */
        uhci_probe_port(port);
    }
    uhci_hotplug_tick = nwos_ticks();
}

static void uhci_poll_int(volatile uhci_td_t *td, int qh_idx, uint8_t *buf, int bufsz) {
    uint32_t ctrl = td->ctrl;
    int len;
    if (ctrl & UHCI_TD_ACTIVE) return; /* pending (including NAK retries) */
    len = ((int)(ctrl & 0x7FF) + 1) & 0x7FF;
    if (!(ctrl & UHCI_TD_ERRS) && len > 0 && len <= bufsz) {
        if (qh_idx == 0) nwos_usb_kbd_report(buf, len);
        else nwos_usb_mouse_report(buf, len);
        if (qh_idx == 0) uhci_kbd_toggle ^= 1;
        else uhci_mouse_toggle ^= 1;
    }
    /* re-arm for the next report */
    if (qh_idx == 0)
        uhci_arm_int_td(td, 0, uhci_kbd_addr, uhci_kbd_ep, uhci_kbd_toggle, uhci_kbd_mps);
    else
        uhci_arm_int_td(td, 1, uhci_mouse_addr, uhci_mouse_ep, uhci_mouse_toggle, uhci_mouse_mps);
}

/* -------------------------------------------------------------------------- */
/* Realtek RTL8139 Ethernet                                                   */
/* -------------------------------------------------------------------------- */

#define RTL_IDR0        0x00
#define RTL_TSD0        0x10
#define RTL_TSAD0       0x20
#define RTL_RBSTART     0x30
#define RTL_CMD         0x37
#define RTL_CAPR        0x38
#define RTL_CBR         0x3A
#define RTL_IMR         0x3C
#define RTL_ISR         0x3E
#define RTL_TCR         0x40
#define RTL_RCR         0x44
#define RTL_CONFIG1     0x52

#define RTL_RX_RING     8192
#define RTL_RX_ALLOC    (RTL_RX_RING + 2048)

static uint16_t rtl_io = 0;
static int rtl_tx_slot = 0;
static uint16_t rtl_rx_cur = 0;
static uint8_t rtl_rx_buf[RTL_RX_ALLOC] __attribute__((aligned(16)));
static uint8_t rtl_tx_buf[1600] __attribute__((aligned(16)));

static void rtl8139_init(pci_dev_t *pcidev) {
    uint32_t bar = pcidev->bar[0];
    uint16_t cmd;
    int i;

    if (!(bar & 1u)) return;
    rtl_io = (uint16_t)(bar & ~3u);
    cmd = pci_read16(pcidev->bus, pcidev->slot, pcidev->func, 0x04);
    pci_write16(pcidev->bus, pcidev->slot, pcidev->func, 0x04, (uint16_t)(cmd | 0x0005u));

    d_outb((uint16_t)(rtl_io + RTL_CONFIG1), 0x00); /* power on */
    d_outb((uint16_t)(rtl_io + RTL_CMD), 0x10);     /* software reset */
    drv_delay_ms(10);
    d_outb((uint16_t)(rtl_io + RTL_CMD), 0x0C);     /* RX + TX enable */
    d_outw((uint16_t)(rtl_io + RTL_IMR), 0x0000);   /* polled */
    d_outw((uint16_t)(rtl_io + RTL_ISR), 0xFFFF);
    for (i = 0; i < 6; i++) g_nic_mac[i] = d_inb((uint16_t)(rtl_io + RTL_IDR0 + i));
    memset(rtl_rx_buf, 0, sizeof(rtl_rx_buf));
    rtl_rx_cur = 0;
    rtl_tx_slot = 0;
    for (i = 0; i < 4; i++) {
        d_outl((uint16_t)(rtl_io + RTL_TSAD0 + 4 * i), 0);
        d_outl((uint16_t)(rtl_io + RTL_TSD0 + 4 * i), 0x2000); /* host owns */
    }
    d_outl((uint16_t)(rtl_io + RTL_RBSTART), ptr_phys(rtl_rx_buf));
    d_outl((uint16_t)(rtl_io + RTL_TCR), 0x03000700); /* IFG96, max DMA burst */
    d_outl((uint16_t)(rtl_io + RTL_RCR), 0x0000000F); /* AB|AM|APM|AAP, 8K ring */

    g_nic_ok = 1;
    g_nic_name = "Realtek RTL8139";
    g_net_rx_frames = g_net_tx_frames = g_net_rx_bytes = g_net_tx_bytes = g_net_rx_errors = 0;
}

int nic_send(const void *frame, int len) {
    uint32_t status;
    int flen, guard = 5000;
    uint32_t t0;
    if (!g_nic_ok || !frame || len < 14 || len > 1514) return -1;
    flen = len < 60 ? 60 : len;
    memcpy(rtl_tx_buf, frame, (size_t)len);
    if (flen > len) memset(rtl_tx_buf + len, 0, (size_t)(flen - len));

    for (;;) {
        status = d_inl((uint16_t)(rtl_io + RTL_TSD0 + 4 * rtl_tx_slot));
        if (status & 0x2000u) break; /* previous owner released the descriptor */
        if (--guard <= 0) return -1;
    }
    d_outl((uint16_t)(rtl_io + RTL_TSAD0 + 4 * rtl_tx_slot), ptr_phys(rtl_tx_buf));
    d_outl((uint16_t)(rtl_io + RTL_TSD0 + 4 * rtl_tx_slot), (uint32_t)flen);
    t0 = nwos_ticks();
    for (;;) {
        status = d_inl((uint16_t)(rtl_io + RTL_TSD0 + 4 * rtl_tx_slot));
        if (status & 0x2000u) break;
        if ((uint32_t)(nwos_ticks() - t0) > 200u) return -1;
    }
    rtl_tx_slot = (rtl_tx_slot + 1) & 3;
    if (!(status & 0x8000u)) return -1; /* TxStatOK */
    g_net_tx_frames++;
    g_net_tx_bytes += (uint32_t)flen;
    return flen;
}

int nic_recv(uint8_t *out, int maxlen) {
    uint8_t hdrb[4];
    uint32_t hdr;
    uint16_t status, plen;
    int flen;
    if (!g_nic_ok) return 0;
    if (d_inb((uint16_t)(rtl_io + RTL_CMD)) & 0x01u) return 0; /* RxBufEmpty */
    hdrb[0] = rtl_rx_buf[rtl_rx_cur]; hdrb[1] = rtl_rx_buf[(rtl_rx_cur + 1) % RTL_RX_RING];
    hdrb[2] = rtl_rx_buf[(rtl_rx_cur + 2) % RTL_RX_RING]; hdrb[3] = rtl_rx_buf[(rtl_rx_cur + 3) % RTL_RX_RING];
    hdr = rd32(hdrb);
    status = (uint16_t)(hdr & 0xFFFF);
    plen = (uint16_t)(hdr >> 16);
    if (plen < 8 || plen > 1536) {
        g_net_rx_errors++;
        return 0;
    }
    flen = (int)plen - 4; /* strip FCS */
    if (!(status & 0x0001u)) {
        g_net_rx_errors++;
        flen = 0;
    } else if (flen > maxlen) {
        g_net_rx_errors++;
        flen = 0;
    }
    if (flen > 0 && out) {
        int first = RTL_RX_RING - rtl_rx_cur;
        if (first >= flen) {
            memcpy(out, rtl_rx_buf + rtl_rx_cur, (size_t)flen);
        } else {
            memcpy(out, rtl_rx_buf + rtl_rx_cur, (size_t)first);
            memcpy(out + first, rtl_rx_buf, (size_t)(flen - first));
        }
    }
    rtl_rx_cur = (uint16_t)((rtl_rx_cur + 4 + plen + 3) & ~3);
    if (rtl_rx_cur >= RTL_RX_RING) rtl_rx_cur = (uint16_t)(rtl_rx_cur - RTL_RX_RING);
    d_outw((uint16_t)(rtl_io + RTL_CAPR), (uint16_t)(rtl_rx_cur - 16));
    if (flen > 0) {
        g_net_rx_frames++;
        g_net_rx_bytes += (uint32_t)flen;
    }
    return flen;
}

/* -------------------------------------------------------------------------- */
/* PS/2 i8042 safety helpers (drain/ACK)                                      */
/* -------------------------------------------------------------------------- */
static int ps2_wait_outbuf(void) { /* wait until output buffer full (bit0) */
    uint32_t t = 100000;
    while (t--) { if (d_inb(0x64) & 1) return 1; }
    return 0;
}
static int ps2_wait_inbuf(void) { /* wait until input buffer empty (bit1==0) */
    uint32_t t = 100000;
    while (t--) { if ((d_inb(0x64) & 2) == 0) return 1; }
    return 0;
}
static void ps2_flush_output(void) {
    /* Drain all unread bytes from i8042 output buffer so stale mouse/keyboard
     * ACK/data bytes cannot block the Boot Menu or IRQ handlers. */
    uint32_t guard = 256;
    while ((d_inb(0x64) & 1) != 0 && guard--) {
        (void)d_inb(0x60);
        /* small spin */
        __asm__ __volatile__("pause");
    }
}

/* Boot Menu / text-mode keyboard poll helper:
 * if an AUX (mouse, bit 5 set in status) byte is stuck in the i8042 output
 * buffer while IRQ12 is masked, consume and discard it so it cannot block
 * keyboard bytes from being read. */
void ps2_drain_aux(void) {
    uint32_t guard = 64;
    while (guard--) {
        uint8_t st = d_inb(0x64);
        if ((st & 0x01) == 0) break; /* output buffer empty */
        if ((st & 0x20) != 0) {
            /* AUX/mouse byte: read and discard */
            (void)d_inb(0x60);
        } else {
            /* keyboard (or other non-AUX) byte: leave for keyboard path */
            break;
        }
    }
}

/* Safe PS/2 mouse sample-rate setup (100 Hz). NOT wired here because the real
 * mouse_init()/IRQ handlers live in kernel/input.c and kernel/irq.c in this
 * codebase; kept as a correct reference implementation within drivers.c. */
static int __attribute__((unused)) ps2_mouse_send_cmd(uint8_t cmd) {
    if (!ps2_wait_inbuf()) return 0;
    d_outb(0x64, 0xD4);
    if (!ps2_wait_inbuf()) return 0;
    d_outb(0x60, cmd);
    if (!ps2_wait_outbuf()) return 0;
    return (d_inb(0x60) == 0xFA); /* ACK */
}

static int __attribute__((unused)) ps2_mouse_set_rate_100_safe(void) {
    /* Sequence required: set rate BEFORE 0xF4 (Enable Data Reporting);
     * each command waits for its 0xFA ACK with the bounded timeout above. */
    if (!ps2_mouse_send_cmd(0xF3)) return 0;  /* Set Sample Rate */
    if (!ps2_mouse_send_cmd(100)) return 0;   /* 100 Hz (0x64) */
    return 1;
}

extern void kbd_ring_push(uint8_t b);
extern void mouse_ring_push(uint8_t b);

static int g_mouse_hw_inited = 0;

/* PS/2 mouse init for GUI start (bounded timeouts only, no startup blocking).
 * Contains the required i8042/PS/2 enable+reporting sequence. */
extern void mouse_init(void); /* shared input state init (sets g_mouse_present) */
void mouse_hw_init(void) {
    uint8_t cb = 0x47; /* safe default: translation + keyboard IRQ/clock enabled */
    uint32_t guard;

    /* Initialize shared mouse state (g_mouse_present/buttons/cursor center),
     * then apply the corrected i8042 command byte and 100 Hz reporting setup. */
    mouse_init();

    /* 1) Clear output buffer (hard limit: no more than 32 bytes). */
    {
        uint32_t clear_guard = 32;
        while ((d_inb(0x64) & 0x01) != 0 && clear_guard--) {
            (void)d_inb(0x60);
        }
    }

    /* 2) Enable auxiliary PS/2 mouse port (0xA8). */
    if (ps2_wait_inbuf()) d_outb(0x64, 0xA8);

    /* 3) Read Command Byte, preserve keyboard IRQ1 (0x01) and translation
     * (0x40), enable IRQ12 (0x02), and enable both port clocks (~0x30). */
    if (ps2_wait_inbuf()) d_outb(0x64, 0x20);
    if (ps2_wait_outbuf()) {
        cb = d_inb(0x60);
    }
    cb = (uint8_t)((cb | 0x43) & ~0x30);
    if (ps2_wait_inbuf()) d_outb(0x64, 0x60);
    if (ps2_wait_inbuf()) d_outb(0x60, cb);

    /* 4) Mouse commands: F6 (defaults) -> ACK, F3 100Hz -> ACK, F4 (enable reporting) -> ACK. */
    (void)ps2_mouse_send_cmd(0xF6);
    (void)ps2_mouse_set_rate_100_safe();
    (void)ps2_mouse_send_cmd(0xF4);

    /* Drain leftover ACK/data bytes (bounded to 32 reads). */
    guard = 32;
    while ((d_inb(0x64) & 0x01) != 0 && guard--) {
        (void)d_inb(0x60);
    }

    /* 5) Unmask timer/keyboard/cascade on master and IRQ12 on slave PIC. */
    d_outb(0x21, (uint8_t)(d_inb(0x21) & ~0x07));      /* IRQ0, IRQ1, IRQ2 */
    d_outb(0xA1, (uint8_t)(d_inb(0xA1) & ~(1 << 4)));  /* IRQ12 */

    g_mouse_hw_inited = 1;
}

/* Safe non-blocking polling for PS/2 bytes (GUI loop fallback).
 * Handles both mouse (status bit5=1) and keyboard bytes, max 16 bytes/call.
 * Bytes go through the same rings as IRQ1/IRQ12 handlers so input_poll()
 * parses them with the existing keyboard/mouse parser. */
void mouse_poll(void) {
    int n = 16;

    if (!g_mouse_hw_inited) {
        /* Lazy safety net: ensure mouse is initialized when GUI starts polling. */
        mouse_hw_init();
    }

    while (n-- > 0) {
        uint32_t flags;
        uint8_t st, data;

        /* Snapshot status+data atomically wrt IRQ1/IRQ12 to avoid double reads. */
        __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
        st = d_inb(0x64);
        if ((st & 0x01) == 0) {
            if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
            break;
        }
        data = d_inb(0x60);
        /* Only feed a real PS/2 keyboard byte (OBF=1, AUX=0) to the keyboard
         * handler; stray mouse/status bytes must never become phantom keys. */
        if ((st & 0x21) == 0x01) kbd_ring_push(data);
        else if ((st & 0x21) == 0x21) mouse_ring_push(data);
        if (flags & 0x200u) __asm__ __volatile__("sti" ::: "memory");
    }
}

/* -------------------------------------------------------------------------- */
/* Driver core                                                                */
/* -------------------------------------------------------------------------- */

void drivers_init(void) {
    pci_dev_t *uhci = 0, *rtl = 0;
    int i;

    /* Ensure i8042 output buffer is clean before we proceed. */
    ps2_flush_output();

    g_pci_count = 0; g_usb_count = 0;
    g_usb_uhci_ok = 0; g_usb_kbd_active = 0; g_usb_mouse_active = 0;
    g_nic_ok = 0; g_nic_name = "none";
    memset(g_nic_mac, 0, sizeof(g_nic_mac));

    pci_scan();
    for (i = 0; i < g_pci_count; i++) {
        pci_dev_t *d = &g_pci[i];
        if (!uhci && d->class_code == 0x0C && d->subclass == 0x03 && d->prog_if == 0x00) uhci = d;
        if (!rtl && d->vendor == 0x10EC && d->device == 0x8139) rtl = d;
    }
    if (uhci) uhci_init(uhci);
    if (rtl) rtl8139_init(rtl);
    fdc_init();
}

static int g_fdc_motor = 0;
static uint32_t g_fdc_motor_tick = 0;
void fdc_motor_off(void);

void drivers_poll(void) {
    if (g_fdc_motor && (uint32_t)(nwos_ticks() - g_fdc_motor_tick) > 2000u) {
        fdc_motor_off();
    }
    if (!g_usb_uhci_ok) return;
    /* Periodic root-hub port status check for basic USB hotplug. */
    uhci_hotplug_scan();
    if (g_usb_kbd_active) uhci_poll_int(&uhci_kbd_td, 0, uhci_kbd_buf, 8);
    if (g_usb_mouse_active) uhci_poll_int(&uhci_mouse_td, 1, uhci_mouse_buf, 8);
}

/* -------------------------------------------------------------------------- */
/* Intel 82077AA Floppy Disk Controller (drive A, DMA ch2, polling)          */
/* -------------------------------------------------------------------------- */
int g_fdc_ok = 0;
static volatile int g_fdc_irq = 0;
static uint8_t g_fdc_track = 0xFF;
static uint8_t fdc_dma_buf[512] __attribute__((aligned(16)));

/* called from IRQ6 in kernel.c if we hook it; also we poll */
void fdc_irq_hook(void) { g_fdc_irq = 1; }

static void fdc_delay_ms(uint32_t ms) { drv_delay_ms(ms); }

static int fdc_wait_msr(uint8_t mask, uint8_t val) {
    int i;
    for (i = 0; i < 100000; i++) {
        uint8_t msr = d_inb(0x3F4);
        if ((msr & mask) == val) return 1;
    }
    return 0;
}
static int fdc_send(uint8_t b) {
    if (!fdc_wait_msr(0xC0, 0x80)) return 0;
    d_outb(0x3F5, b);
    return 1;
}
static int fdc_read_byte(uint8_t *out) {
    if (!fdc_wait_msr(0xD0, 0xD0)) return 0;
    *out = d_inb(0x3F5);
    return 1;
}
static void fdc_sense_int(uint8_t *st0, uint8_t *cyl) {
    uint8_t dummy = 0;
    fdc_send(0x08);
    if (!fdc_read_byte(st0)) *st0 = 0xC0;
    if (!fdc_read_byte(cyl)) *cyl = 0xFF;
    (void)dummy;
}
static void fdc_dma_setup(int write) {
    uint32_t addr = (uint32_t)(uintptr_t)fdc_dma_buf;
    /* limit to 24-bit */
    __asm__ __volatile__("cli");
    d_outb(0x0A, 0x06);          /* mask ch2 */
    d_outb(0x0C, 0xFF);          /* reset flip-flop */
    d_outb(0x04, (uint8_t)(addr & 0xFF));
    d_outb(0x04, (uint8_t)((addr >> 8) & 0xFF));
    d_outb(0x81, (uint8_t)((addr >> 16) & 0xFF));
    d_outb(0x0C, 0xFF);
    d_outb(0x05, 0xFF);          /* count 512-1 */
    d_outb(0x05, 0x01);
    d_outb(0x0B, write ? 0x5A : 0x56); /* single mode, ch2, write/read */
    d_outb(0x0A, 0x02);          /* unmask ch2 */
    __asm__ __volatile__("sti");
}

static void fdc_motor_on(void) {
    if (!g_fdc_motor) {
        d_outb(0x3F2, 0x1C); /* motor A on, DMA/IRQ enabled, drive A selected */
        fdc_delay_ms(400);    /* spin-up */
        g_fdc_motor = 1;
    }
    g_fdc_motor_tick = nwos_ticks();
}
void fdc_motor_off(void) {
    if (g_fdc_motor) {
        d_outb(0x3F2, 0x0C); /* motor off, DMA/IRQ enabled */
        g_fdc_motor = 0;
    }
}

static void fdc_wait_ready(void) {
    uint32_t t0 = nwos_ticks();
    while ((uint32_t)(nwos_ticks() - t0) < 500u) {
        if ((d_inb(0x3F4) & 0xC0) == 0x80) return; /* RQM=1 BUSY=0 */
    }
}

static int fdc_recalibrate(void) {
    uint8_t st0=0,cyl=0;
    int i;
    fdc_motor_on();
    for (i = 0; i < 5; i++) {
        fdc_wait_ready();
        fdc_send(0x07); fdc_send(0x00);
        fdc_delay_ms(100);
        fdc_wait_ready();
        fdc_sense_int(&st0,&cyl);
        if ((st0 & 0xC0) == 0 && cyl == 0) { g_fdc_track = 0; return 1; }
        fdc_delay_ms(20);
    }
    g_fdc_track = 0xFF;
    return 0;
}

static int fdc_seek(uint8_t track, uint8_t head) {
    uint8_t st0=0,cyl=0;
    int i;
    if (g_fdc_track == track) return 1;
    fdc_motor_on();
    for (i = 0; i < 5; i++) {
        fdc_wait_ready();
        fdc_send(0x0F); fdc_send((uint8_t)(head<<2)); fdc_send(track);
        fdc_delay_ms(100);
        fdc_wait_ready();
        fdc_sense_int(&st0,&cyl);
        if ((st0 & 0xC0) == 0 && (cyl == track || 1)) { g_fdc_track = track; return 1; }
        fdc_recalibrate();
    }
    return 0;
}

static int fdc_transfer(int write, uint32_t lba, uint8_t *buf) {
    uint8_t cyl, head, sec;
    uint8_t st0,st1,st2,r_cyl,r_head,r_sec,r_bps;
    int tries;
    if (lba >= 2880u) return 0;
    sec  = (uint8_t)((lba % 18u) + 1u);
    head = (uint8_t)((lba / 18u) % 2u);
    cyl  = (uint8_t)(lba / 36u);

    fdc_motor_on();
    for (tries = 0; tries < 5; tries++) {
        int i;
        if (!fdc_seek(cyl, head)) { fdc_recalibrate(); continue; }
        if (write) { for (i=0;i<512;i++) fdc_dma_buf[i] = buf[i]; }
        fdc_dma_setup(write);
        fdc_send(write ? 0xC5 : 0xE6); /* WRITE/READ DATA (MFM) */
        fdc_send((uint8_t)(head << 2));
        fdc_send(cyl); fdc_send(head); fdc_send(sec);
        fdc_send(2);   /* 512 bytes */
        fdc_send(18);  /* last sector */
        fdc_send(0x1B);/* GAP3 */
        fdc_send(0xFF);/* DTL */

        /* poll for completion */
        {
            uint32_t t0 = nwos_ticks();
            int done = 0;
            while ((uint32_t)(nwos_ticks() - t0) < 2000u) {
                uint8_t msr = d_inb(0x3F4);
                if ((msr & 0x10) == 0 && (msr & 0xC0) == 0xC0) { done = 1; break; }
                if ((msr & 0xC0) == 0xC0) { /* result phase ready */ done = 1; break; }
            }
            if (!done) { fdc_recalibrate(); continue; }
        }
        st0=st1=st2=r_cyl=r_head=r_sec=r_bps=0;
        fdc_read_byte(&st0); fdc_read_byte(&st1); fdc_read_byte(&st2);
        fdc_read_byte(&r_cyl); fdc_read_byte(&r_head); fdc_read_byte(&r_sec); fdc_read_byte(&r_bps);
        if ((st0 & 0xC0) == 0) {
            if (!write) { int i; for (i=0;i<512;i++) buf[i] = fdc_dma_buf[i]; }
            return 1;
        }
        /* error: recalibrate and retry */
        fdc_recalibrate();
    }
    return 0;
}

int fdc_init(void) {
    uint8_t st0=0,cyl=0;
    g_fdc_ok = 0;
    d_outb(0x3F2, 0x0C); /* reset off, motor off, DMA enabled */
    fdc_delay_ms(20);
    /* specify */
    fdc_send(0x03); fdc_send(0xDF); fdc_send(0x02);
    fdc_motor_on();
    if (fdc_recalibrate()) g_fdc_ok = 1;
    else g_fdc_ok = 0;
    fdc_sense_int(&st0,&cyl);
    g_fdc_track = 0xFF;
    fdc_motor_off();
    return g_fdc_ok;
}

int fdc_read_lba(uint32_t lba, uint8_t *buf, int count) {
    int i; for (i=0;i<count;i++) if (!fdc_transfer(0, lba+(uint32_t)i, buf + i*512)) return 0; return 1;
}
int fdc_write_lba(uint32_t lba, const uint8_t *buf, int count) {
    int i; for (i=0;i<count;i++) if (!fdc_transfer(1, lba+(uint32_t)i, (uint8_t*)buf + i*512)) return 0; return 1;
}

/* -------------------------------------------------------------------------- */
/* PC Speaker (PIT channel 2 + port 0x61)                                     */
/* -------------------------------------------------------------------------- */

void speaker_on(uint32_t freq)
{
    uint32_t div;
    uint8_t tmp;
    if (freq < 20) freq = 20;
    if (freq > 20000) freq = 20000;
    div = 1193180u / freq;
    if (div == 0) div = 1;
    d_outb(0x43, 0xB6); /* channel 2, access lo/hi, mode 3 square wave */
    d_outb(0x42, (uint8_t)(div & 0xFF));
    d_outb(0x42, (uint8_t)((div >> 8) & 0xFF));
    tmp = d_inb(0x61);
    d_outb(0x61, (uint8_t)(tmp | 0x03)); /* enable gate + speaker */
}

void speaker_off(void)
{
    d_outb(0x61, (uint8_t)(d_inb(0x61) & 0xFC));
}

void speaker_beep(uint32_t freq, uint32_t ms)
{
    if (ms == 0) ms = 1;
    speaker_on(freq);
    sleep_ms(ms);
    speaker_off();
}

void speaker_beep_busy(uint32_t freq, uint32_t ms)
{
    volatile uint32_t i, loops;
    if (ms == 0) ms = 1;
    speaker_on(freq);
    loops = ms * 12000u;
    for (i = 0; i < loops; i++) __asm__ __volatile__("nop");
    speaker_off();
}
