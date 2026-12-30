#ifndef NW_NET_H
#define NW_NET_H

#include <stdint.h>

int net_ready(void);
void net_init(void);
void net_get_ip(uint32_t *ip, uint32_t *mask, uint32_t *gw, uint32_t *dns);
void net_get_mac(uint8_t mac[6]);
void net_format_ip(uint32_t ip, char *out);
void net_format_mac(const uint8_t mac[6], char *out);
int net_parse_ip(const char *s, uint32_t *out);
int net_ping(uint32_t ip, uint16_t seq, int timeout_ms, int *rtt_ms, int *ttl);
int net_dns(const char *name, uint32_t *ip, int timeout_ms);
void net_poll(void);

/* Reliable polled TCP sockets (retransmission + graceful 4-way close) */
int net_tcp_socket(void);
int net_tcp_connect(int sock, uint32_t ip, uint16_t port, int timeout_ms);
int net_tcp_send(int sock, const void *data, int len, int timeout_ms);
int net_tcp_recv(int sock, void *buf, int maxlen, int timeout_ms);
int net_tcp_close(int sock, int timeout_ms);
void net_tcp_abort(int sock);
int net_tcp_state(int sock);

/* HTTP client on top of the TCP socket API (QEMU usernet friendly) */
int http_get(const char *host_ip, uint16_t port, const char *path, char *out_buf, int max_len);

#endif
