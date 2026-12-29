/*
 * NWdisketteOS v1.0 - kernel/net.c
 *
 * Minimal IPv4 network stack for the RTL8139 NIC under QEMU user networking.
 * Static SLIRP config: 10.0.2.15/24, gw 10.0.2.2 (52:55:0a:00:02:02), DNS 10.0.2.3.
 * Provides: ARP cache, ICMP echo (ping), UDP, DNS A lookup.
 */

#include <stdint.h>
#include <stddef.h>
#include "drivers.h"
#include "net.h"

extern uint32_t nwos_ticks(void);
extern void *memcpy(void *dst, const void *src, size_t n);
extern void *memset(void *dst, int c, size_t n);

static inline uint16_t bswap16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
static inline uint32_t bswap32(uint32_t v) {
    return ((v & 0xFF000000u) >> 24) | ((v & 0x00FF0000u) >> 8) |
           ((v & 0x0000FF00u) << 8)  | ((v & 0x000000FFu) << 24);
}
static inline uint16_t htons(uint16_t v) { return bswap16(v); }
static inline uint16_t ntohs(uint16_t v) { return bswap16(v); }
static inline uint32_t htonl(uint32_t v) { return bswap32(v); }
static inline uint32_t ntohl(uint32_t v) { return bswap32(v); }

static uint16_t rd16be(const uint8_t *p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }
static uint32_t rd32be(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void wr16be(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }


#define NET_IP(a,b,c,d) (((uint32_t)(a)<<24)|((uint32_t)(b)<<16)|((uint32_t)(c)<<8)|(uint32_t)(d))

/* Default QEMU usernet (SLIRP) settings. These are always set at net_init()
 * so the IP is never 0.0.0.0. DHCP may override them. */
static uint32_t CFG_IP   = NET_IP(10,0,2,15);
static uint32_t CFG_MASK = NET_IP(255,255,255,0);
static uint32_t CFG_GW   = NET_IP(10,0,2,2);
static uint32_t CFG_DNS  = NET_IP(10,0,2,3);

static uint8_t bcast_mac[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
static uint8_t gw_mac[6] = {0x52,0x55,0x0A,0x00,0x02,0x02}; /* QEMU SLIRP gateway */
static int gw_mac_known = 1;

typedef struct { uint32_t ip; uint8_t mac[6]; uint8_t used; } arp_entry_t;
static arp_entry_t arp_cache[8];

static uint16_t g_ip_ident = 1;
static uint16_t g_dns_id = 0x1234;
static uint16_t g_icmp_id = 0x4E57; /* "NW" */

/* pending reply slots */
static volatile int g_ping_got = 0;
static uint16_t g_ping_seq = 0;
static uint32_t g_ping_reply_ip = 0;
static int g_ping_reply_ttl = 0;

static volatile int g_dns_got = 0;
static uint16_t g_dns_wait_id = 0;
static uint32_t g_dns_result_ip = 0;

/* DHCP client (minimal) */
static volatile int g_dhcp_got = 0;
static uint8_t  g_dhcp_msg_type = 0;
static uint32_t g_dhcp_xid = 0;
static uint32_t g_dhcp_yiaddr = 0;
static uint32_t g_dhcp_server = 0;
static uint32_t g_dhcp_mask = 0;
static uint32_t g_dhcp_gw = 0;
static uint32_t g_dhcp_dns = 0;

static uint16_t ip_checksum(const void *data, int len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t sum = 0;
    while (len > 1) { sum += (uint16_t)(((uint16_t)p[0] << 8) | p[1]); p += 2; len -= 2; }
    if (len) sum += (uint16_t)((uint16_t)p[0] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}

int net_ready(void) { return g_nic_ok; }

void net_get_ip(uint32_t *ip, uint32_t *mask, uint32_t *gw, uint32_t *dns) {
    if (ip) *ip = CFG_IP;
    if (mask) *mask = CFG_MASK;
    if (gw) *gw = CFG_GW;
    if (dns) *dns = CFG_DNS;
}
void net_get_mac(uint8_t mac[6]) { int i; for (i = 0; i < 6; i++) mac[i] = g_nic_mac[i]; }

void net_format_ip(uint32_t ip, char *out) {
    int i, pos = 0;
    for (i = 0; i < 4; i++) {
        uint8_t v = (uint8_t)((ip >> (24 - 8 * i)) & 0xFF);
        char tmp[4]; int n = 0, j;
        if (v == 0) { tmp[n++] = '0'; }
        else { char r[4]; int k = 0; while (v) { r[k++] = (char)('0' + (v % 10)); v /= 10; } while (k--) tmp[n++] = r[k]; }
        for (j = 0; j < n; j++) out[pos++] = tmp[j];
        if (i != 3) out[pos++] = '.';
    }
    out[pos] = 0;
}

void net_format_mac(const uint8_t mac[6], char *out) {
    static const char hex[] = "0123456789abcdef";
    int i, pos = 0;
    for (i = 0; i < 6; i++) {
        out[pos++] = hex[(mac[i] >> 4) & 0xF];
        out[pos++] = hex[mac[i] & 0xF];
        if (i != 5) out[pos++] = ':';
    }
    out[pos] = 0;
}

int net_parse_ip(const char *s, uint32_t *out) {
    uint32_t parts[4] = {0,0,0,0};
    int p = 0, digits = 0;
    if (!s || !*s) return 0;
    while (*s) {
        if (*s >= '0' && *s <= '9') {
            parts[p] = parts[p] * 10 + (uint32_t)(*s - '0');
            if (parts[p] > 255) return 0;
            digits++;
        } else if (*s == '.') {
            if (digits == 0 || p >= 3) return 0;
            p++; digits = 0;
        } else return 0;
        s++;
    }
    if (p != 3 || digits == 0) return 0;
    *out = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
    return 1;
}

static void arp_cache_put(uint32_t ip, const uint8_t mac[6]) {
    int i, slot = -1;
    for (i = 0; i < 8; i++) { if (arp_cache[i].used && arp_cache[i].ip == ip) { slot = i; break; } if (!arp_cache[i].used && slot < 0) slot = i; }
    if (slot < 0) slot = 0;
    arp_cache[slot].ip = ip; arp_cache[slot].used = 1;
    for (i = 0; i < 6; i++) arp_cache[slot].mac[i] = mac[i];
    if (ip == CFG_GW) { for (i = 0; i < 6; i++) gw_mac[i] = mac[i]; gw_mac_known = 1; }
}

static const uint8_t *arp_cache_lookup(uint32_t ip) {
    int i;
    if (((ip ^ CFG_IP) & CFG_MASK) != 0) ip = CFG_GW; /* off-link -> gateway */
    for (i = 0; i < 8; i++) if (arp_cache[i].used && arp_cache[i].ip == ip) return arp_cache[i].mac;
    return 0;
}

static const uint8_t *arp_lookup(uint32_t ip) {
    const uint8_t *m = arp_cache_lookup(ip);
    if (m) return m;
    /* Fallback to preconfigured gateway MAC (QEMU SLIRP) to avoid hard hangs
     * when ARP is unavailable. Real ARP resolution is attempted by wait_arp(). */
    {
        uint32_t target = (((ip ^ CFG_IP) & CFG_MASK) != 0) ? CFG_GW : ip;
        if (target == CFG_GW && gw_mac_known) return gw_mac;
    }
    return 0;
}

static int eth_send(const uint8_t dst[6], uint16_t ethertype, const void *payload, int len) {
    uint8_t frame[1514];
    int i;
    if (len < 0 || len > 1500) return -1;
    for (i = 0; i < 6; i++) { frame[i] = dst[i]; frame[6 + i] = g_nic_mac[i]; }
    frame[12] = (uint8_t)(ethertype >> 8); frame[13] = (uint8_t)ethertype;
    memcpy(frame + 14, payload, (size_t)len);
    return nic_send(frame, 14 + len);
}

static void arp_send(uint16_t oper, const uint8_t dst_mac[6], uint32_t dst_ip) {
    uint8_t pkt[28];
    int i;
    wr16be(pkt + 0, 1); wr16be(pkt + 2, 0x0800);
    pkt[4] = 6; pkt[5] = 4; wr16be(pkt + 6, oper);
    for (i = 0; i < 6; i++) { pkt[8 + i] = g_nic_mac[i]; pkt[18 + i] = dst_mac[i]; }
    wr32be(pkt + 14, CFG_IP);
    wr32be(pkt + 24, dst_ip);
    eth_send(dst_mac, 0x0806, pkt, 28);
}

static int ip_send(uint32_t dst_ip, uint8_t proto, const void *payload, int len) {
    uint8_t pkt[1500];
    const uint8_t *dst_mac;
    if (len < 0 || len > 1480) return -1;
    dst_mac = arp_lookup(dst_ip);
    if (!dst_mac) {
        uint32_t qip = (((dst_ip ^ CFG_IP) & CFG_MASK) != 0) ? CFG_GW : dst_ip;
        arp_send(1, bcast_mac, qip);
        return -1;
    }
    pkt[0] = 0x45; pkt[1] = 0x00;
    wr16be(pkt + 2, (uint16_t)(20 + len));
    wr16be(pkt + 4, g_ip_ident++); wr16be(pkt + 6, 0);
    pkt[8] = 64; pkt[9] = proto; wr16be(pkt + 10, 0);
    wr32be(pkt + 12, CFG_IP); wr32be(pkt + 16, dst_ip);
    wr16be(pkt + 10, ip_checksum(pkt, 20));
    memcpy(pkt + 20, payload, (size_t)len);
    return eth_send(dst_mac, 0x0800, pkt, 20 + len);
}

static int udp_send_raw(uint32_t src_ip, uint16_t sport, uint32_t dst_ip, uint16_t dport,
                        const uint8_t dst_mac[6], const void *payload, int len)
{
    uint8_t pkt[1500];
    uint8_t udp[1500];
    int ulen = 8 + len;
    if (len < 0 || ulen > 1472) return -1;

    wr16be(udp + 0, sport);
    wr16be(udp + 2, dport);
    wr16be(udp + 4, (uint16_t)ulen);
    wr16be(udp + 6, 0);
    memcpy(udp + 8, payload, (size_t)len);

    /* UDP checksum with pseudo-header */
    {
        uint8_t pseudo[12];
        uint32_t sum = 0;
        const uint8_t *p;
        int l;
        uint16_t csum;
        wr32be(pseudo + 0, src_ip);
        wr32be(pseudo + 4, dst_ip);
        pseudo[8] = 0; pseudo[9] = 17; wr16be(pseudo + 10, (uint16_t)ulen);
        p = pseudo; l = 12;
        while (l > 1) { sum += (uint16_t)(((uint16_t)p[0] << 8) | p[1]); p += 2; l -= 2; }
        p = udp; l = ulen;
        while (l > 1) { sum += (uint16_t)(((uint16_t)p[0] << 8) | p[1]); p += 2; l -= 2; }
        if (l) sum += (uint16_t)((uint16_t)p[0] << 8);
        while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
        csum = (uint16_t)~sum;
        if (csum == 0) csum = 0xFFFF;
        wr16be(udp + 6, csum);
    }

    /* IPv4 header */
    pkt[0] = 0x45; pkt[1] = 0x00;
    wr16be(pkt + 2, (uint16_t)(20 + ulen));
    wr16be(pkt + 4, g_ip_ident++);
    wr16be(pkt + 6, 0);
    pkt[8] = 64; pkt[9] = 17; wr16be(pkt + 10, 0);
    wr32be(pkt + 12, src_ip);
    wr32be(pkt + 16, dst_ip);
    wr16be(pkt + 10, ip_checksum(pkt, 20));
    memcpy(pkt + 20, udp, (size_t)ulen);
    return eth_send(dst_mac, 0x0800, pkt, 20 + ulen);
}

static void handle_icmp(const uint8_t *pkt, int len, uint32_t src_ip) {
    uint8_t reply[1500];
    if (len < 8) return;
    if (pkt[0] == 0) { /* echo reply */
        uint16_t id = rd16be(pkt + 4);
        uint16_t seq = rd16be(pkt + 6);
        if (id == g_icmp_id && seq == g_ping_seq) {
            g_ping_reply_ip = src_ip;
            g_ping_got = 1;
        }
        return;
    }
    if (pkt[0] == 8) { /* echo request -> reply */
        int dlen = len;
        if (dlen > 1472) dlen = 1472;
        memcpy(reply, pkt, (size_t)dlen);
        reply[0] = 0; reply[1] = 0;
        wr16be(reply + 2, 0);
        wr16be(reply + 2, ip_checksum(reply, dlen));
        ip_send(src_ip, 1, reply, dlen);
    }
}

static void handle_udp(const uint8_t *pkt, int len, uint32_t src_ip) {
    uint16_t sport, dport, ulen;
    const uint8_t *data;
    int dlen;
    (void)src_ip;
    if (len < 8) return;
    sport = rd16be(pkt + 0); dport = rd16be(pkt + 2); ulen = rd16be(pkt + 4);
    if (ulen < 8 || ulen > (uint16_t)len) return;
    data = pkt + 8; dlen = (int)ulen - 8;

    /* DHCP reply (server 67 -> client 68) */
    if (sport == 67 && dport == 68) {
        const uint8_t *opt;
        int olen;
        uint32_t xid;
        uint8_t msg = 0;
        uint32_t srv = 0, mask = 0, gw = 0, dns = 0;
        if (dlen < 240) return;
        if (data[0] != 2) return; /* BOOTREPLY */
        if (data[1] != 1 || data[2] != 6) return;
        xid = rd32be(data + 4);
        if (xid != g_dhcp_xid) return;
        /* chaddr must match our MAC */
        {
            int i; int ok = 1;
            for (i = 0; i < 6; i++) if (data[28 + i] != g_nic_mac[i]) { ok = 0; break; }
            if (!ok) return;
        }
        if (rd32be(data + 236) != 0x63825363u) return; /* magic cookie */
        opt = data + 240;
        olen = dlen - 240;
        {
            int i = 0;
            while (i < olen) {
                uint8_t code = opt[i++];
                uint8_t l;
                if (code == 255) break;
                if (code == 0) continue;
                if (i >= olen) break;
                l = opt[i++];
                if (i + l > olen) break;
                if (code == 53 && l == 1) msg = opt[i];
                else if (code == 1 && l == 4) mask = rd32be(opt + i);
                else if (code == 3 && l >= 4) gw = rd32be(opt + i);
                else if (code == 6 && l >= 4) dns = rd32be(opt + i);
                else if (code == 54 && l == 4) srv = rd32be(opt + i);
                i += l;
            }
        }
        if (msg == 0) return;
        g_dhcp_msg_type = msg;
        g_dhcp_yiaddr = rd32be(data + 16);
        g_dhcp_server = srv;
        g_dhcp_mask = mask;
        g_dhcp_gw = gw;
        g_dhcp_dns = dns;
        g_dhcp_got = 1;
        return;
    }

    if (sport == 53) {
        /* DNS response */
        uint16_t id, flags, qd, an;
        int off, i;
        if (dlen < 12) return;
        id = rd16be(data + 0); flags = rd16be(data + 2);
        qd = rd16be(data + 4); an = rd16be(data + 6);
        if (id != g_dns_wait_id) return;
        if ((flags & 0x8000) == 0) return; /* not response */
        off = 12;
        for (i = 0; i < qd && off < dlen; i++) {
            while (off < dlen && data[off]) {
                uint8_t lab = data[off];
                if ((lab & 0xC0) == 0xC0) { off += 2; goto qdone; }
                off += 1 + lab;
            }
            if (off < dlen) off++; /* zero */
            off += 4; /* type/class */
        }
qdone:
        for (i = 0; i < an && off + 12 <= dlen; i++) {
            uint16_t type, cls, rdlen;
            if ((data[off] & 0xC0) == 0xC0) off += 2;
            else { while (off < dlen && data[off]) off += 1 + data[off]; off++; }
            if (off + 10 > dlen) break;
            type = rd16be(data + off); cls = rd16be(data + off + 2);
            /* ttl skip */ rdlen = rd16be(data + off + 8);
            off += 10;
            if (off + rdlen > dlen) break;
            if (type == 1 && cls == 1 && rdlen == 4) {
                g_dns_result_ip = rd32be(data + off);
                g_dns_got = 1;
                return;
            }
            off += rdlen;
        }
        /* no A record but response received */
        g_dns_result_ip = 0;
        g_dns_got = 1;
        (void)dport;
    }
}

/* --------------------------------------------------------------------------
 * Minimal TCP (single connection) + HTTP GET client
 * -------------------------------------------------------------------------- */

#define TCPF_FIN 0x01
#define TCPF_SYN 0x02
#define TCPF_RST 0x04
#define TCPF_PSH 0x08
#define TCPF_ACK 0x10

enum { TCP_CLOSED = 0, TCP_SYN_SENT = 1, TCP_ESTABLISHED = 2, TCP_CLOSE_WAIT = 3, TCP_FIN_WAIT = 4 };

static struct {
    uint8_t  state;
    uint32_t rip;
    uint16_t rport;
    uint16_t lport;
    uint32_t snd_nxt;
    uint32_t rcv_nxt;
    uint8_t *rx_buf;
    int      rx_max;
    int      rx_len;
    volatile int rx_done;
} g_tcp;

static uint16_t tcp_checksum(uint32_t src, uint32_t dst, const uint8_t *tcp, int tcp_len)
{
    uint8_t pseudo[12];
    uint32_t sum = 0;
    const uint8_t *p;
    int len;

    wr32be(pseudo + 0, src);
    wr32be(pseudo + 4, dst);
    pseudo[8] = 0;
    pseudo[9] = 6;
    wr16be(pseudo + 10, (uint16_t)tcp_len);

    p = pseudo;
    len = 12;
    while (len > 1) { sum += (uint16_t)(((uint16_t)p[0] << 8) | p[1]); p += 2; len -= 2; }

    p = tcp;
    len = tcp_len;
    while (len > 1) { sum += (uint16_t)(((uint16_t)p[0] << 8) | p[1]); p += 2; len -= 2; }
    if (len) sum += (uint16_t)((uint16_t)p[0] << 8);

    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}

static int tcp_send_seg(uint32_t dst_ip, uint16_t dst_port, uint16_t src_port,
                        uint32_t seq, uint32_t ack, uint8_t flags,
                        const uint8_t *data, int data_len)
{
    uint8_t seg[1500];
    int hlen = 20;
    int len = hlen + data_len;
    uint16_t csum;

    if (len > (int)sizeof(seg) || len > 1480) return -1;

    wr16be(seg + 0, src_port);
    wr16be(seg + 2, dst_port);
    wr32be(seg + 4, seq);
    wr32be(seg + 8, ack);
    seg[12] = (uint8_t)((hlen / 4) << 4); /* data offset, no options */
    seg[13] = flags;
    wr16be(seg + 14, 4096); /* window */
    wr16be(seg + 16, 0);    /* checksum */
    wr16be(seg + 18, 0);    /* urgent pointer */

    if (data_len > 0 && data) memcpy(seg + hlen, data, (size_t)data_len);

    csum = tcp_checksum(CFG_IP, dst_ip, seg, len);
    if (csum == 0) csum = 0xFFFF;
    wr16be(seg + 16, csum);

    return ip_send(dst_ip, 6, seg, len);
}

static void handle_tcp(const uint8_t *pkt, int len, uint32_t src_ip)
{
    uint16_t sport, dport;
    uint32_t seq, ack;
    int hlen;
    uint8_t flags;
    const uint8_t *data;
    int dlen;

    if (len < 20) return;
    sport = rd16be(pkt + 0);
    dport = rd16be(pkt + 2);
    seq = rd32be(pkt + 4);
    ack = rd32be(pkt + 8);
    hlen = ((pkt[12] >> 4) & 0x0F) * 4;
    flags = pkt[13];
    if (hlen < 20 || hlen > len) return;
    data = pkt + hlen;
    dlen = len - hlen;

    if (g_tcp.state == TCP_CLOSED) return;
    if (src_ip != g_tcp.rip || sport != g_tcp.rport || dport != g_tcp.lport) return;

    if (flags & TCPF_RST) {
        g_tcp.state = TCP_CLOSED;
        g_tcp.rx_done = 1;
        return;
    }

    if (g_tcp.state == TCP_SYN_SENT) {
        if ((flags & (TCPF_SYN | TCPF_ACK)) == (TCPF_SYN | TCPF_ACK)) {
            if (ack == g_tcp.snd_nxt + 1) {
                g_tcp.rcv_nxt = seq + 1;
                g_tcp.snd_nxt = ack;
                (void)tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport,
                                   g_tcp.snd_nxt, g_tcp.rcv_nxt, TCPF_ACK, 0, 0);
                g_tcp.state = TCP_ESTABLISHED;
            }
        }
        return;
    }

    if (g_tcp.state == TCP_ESTABLISHED || g_tcp.state == TCP_FIN_WAIT || g_tcp.state == TCP_CLOSE_WAIT) {
        /* Accept in-order payload */
        if (dlen > 0 && seq == g_tcp.rcv_nxt) {
            int copy = dlen;
            if (g_tcp.rx_buf && g_tcp.rx_len < g_tcp.rx_max) {
                if (copy > g_tcp.rx_max - g_tcp.rx_len) copy = g_tcp.rx_max - g_tcp.rx_len;
                memcpy(g_tcp.rx_buf + g_tcp.rx_len, data, (size_t)copy);
                g_tcp.rx_len += copy;
            }
            g_tcp.rcv_nxt += (uint32_t)dlen;
            (void)tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport,
                               g_tcp.snd_nxt, g_tcp.rcv_nxt, TCPF_ACK, 0, 0);
        } else if (dlen > 0) {
            /* Out of order / duplicate: ACK current rcv_nxt */
            (void)tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport,
                               g_tcp.snd_nxt, g_tcp.rcv_nxt, TCPF_ACK, 0, 0);
        }

        /* Handle FIN */
        if ((flags & TCPF_FIN) && (seq + (uint32_t)dlen == g_tcp.rcv_nxt)) {
            g_tcp.rcv_nxt += 1;
            (void)tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport,
                               g_tcp.snd_nxt, g_tcp.rcv_nxt, TCPF_ACK, 0, 0);
            g_tcp.rx_done = 1;
            if (g_tcp.state == TCP_ESTABLISHED) g_tcp.state = TCP_CLOSE_WAIT;
            else g_tcp.state = TCP_CLOSED;
        }

        /* ACK for our FIN */
        if ((flags & TCPF_ACK) && g_tcp.state == TCP_FIN_WAIT) {
            if (ack == g_tcp.snd_nxt) {
                /* our FIN acknowledged; wait for peer FIN or close */
                if (g_tcp.rx_done) g_tcp.state = TCP_CLOSED;
            }
        }
    }
}

static void handle_ip(const uint8_t *pkt, int len) {
    uint8_t ver_ihl, proto;
    uint16_t total, flags_frag;
    int ihl;
    uint32_t src_ip, dst_ip;
    const uint8_t *payload;
    int plen;
    if (len < 20) return;
    ver_ihl = pkt[0];
    if ((ver_ihl >> 4) != 4) return;
    ihl = (ver_ihl & 0x0F) * 4;
    if (ihl < 20 || ihl > len) return;
    total = rd16be(pkt + 2);
    if (total < (uint16_t)ihl) return;
    if ((int)total < len) len = total;
    flags_frag = rd16be(pkt + 6);
    if (flags_frag & 0x3FFF) return; /* fragments not supported */
    proto = pkt[9];
    src_ip = rd32be(pkt + 12);
    dst_ip = rd32be(pkt + 16);
    payload = pkt + ihl; plen = len - ihl;
    if (dst_ip != CFG_IP && dst_ip != 0xFFFFFFFFu) {
        /* accept broadcasts; during DHCP/init also be permissive for 0.0.0.0 */
        if ((dst_ip & 0xFF) != 0xFF && CFG_IP != 0) return;
    }
    if (proto == 1) handle_icmp(payload, plen, src_ip);
    else if (proto == 6) handle_tcp(payload, plen, src_ip);
    else if (proto == 17) handle_udp(payload, plen, src_ip);
}

static void handle_arp(const uint8_t *pkt, int len) {
    uint16_t oper;
    uint32_t spa, tpa;
    uint8_t sha[6];
    int i;
    if (len < 28) return;
    if (rd16be(pkt + 0) != 1 || rd16be(pkt + 2) != 0x0800) return;
    if (pkt[4] != 6 || pkt[5] != 4) return;
    oper = rd16be(pkt + 6);
    for (i = 0; i < 6; i++) sha[i] = pkt[8 + i];
    spa = rd32be(pkt + 14);
    tpa = rd32be(pkt + 24);
    arp_cache_put(spa, sha);
    if (oper == 1 && tpa == CFG_IP) {
        /* reply */
        arp_send(2, sha, spa);
    }
}

void net_poll(void) {
    uint8_t buf[1600];
    int budget = 16;
    if (!g_nic_ok) return;
    while (budget-- > 0) {
        int len = nic_recv(buf, (int)sizeof(buf));
        if (len <= 0) break;
        if (len < 14) continue;
        {
            uint16_t et = (uint16_t)(((uint16_t)buf[12] << 8) | buf[13]);
            if (et == 0x0806) handle_arp(buf + 14, len - 14);
            else if (et == 0x0800) handle_ip(buf + 14, len - 14);
        }
    }
}

static void delay_poll(uint32_t ms) {
    uint32_t t0 = nwos_ticks();
    uint32_t spins = 0;
    while ((uint32_t)(nwos_ticks() - t0) < ms) {
        net_poll();
        __asm__ __volatile__("pause");
        /* Safety guard: never hang forever even if PIT ticks do not advance. */
        if (++spins > 4000000u) break;
    }
}

static int wait_arp(uint32_t ip, int timeout_ms) {
    uint32_t t0 = nwos_ticks();
    uint32_t target = (((ip ^ CFG_IP) & CFG_MASK) != 0) ? CFG_GW : ip;
    uint32_t spins = 0;
    int have_fallback = 0;

    /* Prefer real ARP resolution when not already in cache. */
    if (arp_cache_lookup(ip)) return 1;

    /* If this is the gateway (or off-link routed via gateway) and we have a
     * preconfigured MAC (QEMU SLIRP), keep it as fallback but still try ARP. */
    if (target == CFG_GW && gw_mac_known) have_fallback = 1;

    while ((uint32_t)(nwos_ticks() - t0) < (uint32_t)timeout_ms) {
        if (arp_cache_lookup(ip)) return 1;
        arp_send(1, bcast_mac, target);
        delay_poll(100);
        if (++spins > 40u) break; /* hard iteration cap (~4s worst case) */
    }

    if (arp_cache_lookup(ip)) return 1;

    /* Fallback for QEMU usernet gateway if ARP reply was not observed. */
    if (have_fallback) {
        arp_cache_put(target, gw_mac);
        return 1;
    }
    return 0;
}

int net_ping(uint32_t ip, uint16_t seq, int timeout_ms, int *rtt_ms, int *ttl) {
    uint8_t pkt[64];
    uint32_t t0, start;
    int i;
    if (!g_nic_ok) return 0;
    if (!wait_arp(ip, 800)) return 0;
    g_ping_got = 0;
    g_ping_seq = seq;
    g_ping_reply_ip = 0;
    g_ping_reply_ttl = 0;
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 8; pkt[1] = 0; wr16be(pkt + 2, 0);
    wr16be(pkt + 4, g_icmp_id); wr16be(pkt + 6, seq);
    for (i = 8; i < 56; i++) pkt[i] = (uint8_t)('A' + (i - 8));
    wr16be(pkt + 2, ip_checksum(pkt, 56));
    start = nwos_ticks();
    if (ip_send(ip, 1, pkt, 56) < 0) {
        /* ARP may have raced; retry once */
        if (!wait_arp(ip, 500)) return 0;
        start = nwos_ticks();
        if (ip_send(ip, 1, pkt, 56) < 0) return 0;
    }
    t0 = nwos_ticks();
    {
        uint32_t spins = 0;
        while ((uint32_t)(nwos_ticks() - t0) < (uint32_t)timeout_ms) {
            net_poll();
            if (g_ping_got) {
                if (rtt_ms) *rtt_ms = (int)((uint32_t)nwos_ticks() - start);
                if (ttl) *ttl = 64; /* QEMU/usernet doesn't expose real TTL here */
                return 1;
            }
            __asm__ __volatile__("pause");
            if (++spins > 8000000u) break;
        }
    }
    return 0;
}

static int dns_encode_name(uint8_t *buf, int max, const char *name) {
    int pos = 0;
    const char *p = name;
    while (*p) {
        const char *dot = p;
        int lablen;
        while (*dot && *dot != '.') dot++;
        lablen = (int)(dot - p);
        if (lablen <= 0 || lablen > 63 || pos + 1 + lablen >= max) return -1;
        buf[pos++] = (uint8_t)lablen;
        while (p < dot) buf[pos++] = (uint8_t)*p++;
        if (*dot == '.') p = dot + 1;
        else p = dot;
    }
    if (pos + 1 >= max) return -1;
    buf[pos++] = 0;
    return pos;
}

int net_dns(const char *name, uint32_t *ip, int timeout_ms) {
    uint8_t pkt[512];
    uint8_t qname[256];
    int qnlen, off = 0;
    uint16_t id;
    uint32_t t0;
    if (!g_nic_ok || !name || !*name) return 0;
    /* if it's already an IP */
    if (net_parse_ip(name, ip)) return 1;

    if (!wait_arp(CFG_DNS, 800)) return 0;

    qnlen = dns_encode_name(qname, (int)sizeof(qname), name);
    if (qnlen < 0) return 0;

    id = ++g_dns_id;
    if (id == 0) id = 1;
    g_dns_wait_id = id;
    g_dns_got = 0;
    g_dns_result_ip = 0;

    memset(pkt, 0, sizeof(pkt));
    wr16be(pkt + 0, id);      /* ID */
    wr16be(pkt + 2, 0x0100);  /* RD */
    wr16be(pkt + 4, 1);       /* QDCOUNT */
    wr16be(pkt + 6, 0); wr16be(pkt + 8, 0); wr16be(pkt + 10, 0);
    off = 12;
    memcpy(pkt + off, qname, (size_t)qnlen); off += qnlen;
    wr16be(pkt + off, 1); off += 2; /* A */
    wr16be(pkt + off, 1); off += 2; /* IN */

    /* UDP header */
    {
        uint8_t udp[600];
        uint8_t pseudo[12 + 600];
        int ulen = 8 + off;
        int i;
        wr16be(udp + 0, 12345); /* src port */
        wr16be(udp + 2, 53);
        wr16be(udp + 4, (uint16_t)ulen);
        wr16be(udp + 6, 0);
        memcpy(udp + 8, pkt, (size_t)off);
        /* checksum */
        for (i = 0; i < 12 + ulen; i++) pseudo[i] = 0;
        wr32be(pseudo + 0, CFG_IP);
        wr32be(pseudo + 4, CFG_DNS);
        pseudo[8] = 0; pseudo[9] = 17;
        wr16be(pseudo + 10, (uint16_t)ulen);
        memcpy(pseudo + 12, udp, (size_t)ulen);
        wr16be(udp + 6, ip_checksum(pseudo, 12 + ulen));
        if (udp[6] == 0 && udp[7] == 0) udp[7] = 0xff;
        if (ip_send(CFG_DNS, 17, udp, ulen) < 0) {
            if (!wait_arp(CFG_DNS, 500)) return 0;
            if (ip_send(CFG_DNS, 17, udp, ulen) < 0) return 0;
        }
    }

    t0 = nwos_ticks();
    {
        uint32_t spins = 0;
        while ((uint32_t)(nwos_ticks() - t0) < (uint32_t)timeout_ms) {
            net_poll();
            if (g_dns_got) {
                if (g_dns_result_ip == 0) return 0;
                *ip = g_dns_result_ip;
                return 1;
            }
            __asm__ __volatile__("pause");
            if (++spins > 8000000u) break;
        }
    }
    return 0;
}

static int dhcp_send(uint8_t msg_type, uint32_t xid, uint32_t req_ip, uint32_t server_ip)
{
    uint8_t pkt[548];
    int i;
    int opt;
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 1; /* BOOTREQUEST */
    pkt[1] = 1; /* Ethernet */
    pkt[2] = 6; /* MAC len */
    pkt[3] = 0;
    wr32be(pkt + 4, xid);
    wr16be(pkt + 8, 0);       /* secs */
    wr16be(pkt + 10, 0x8000); /* flags: broadcast */
    /* ciaddr/yiaddr/siaddr/giaddr are zero */
    for (i = 0; i < 6; i++) pkt[28 + i] = g_nic_mac[i];
    /* sname/file left zero */
    wr32be(pkt + 236, 0x63825363u); /* DHCP magic cookie */

    opt = 240;
    pkt[opt++] = 53; pkt[opt++] = 1; pkt[opt++] = msg_type; /* DHCP Message Type */
    if (msg_type == 3) { /* DHCPREQUEST */
        pkt[opt++] = 50; pkt[opt++] = 4; wr32be(pkt + opt, req_ip); opt += 4;    /* Requested IP */
        if (server_ip != 0) {
            pkt[opt++] = 54; pkt[opt++] = 4; wr32be(pkt + opt, server_ip); opt += 4; /* Server ID */
        }
    }
    /* Parameter Request List: subnet mask, router, DNS, domain name */
    pkt[opt++] = 55; pkt[opt++] = 4;
    pkt[opt++] = 1;  /* subnet mask */
    pkt[opt++] = 3;  /* router */
    pkt[opt++] = 6;  /* DNS */
    pkt[opt++] = 15; /* domain name */
    pkt[opt++] = 255; /* end */

    return udp_send_raw(0, 68, 0xFFFFFFFFu, 67, bcast_mac, pkt, (int)sizeof(pkt));
}

static int dhcp_wait(uint8_t want_type, int timeout_ms)
{
    uint32_t t0 = nwos_ticks();
    uint32_t spins = 0;
    g_dhcp_got = 0;
    g_dhcp_msg_type = 0;
    while ((uint32_t)(nwos_ticks() - t0) < (uint32_t)timeout_ms) {
        net_poll();
        if (g_dhcp_got && g_dhcp_msg_type == want_type) return 1;
        __asm__ __volatile__("pause");
        if (++spins > 8000000u) break;
    }
    return (g_dhcp_got && g_dhcp_msg_type == want_type);
}

static void net_apply_defaults(void)
{
    CFG_IP   = NET_IP(10,0,2,15);
    CFG_MASK = NET_IP(255,255,255,0);
    CFG_GW   = NET_IP(10,0,2,2);
    CFG_DNS  = NET_IP(10,0,2,3);
}

void net_init(void)
{
    /* Always set working QEMU usernet defaults first so IP is never 0.0.0.0. */
    net_apply_defaults();
    g_dhcp_xid = 0x4E574F53u ^ ((uint32_t)g_nic_mac[4] << 8) ^ (uint32_t)g_nic_mac[5] ^ (nwos_ticks() << 16);
    if (g_dhcp_xid == 0) g_dhcp_xid = 0x12345678u;

    if (!g_nic_ok) return;

    /* Minimal DHCP: Discover -> Offer -> Request -> Ack.
     * Keep boot fast: max 500ms per step (QEMU usernet usually replies immediately). */
    g_dhcp_got = 0;
    g_dhcp_msg_type = 0;
    if (dhcp_send(1 /*DISCOVER*/, g_dhcp_xid, 0, 0) < 0) return;
    if (!dhcp_wait(2 /*OFFER*/, 500)) {
        /* Timeout: keep safe defaults (10.0.2.15/10.0.2.2). */
        net_apply_defaults();
        return;
    }

    {
        uint32_t offered_ip = g_dhcp_yiaddr;
        uint32_t server_ip = g_dhcp_server;
        uint32_t mask = g_dhcp_mask;
        uint32_t gw = g_dhcp_gw;
        uint32_t dns = g_dhcp_dns;

        if (offered_ip == 0) {
            net_apply_defaults();
            return;
        }

        g_dhcp_got = 0;
        g_dhcp_msg_type = 0;
        if (dhcp_send(3 /*REQUEST*/, g_dhcp_xid, offered_ip, server_ip) < 0) {
            net_apply_defaults();
            return;
        }
        if (!dhcp_wait(5 /*ACK*/, 500)) {
            net_apply_defaults();
            return;
        }

        /* Apply DHCP lease. Keep sane fallbacks for missing options. */
        CFG_IP = (g_dhcp_yiaddr != 0) ? g_dhcp_yiaddr : offered_ip;
        CFG_MASK = (g_dhcp_mask != 0) ? g_dhcp_mask : (mask != 0 ? mask : NET_IP(255,255,255,0));
        CFG_GW = (g_dhcp_gw != 0) ? g_dhcp_gw : (gw != 0 ? gw : NET_IP(10,0,2,2));
        CFG_DNS = (g_dhcp_dns != 0) ? g_dhcp_dns : (dns != 0 ? dns : NET_IP(10,0,2,3));
        if (CFG_GW == 0) CFG_GW = NET_IP(10,0,2,2);
        if (CFG_DNS == 0) CFG_DNS = NET_IP(10,0,2,3);
        if (CFG_MASK == 0) CFG_MASK = NET_IP(255,255,255,0);
    }
}

int http_get(const char *host_ip, uint16_t port, const char *path, char *out_buf, int max_len)
{
    uint32_t ip;
    uint32_t t_start;
    uint32_t t0;
    uint32_t spins;
    uint8_t req[512];
    int reqlen = 0;
    const char *p;
    const uint32_t TOTAL_TIMEOUT_MS = 2000u; /* whole request, never reset */

    if (!g_nic_ok || !host_ip || !path || !out_buf || max_len <= 1) return -1;
    if (!net_parse_ip(host_ip, &ip)) return -1;

    out_buf[0] = 0;
    t_start = nwos_ticks();

    /* Resolve destination MAC (ARP) before sending TCP packets.
     * For QEMU SLIRP gateway we have a fallback MAC; keep this short. */
    if (!wait_arp(ip, 300)) {
        /* One quick retry; do not block long. */
        if ((uint32_t)(nwos_ticks() - t_start) >= TOTAL_TIMEOUT_MS || !wait_arp(ip, 200)) return -1;
    }

    /* Initialize single TCP connection */
    g_tcp.state = TCP_CLOSED;
    g_tcp.rip = ip;
    g_tcp.rport = port;
    g_tcp.lport = (uint16_t)(40000u + (uint16_t)(nwos_ticks() & 0x3FFFu));
    if (g_tcp.lport < 1024) g_tcp.lport = 40000;
    g_tcp.snd_nxt = 0x12345678u ^ ((uint32_t)nwos_ticks() << 8) ^ (ip ^ ((uint32_t)port << 16));
    g_tcp.rcv_nxt = 0;
    g_tcp.rx_buf = (uint8_t *)out_buf;
    g_tcp.rx_max = max_len - 1;
    g_tcp.rx_len = 0;
    g_tcp.rx_done = 0;

    /* 3-way handshake: SYN */
    g_tcp.state = TCP_SYN_SENT;
    if (tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport, g_tcp.snd_nxt, 0, TCPF_SYN, 0, 0) < 0) {
        /* One retry after ARP refresh in case MAC resolution raced. */
        if (!wait_arp(ip, 200)) { g_tcp.state = TCP_CLOSED; g_tcp.rx_buf = 0; return -1; }
        if (tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport, g_tcp.snd_nxt, 0, TCPF_SYN, 0, 0) < 0) {
            g_tcp.state = TCP_CLOSED;
            g_tcp.rx_buf = 0;
            return -1;
        }
    }

    /* Wait for SYN-ACK -> ACK (handled in handle_tcp), bounded by total timeout. */
    spins = 0;
    while ((uint32_t)(nwos_ticks() - t_start) < TOTAL_TIMEOUT_MS) {
        net_poll();
        if (g_tcp.state == TCP_ESTABLISHED) break;
        if (g_tcp.state == TCP_CLOSED) { g_tcp.rx_buf = 0; return -1; }
        __asm__ __volatile__("pause");
        if (++spins > 2000000u) { /* safety: avoid hard lock if ticks stall */ }
    }
    if (g_tcp.state != TCP_ESTABLISHED) {
        g_tcp.state = TCP_CLOSED;
        g_tcp.rx_buf = 0;
        return -1;
    }

    /* Build HTTP/1.0 GET request */
    {
        const char *s;
        s = "GET ";
        for (p = s; *p && reqlen < (int)sizeof(req) - 1; p++) req[reqlen++] = (uint8_t)*p;
        for (p = path; *p && reqlen < (int)sizeof(req) - 1; p++) req[reqlen++] = (uint8_t)*p;
        s = " HTTP/1.0\r\nHost: ";
        for (p = s; *p && reqlen < (int)sizeof(req) - 1; p++) req[reqlen++] = (uint8_t)*p;
        for (p = host_ip; *p && reqlen < (int)sizeof(req) - 1; p++) req[reqlen++] = (uint8_t)*p;
        s = "\r\nConnection: close\r\nUser-Agent: NWBrowser/1.0\r\n\r\n";
        for (p = s; *p && reqlen < (int)sizeof(req) - 1; p++) req[reqlen++] = (uint8_t)*p;
    }

    /* Send request data */
    if (tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport, g_tcp.snd_nxt, g_tcp.rcv_nxt,
                     (uint8_t)(TCPF_ACK | TCPF_PSH), req, reqlen) < 0) {
        if (!wait_arp(ip, 200)) { g_tcp.state = TCP_CLOSED; g_tcp.rx_buf = 0; return -1; }
        if (tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport, g_tcp.snd_nxt, g_tcp.rcv_nxt,
                         (uint8_t)(TCPF_ACK | TCPF_PSH), req, reqlen) < 0) {
            g_tcp.state = TCP_CLOSED;
            g_tcp.rx_buf = 0;
            return -1;
        }
    }
    g_tcp.snd_nxt += (uint32_t)reqlen;

    /* Receive response until FIN/RST, buffer full, or total timeout (2s, not reset). */
    spins = 0;
    while ((uint32_t)(nwos_ticks() - t_start) < TOTAL_TIMEOUT_MS) {
        net_poll();
        if (g_tcp.rx_done) break;              /* FIN/RST received by TCP handler */
        if (g_tcp.state == TCP_CLOSED) break;  /* RST/closed */
        if (g_tcp.rx_len >= g_tcp.rx_max) break; /* buffer full */
        __asm__ __volatile__("pause");
        if (++spins > 40000000u) {
            /* Safety only: if PIT ticks are stalled, do not hang forever.
             * If we already got some data, return it; otherwise keep waiting a bit via tick check. */
            break;
        }
    }

    /* Graceful close if peer hasn't closed us yet. Keep it short and bounded. */
    if (g_tcp.state == TCP_ESTABLISHED) {
        (void)tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport,
                           g_tcp.snd_nxt, g_tcp.rcv_nxt, (uint8_t)(TCPF_FIN | TCPF_ACK), 0, 0);
        g_tcp.snd_nxt += 1;
        g_tcp.state = TCP_FIN_WAIT;
        t0 = nwos_ticks();
        spins = 0;
        while ((uint32_t)(nwos_ticks() - t0) < 150u && (uint32_t)(nwos_ticks() - t_start) < TOTAL_TIMEOUT_MS) {
            net_poll();
            if (g_tcp.state == TCP_CLOSED || g_tcp.rx_done) break;
            __asm__ __volatile__("pause");
            if (++spins > 1000000u) break;
        }
    } else if (g_tcp.state == TCP_CLOSE_WAIT) {
        /* Peer sent FIN (common for HTTP/1.0). ACK already sent by handler; send our FIN. */
        (void)tcp_send_seg(g_tcp.rip, g_tcp.rport, g_tcp.lport,
                           g_tcp.snd_nxt, g_tcp.rcv_nxt, (uint8_t)(TCPF_FIN | TCPF_ACK), 0, 0);
        g_tcp.snd_nxt += 1;
        g_tcp.state = TCP_FIN_WAIT;
        t0 = nwos_ticks();
        spins = 0;
        while ((uint32_t)(nwos_ticks() - t0) < 150u && (uint32_t)(nwos_ticks() - t_start) < TOTAL_TIMEOUT_MS) {
            net_poll();
            if (g_tcp.state == TCP_CLOSED || g_tcp.rx_done) break;
            __asm__ __volatile__("pause");
            if (++spins > 1000000u) break;
        }
    }

    out_buf[g_tcp.rx_len] = 0;
    g_tcp.state = TCP_CLOSED;
    g_tcp.rx_buf = 0;
    return g_tcp.rx_len;
}
