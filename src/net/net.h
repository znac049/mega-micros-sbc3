/*
 * libnet: TCP/IP for Mega-DOS programs, over PPP on a serial port
 *
 * The stack is lwIP (lwip/), running with no operating system: nothing
 * happens unless the program calls in. The net_* calls that wait (net_up,
 * net_ping, net_connect, net_recv, ...) keep it running while they do; a
 * program busy with something else for more than a second or so should call
 * net_poll() now and then, or incoming data piles up (the serial port's
 * buffer holds 1KB, then holds the other end off with RTS).
 *
 * One link, one program: net_up() at the start, net_down() before exit.
 *
 *   net_config_t cfg = NET_CONFIG_DEFAULT;
 *   if (net_up(&cfg) == NET_OK) {
 *       net_sock_t *s = net_connect_host("example.com", 80, 10000, &err);
 *       ...
 *       net_down();
 *   }
 *
 * Addresses are IPv4, in network order packed into a uint32_t the way lwIP
 * keeps them (net_addr_str() and net_addr_parse() convert).
 */
#ifndef NET_H
#define NET_H

#include <stdint.h>
#include <stddef.h>

/* Results: NET_OK, or one of these (negative) */
#define NET_OK          0
#define NET_ETIMEDOUT   (-1)    /* nothing in time */
#define NET_ELINK       (-2)    /* the PPP link isn't up, or went down */
#define NET_EBUSY       (-3)    /* the serial port's the console's */
#define NET_EINVAL      (-4)    /* a bad argument (port, baud rate, address) */
#define NET_ENOMEM      (-5)    /* out of lwIP's buffers */
#define NET_ENOTFOUND   (-6)    /* no such host (DNS) */
#define NET_EREFUSED    (-7)    /* connection refused */
#define NET_ERESET      (-8)    /* connection reset or aborted */
#define NET_ECLOSED     (-9)    /* the connection's closed */
#define NET_EPPP        (-10)   /* PPP couldn't agree with the other end */

typedef struct {
    int port;                   /* the DUART's: 0 SER1 (the default), 1 SER2 */
    uint32_t baud;              /* 0 leaves the port's speed as it is */
    uint32_t timeout_ms;        /* for the link to come up */
    int verbose;                /* print the link's progress */
} net_config_t;

#define NET_CONFIG_DEFAULT  { 0, 115200, 15000, 0 }

/* The link */
int net_up(const net_config_t *cfg);
void net_down(void);
int net_is_up(void);
void net_poll(void);

/* Addresses (0: none) */
uint32_t net_local_addr(void);
uint32_t net_peer_addr(void);
uint32_t net_dns_server(int n);
const char *net_addr_str(uint32_t addr);        /* "a.b.c.d", in a static buffer */
int net_addr_parse(const char *s, uint32_t *addr);
int net_resolve(const char *name, uint32_t *addr, uint32_t timeout_ms);

/* ICMP echo: NET_OK and the round trip in *rtt_ms, or NET_ETIMEDOUT */
int net_ping(uint32_t addr, uint16_t seq, uint16_t size, uint32_t timeout_ms,
             uint32_t *rtt_ms, uint8_t *ttl);

/* TCP */
typedef struct net_sock net_sock_t;

net_sock_t *net_connect(uint32_t addr, uint16_t port, uint32_t timeout_ms, int *err);
net_sock_t *net_connect_host(const char *host, uint16_t port, uint32_t timeout_ms, int *err);
int net_send(net_sock_t *s, const void *data, size_t len, uint32_t timeout_ms);
int net_recv(net_sock_t *s, void *buf, size_t len, uint32_t timeout_ms);
void net_close(net_sock_t *s);

/* UDP: datagrams, up to NET_UDP_MAX bytes; a few are kept until read */
#define NET_UDP_MAX     1400

typedef struct net_udp net_udp_t;

net_udp_t *net_udp_open(uint16_t local_port, int *err);    /* 0: any port */
int net_udp_sendto(net_udp_t *u, uint32_t addr, uint16_t port, const void *data, size_t len);
int net_udp_recvfrom(net_udp_t *u, void *buf, size_t len, uint32_t *addr, uint16_t *port,
                     uint32_t timeout_ms);                  /* its length (cut to len) */
void net_udp_close(net_udp_t *u);

const char *net_strerror(int err);

#endif
