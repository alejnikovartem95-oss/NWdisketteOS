#ifndef NW_DRIVERS_H
#define NW_DRIVERS_H

#include <stdint.h>

/* --------------------------------------------------------------------------
 * NWdisketteOS driver core: PCI, USB UHCI, USB HID, Realtek RTL8139, network,
 * floppy (FDC), PC speaker, ATA PIO
 * -------------------------------------------------------------------------- */

#define PCI_MAX_DEV 32
#define USB_MAX_DEV 8

typedef struct {
    uint8_t bus, slot, func;
    uint16_t vendor, device;
    uint8_t class_code, subclass, prog_if, rev;
    uint8_t header_type;
    uint8_t irq_line, irq_pin;
    uint32_t bar[6];
    const char *label;   /* human readable device name */
    const char *driver;  /* bound driver or "none (...)" */
} pci_dev_t;

enum {
    USB_KIND_OTHER = 0,
    USB_KIND_KBD,
    USB_KIND_MOUSE,
    USB_KIND_WIFI,
    USB_KIND_BT,
    USB_KIND_HUB,
    USB_KIND_HID,
    USB_KIND_MASS_STORAGE = 7
};

typedef struct {
    uint8_t addr, port, low_speed;
    uint16_t vendor, product;
    uint8_t dev_class, dev_subclass, dev_protocol;
    uint8_t if_class, if_subclass, if_protocol, interface_num;
    uint8_t ep_in, ep_out;
    uint16_t ep_in_mps;
    uint8_t configured;
    uint8_t kind;
    const char *label;
    const char *driver;
} usb_dev_t;

/* Enumerated PCI / USB devices */
extern pci_dev_t g_pci[PCI_MAX_DEV];
extern int g_pci_count;
extern usb_dev_t g_usb[USB_MAX_DEV];
extern int g_usb_count;

/* Driver status globals */
extern int g_usb_uhci_ok;
extern int g_usb_kbd_active;
extern int g_usb_mouse_active;
extern int g_nic_ok;
extern const char *g_nic_name;
extern uint8_t g_nic_mac[6];
extern uint32_t g_net_rx_frames, g_net_tx_frames;
extern uint32_t g_net_rx_bytes, g_net_tx_bytes, g_net_rx_errors;
extern int g_fdc_ok;

/* Driver core / network / floppy / speaker */
void drivers_init(void);
void drivers_poll(void);
const char *pci_vendor_str(uint16_t v);
const char *usb_kind_string(uint8_t kind);
int nic_send(const void *frame, int len);
int nic_recv(uint8_t *out, int maxlen);

int fdc_init(void);
int fdc_read_lba(uint32_t lba, uint8_t *buf, int count);
int fdc_write_lba(uint32_t lba, const uint8_t *buf, int count);
void fdc_motor_off(void);
void fdc_irq_hook(void);

void speaker_on(uint32_t freq);
void speaker_off(void);
void speaker_beep(uint32_t freq, uint32_t ms);
void speaker_beep_busy(uint32_t freq, uint32_t ms);
void speaker_play_boot_melody(void);

/* Network stack helpers (net.c) */
int net_ready(void);
void net_get_ip(uint32_t *ip, uint32_t *mask, uint32_t *gw, uint32_t *dns);
void net_get_mac(uint8_t mac[6]);
void net_format_ip(uint32_t ip, char *out);
void net_format_mac(const uint8_t mac[6], char *out);
int net_parse_ip(const char *s, uint32_t *out);
int net_ping(uint32_t ip, uint16_t seq, int timeout_ms, int *rtt_ms, int *ttl);
int net_dns(const char *name, uint32_t *ip, int timeout_ms);
void net_poll(void);
int net_tcp_socket(void);
int net_tcp_connect(int sock, uint32_t ip, uint16_t port, int timeout_ms);
int net_tcp_send(int sock, const void *data, int len, int timeout_ms);
int net_tcp_recv(int sock, void *buf, int maxlen, int timeout_ms);
int net_tcp_close(int sock, int timeout_ms);
void net_tcp_abort(int sock);
int net_tcp_state(int sock);

/* ATA PIO (28-bit LBA, primary master 0x1F0) */
#define ATA_PIO_SECTOR_SIZE 512
extern int g_ata_present;
extern uint32_t g_ata_sectors;
extern char g_ata_model[41];
int ata_init(void);
uint32_t ata_get_sector_count(void);
int ata_identify(uint8_t drive, uint16_t *model, uint32_t *capacity_sectors);
int ata_read_lba(uint32_t lba, uint8_t count, void *buf);
int ata_write_lba(uint32_t lba, uint8_t count, const void *buf);

#endif
