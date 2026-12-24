/*
 * libnet: TCP/IP for Mega-DOS programs, over PPP on a serial port (net.h)
 *
 * lwIP does the work. This file brings a PPP link up over the serial port
 * (net_port.h), and wraps lwIP's callback API ("raw" API: there's no
 * operating system for its sockets) in calls that wait, running the stack
 * while they do.
 */

#include <stdio.h>
#include <string.h>

#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "lwip/raw.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/ip4.h"
#include "lwip/prot/ip4.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"
#include "netif/ppp/pppos.h"

#include "net.h"
#include "net_port.h"

#define DOWN_WAIT_MS    10000   /* for the other end to agree to close (LCP
                                   tries twice, 3s apart, then gives up) */

static int lwip_started;
static int port_open;
static ppp_pcb *ppp;
static ppp_pcb *unfinished;    /* closed, but not yet finished (ppp_finish) */
static struct netif ppp_netif;
static int verbose;

/* The link: what PPP's status callback last said */
static enum { LINK_DOWN, LINK_CONNECTING, LINK_UP, LINK_FAILED } link_state;
static int link_error;

/* ------------------------------------------------------------------------ */
/* Running the stack                                                        */
/* ------------------------------------------------------------------------ */

void net_poll(void) {
    uint8_t buf[128];
    int n;

    if (port_open) {
        /* What's arrived; a few rounds at most, so timers still run */
        for (int rounds = 0; rounds < 8; rounds++) {
            n = net_port_read(buf, sizeof(buf));
            if (n <= 0) {
                break;
            }
            if (ppp != NULL) {
                pppos_input(ppp, buf, n);
            }
            else if (unfinished != NULL) {
                pppos_input(unfinished, buf, n);
            }
        }
    }
    sys_check_timeouts();
}

/* Has timeout_ms passed since start? (0 never) */
static int expired(uint32_t start, uint32_t timeout_ms) {
    return (timeout_ms != 0) && ((uint32_t)(net_port_ms() - start) >= timeout_ms);
}

/* lwIP's clock, and PPP's (it stirs its magic numbers with it) */
u32_t sys_now(void) {
    return net_port_ms();
}

u32_t sys_jiffies(void) {
    return net_port_ms();
}

/* ------------------------------------------------------------------------ */
/* The PPP link                                                             */
/* ------------------------------------------------------------------------ */

static u32_t ppp_output(ppp_pcb *pcb, const void *data, u32_t len, void *ctx) {
    (void)pcb;
    (void)ctx;
    net_port_write((const uint8_t *)data, (int)len);
    return len;
}

static void ppp_status(ppp_pcb *pcb, int err_code, void *ctx) {
    (void)ctx;

    if (pcb != ppp) {
        return;                 /* (an old one, finishing) */
    }

    if (err_code == PPPERR_NONE) {
        link_state = LINK_UP;
        if (verbose) {
            printf("PPP up: %s", net_addr_str(net_local_addr()));
            printf(" (peer %s", net_addr_str(net_peer_addr()));
            if (net_dns_server(0) != 0) {
                printf(", DNS %s", net_addr_str(net_dns_server(0)));
            }
            printf(")\n");
        }
        return;
    }

    link_error = err_code;
    link_state = (err_code == PPPERR_USER) ? LINK_DOWN : LINK_FAILED;
    if (verbose && (err_code != PPPERR_USER)) {
        printf("PPP: link down (%d)\n", err_code);
    }
}

static void close_port(void) {
    if (port_open) {
        net_port_close();
        port_open = 0;
    }
}

/*
 * Tell the other end, wait for it to agree (or for LCP to give up asking),
 * and let go. PPP can only be freed once it's finished: if it hasn't by
 * DOWN_WAIT_MS (it should have), it's kept, to be tried again next time.
 */
static void ppp_finish(int nocarrier) {
    if (ppp == NULL) {
        return;
    }

    if ((link_state == LINK_UP) || (link_state == LINK_CONNECTING)) {
        const uint32_t start = net_port_ms();

        ppp_close(ppp, nocarrier ? 1 : 0);
        while ((link_state == LINK_UP) || (link_state == LINK_CONNECTING)) {
            net_poll();
            if (expired(start, DOWN_WAIT_MS)) {
                break;
            }
            net_port_idle();
        }
    }

    if (ppp_free(ppp) != ERR_OK) {
        unfinished = ppp;
    }
    ppp = NULL;
    link_state = LINK_DOWN;
}

/* One that didn't finish last time: now? NO if it still hasn't */
static int free_unfinished(void) {
    if (unfinished != NULL) {
        const uint32_t start = net_port_ms();

        while (ppp_free(unfinished) != ERR_OK) {
            net_poll();
            if (expired(start, DOWN_WAIT_MS)) {
                return 0;
            }
            net_port_idle();
        }
        unfinished = NULL;
    }
    return 1;
}

int net_up(const net_config_t *cfg) {
    const net_config_t defaults = NET_CONFIG_DEFAULT;
    uint32_t start;
    int res;

    if (cfg == NULL) {
        cfg = &defaults;
    }
    if (ppp != NULL) {
        return (link_state == LINK_UP) ? NET_OK : NET_ELINK;
    }
    verbose = cfg->verbose;

    res = net_port_open(cfg->port, cfg->baud);
    if (res != NET_OK) {
        return res;
    }
    port_open = 1;

    if (!lwip_started) {
        lwip_init();
        lwip_started = 1;
    }

    if (!free_unfinished()) {
        close_port();
        return NET_EPPP;
    }
    ppp = pppos_create(&ppp_netif, ppp_output, ppp_status, NULL);
    if (ppp == NULL) {
        close_port();
        return NET_ENOMEM;
    }
    ppp_set_default(ppp);
    ppp_set_usepeerdns(ppp, 1);

    if (verbose) {
        printf("PPP: connecting on SER%d...\n", cfg->port + 1);
    }

    link_state = LINK_CONNECTING;
    link_error = PPPERR_NONE;
    if (ppp_connect(ppp, 0) != ERR_OK) {
        ppp_free(ppp);
        ppp = NULL;
        link_state = LINK_DOWN;
        close_port();
        return NET_EPPP;
    }

    start = net_port_ms();
    while (link_state == LINK_CONNECTING) {
        net_poll();
        if (expired(start, cfg->timeout_ms)) {
            if (verbose) {
                printf("PPP: no answer\n");
            }
            ppp_finish(1);
            close_port();
            return NET_ETIMEDOUT;
        }
        net_port_idle();
    }

    if (link_state != LINK_UP) {
        ppp_finish(1);
        close_port();
        return NET_EPPP;
    }

    return NET_OK;
}

void net_down(void) {
    ppp_finish(0);
    close_port();
}

int net_is_up(void) {
    return link_state == LINK_UP;
}

/* ------------------------------------------------------------------------ */
/* Addresses                                                                */
/* ------------------------------------------------------------------------ */

uint32_t net_local_addr(void) {
    return (link_state == LINK_UP) ? ip4_addr_get_u32(netif_ip4_addr(&ppp_netif)) : 0;
}

uint32_t net_peer_addr(void) {
    return (link_state == LINK_UP) ? ip4_addr_get_u32(netif_ip4_gw(&ppp_netif)) : 0;
}

uint32_t net_dns_server(int n) {
    const ip_addr_t *a;

    if ((n < 0) || (n >= DNS_MAX_SERVERS) || !lwip_started) {
        return 0;
    }
    a = dns_getserver((u8_t)n);
    return (a != NULL) ? ip4_addr_get_u32(ip_2_ip4(a)) : 0;
}

const char *net_addr_str(uint32_t addr) {
    static char str[IP4ADDR_STRLEN_MAX];
    ip4_addr_t a;

    ip4_addr_set_u32(&a, addr);
    return ip4addr_ntoa_r(&a, str, sizeof(str));
}

int net_addr_parse(const char *s, uint32_t *addr) {
    ip4_addr_t a;

    if ((s == NULL) || !ip4addr_aton(s, &a)) {
        return NET_EINVAL;
    }
    *addr = ip4_addr_get_u32(&a);
    return NET_OK;
}

/* DNS: the answer comes in a callback, to whichever lookup is waiting */
static struct {
    unsigned id;                /* the lookup waiting */
    int done;
    int found;
    uint32_t addr;
} dns_wait;

static void dns_found(const char *name, const ip_addr_t *ipaddr, void *arg) {
    (void)name;

    if ((unsigned)(uintptr_t)arg != dns_wait.id) {
        return;                 /* an old lookup, given up on */
    }
    dns_wait.done = 1;
    if (ipaddr != NULL) {
        dns_wait.found = 1;
        dns_wait.addr = ip4_addr_get_u32(ip_2_ip4(ipaddr));
    }
}

int net_resolve(const char *name, uint32_t *addr, uint32_t timeout_ms) {
    ip_addr_t a;
    uint32_t start;
    err_t e;

    if ((name == NULL) || (addr == NULL)) {
        return NET_EINVAL;
    }
    if (net_addr_parse(name, addr) == NET_OK) {
        return NET_OK;
    }
    if (link_state != LINK_UP) {
        return NET_ELINK;
    }

    dns_wait.id++;
    dns_wait.done = 0;
    dns_wait.found = 0;

    e = dns_gethostbyname(name, &a, dns_found, (void *)(uintptr_t)dns_wait.id);
    if (e == ERR_OK) {
        *addr = ip4_addr_get_u32(ip_2_ip4(&a));
        return NET_OK;
    }
    if (e != ERR_INPROGRESS) {
        return (e == ERR_MEM) ? NET_ENOMEM : NET_ENOTFOUND;
    }

    start = net_port_ms();
    while (!dns_wait.done) {
        net_poll();
        if (link_state != LINK_UP) {
            return NET_ELINK;
        }
        if (expired(start, timeout_ms)) {
            dns_wait.id++;      /* (its answer, if it comes, is ignored) */
            return NET_ETIMEDOUT;
        }
        net_port_idle();
    }

    if (!dns_wait.found) {
        return NET_ENOTFOUND;
    }
    *addr = dns_wait.addr;
    return NET_OK;
}

/* ------------------------------------------------------------------------ */
/* Ping                                                                     */
/* ------------------------------------------------------------------------ */

#define PING_ID     0x4d44      /* "MD" */
#define PING_MAX    1400

static struct {
    uint16_t seq;               /* the reply waited for */
    int got;
    uint8_t ttl;
} ping_wait;

static u8_t ping_recv(void *arg, struct raw_pcb *pcb, struct pbuf *p, const ip_addr_t *addr) {
    struct icmp_echo_hdr echo;
    struct ip_hdr iph;
    u16_t hlen;

    (void)arg;
    (void)pcb;
    (void)addr;

    /* A raw ICMP pcb gets the IP header too */
    if (pbuf_copy_partial(p, &iph, sizeof(iph), 0) != sizeof(iph)) {
        return 0;
    }
    hlen = (u16_t)(IPH_HL(&iph) * 4);
    if (pbuf_copy_partial(p, &echo, sizeof(echo), hlen) != sizeof(echo)) {
        return 0;
    }

    if ((echo.type == ICMP_ER) && (echo.id == lwip_htons(PING_ID)) &&
        (echo.seqno == lwip_htons(ping_wait.seq))) {
        ping_wait.got = 1;
        ping_wait.ttl = IPH_TTL(&iph);
        pbuf_free(p);
        return 1;               /* ours: eaten */
    }
    return 0;                   /* not ours: lwIP carries on with it */
}

int net_ping(uint32_t addr, uint16_t seq, uint16_t size, uint32_t timeout_ms,
             uint32_t *rtt_ms, uint8_t *ttl) {
    struct raw_pcb *pcb;
    struct pbuf *p;
    struct icmp_echo_hdr *echo;
    ip_addr_t dest;
    uint32_t start;
    int result;

    if (link_state != LINK_UP) {
        return NET_ELINK;
    }
    if (size > PING_MAX) {
        return NET_EINVAL;
    }

    pcb = raw_new(IP_PROTO_ICMP);
    if (pcb == NULL) {
        return NET_ENOMEM;
    }
    raw_recv(pcb, ping_recv, NULL);
    raw_bind(pcb, IP_ADDR_ANY);

    p = pbuf_alloc(PBUF_IP, (u16_t)(sizeof(struct icmp_echo_hdr) + size), PBUF_RAM);
    if (p == NULL) {
        raw_remove(pcb);
        return NET_ENOMEM;
    }
    echo = (struct icmp_echo_hdr *)p->payload;
    ICMPH_TYPE_SET(echo, ICMP_ECHO);
    ICMPH_CODE_SET(echo, 0);
    echo->chksum = 0;
    echo->id = lwip_htons(PING_ID);
    echo->seqno = lwip_htons(seq);
    for (uint16_t i = 0; i < size; i++) {
        ((uint8_t *)p->payload)[sizeof(struct icmp_echo_hdr) + i] = (uint8_t)i;
    }
    echo->chksum = inet_chksum(echo, p->len);

    ping_wait.seq = seq;
    ping_wait.got = 0;

    ip_addr_set_ip4_u32(&dest, addr);
    start = net_port_ms();
    raw_sendto(pcb, p, &dest);
    pbuf_free(p);

    result = NET_ETIMEDOUT;
    while (link_state == LINK_UP) {
        net_poll();
        if (ping_wait.got) {
            if (rtt_ms != NULL) {
                *rtt_ms = net_port_ms() - start;
            }
            if (ttl != NULL) {
                *ttl = ping_wait.ttl;
            }
            result = NET_OK;
            break;
        }
        if (expired(start, timeout_ms)) {
            break;
        }
        net_port_idle();
    }
    if (link_state != LINK_UP) {
        result = NET_ELINK;
    }

    raw_remove(pcb);
    return result;
}

/* ------------------------------------------------------------------------ */
/* TCP                                                                      */
/* ------------------------------------------------------------------------ */

struct net_sock {
    struct tcp_pcb *pcb;        /* NULL once lwIP's freed it */
    struct pbuf *rx;            /* arrived, not yet read */
    int connected;
    int peer_closed;            /* (after the data in rx) */
    int error;                  /* NET_E*, once it's gone wrong */
};

static int from_lwip(err_t e) {
    switch (e) {
        case ERR_OK:        return NET_OK;
        case ERR_MEM:       return NET_ENOMEM;
        case ERR_TIMEOUT:   return NET_ETIMEDOUT;
        case ERR_RST:       return NET_ERESET;
        case ERR_ABRT:      return NET_ERESET;
        case ERR_CLSD:      return NET_ECLOSED;
        case ERR_CONN:      return NET_ECLOSED;
        case ERR_RTE:       return NET_ELINK;
        case ERR_ARG:       return NET_EINVAL;
        default:            return NET_ERESET;
    }
}

static err_t tcp_connected_cb(void *arg, struct tcp_pcb *pcb, err_t e) {
    net_sock_t *s = (net_sock_t *)arg;

    (void)pcb;
    if (e == ERR_OK) {
        s->connected = 1;
    }
    else {
        s->error = from_lwip(e);
    }
    return ERR_OK;
}

static err_t tcp_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t e) {
    net_sock_t *s = (net_sock_t *)arg;

    (void)pcb;
    if (p == NULL) {
        s->peer_closed = 1;
        return ERR_OK;
    }
    if (e != ERR_OK) {
        pbuf_free(p);
        return ERR_OK;
    }
    /* Kept until read: the window opens again as net_recv() takes it */
    if (s->rx == NULL) {
        s->rx = p;
    }
    else {
        pbuf_cat(s->rx, p);
    }
    return ERR_OK;
}

static void tcp_err_cb(void *arg, err_t e) {
    net_sock_t *s = (net_sock_t *)arg;

    /* lwIP has freed the pcb already */
    s->pcb = NULL;
    if (!s->connected && (e == ERR_RST)) {
        s->error = NET_EREFUSED;
    }
    else {
        s->error = from_lwip(e);
    }
}

net_sock_t *net_connect(uint32_t addr, uint16_t port, uint32_t timeout_ms, int *err) {
    net_sock_t *s;
    ip_addr_t dest;
    uint32_t start;
    int dummy;
    err_t e;

    if (err == NULL) {
        err = &dummy;
    }
    if (link_state != LINK_UP) {
        *err = NET_ELINK;
        return NULL;
    }

    s = (net_sock_t *)calloc(1, sizeof(net_sock_t));
    if (s == NULL) {
        *err = NET_ENOMEM;
        return NULL;
    }
    s->pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (s->pcb == NULL) {
        free(s);
        *err = NET_ENOMEM;
        return NULL;
    }
    tcp_arg(s->pcb, s);
    tcp_recv(s->pcb, tcp_recv_cb);
    tcp_err(s->pcb, tcp_err_cb);

    ip_addr_set_ip4_u32(&dest, addr);
    e = tcp_connect(s->pcb, &dest, port, tcp_connected_cb);
    if (e != ERR_OK) {
        tcp_abort(s->pcb);
        free(s);
        *err = from_lwip(e);
        return NULL;
    }

    start = net_port_ms();
    while (!s->connected && (s->error == NET_OK)) {
        net_poll();
        if (link_state != LINK_UP) {
            s->error = NET_ELINK;
            break;
        }
        if (expired(start, timeout_ms)) {
            s->error = NET_ETIMEDOUT;
            break;
        }
        net_port_idle();
    }

    if (!s->connected) {
        *err = s->error;
        net_close(s);
        return NULL;
    }

    *err = NET_OK;
    return s;
}

net_sock_t *net_connect_host(const char *host, uint16_t port, uint32_t timeout_ms, int *err) {
    uint32_t addr;
    int dummy;
    int res;

    if (err == NULL) {
        err = &dummy;
    }
    res = net_resolve(host, &addr, timeout_ms);
    if (res != NET_OK) {
        *err = res;
        return NULL;
    }
    return net_connect(addr, port, timeout_ms, err);
}

int net_send(net_sock_t *s, const void *data, size_t len, uint32_t timeout_ms) {
    const uint8_t *p = (const uint8_t *)data;
    size_t sent = 0;
    uint32_t start = net_port_ms();

    if (s == NULL) {
        return NET_EINVAL;
    }

    while (sent < len) {
        u16_t room;
        size_t chunk;
        err_t e;

        if (s->error != NET_OK) {
            return (sent > 0) ? (int)sent : s->error;
        }
        if (s->pcb == NULL) {
            return (sent > 0) ? (int)sent : NET_ECLOSED;
        }

        room = tcp_sndbuf(s->pcb);
        if ((room == 0) || (tcp_sndqueuelen(s->pcb) >= TCP_SND_QUEUELEN)) {
            /* Wait for some to be acknowledged */
            net_poll();
            if (link_state != LINK_UP) {
                return (sent > 0) ? (int)sent : NET_ELINK;
            }
            if (expired(start, timeout_ms)) {
                return (sent > 0) ? (int)sent : NET_ETIMEDOUT;
            }
            net_port_idle();
            continue;
        }

        chunk = len - sent;
        if (chunk > room) {
            chunk = room;
        }
        e = tcp_write(s->pcb, p + sent, (u16_t)chunk, TCP_WRITE_FLAG_COPY);
        if (e == ERR_MEM) {
            tcp_output(s->pcb);
            net_poll();
            continue;           /* (the queue's full: once some's acknowledged) */
        }
        if (e != ERR_OK) {
            return (sent > 0) ? (int)sent : from_lwip(e);
        }
        sent += chunk;
        start = net_port_ms();  /* the time limit's for no progress */
    }

    if (s->pcb != NULL) {
        tcp_output(s->pcb);
    }
    net_poll();
    return (int)sent;
}

int net_recv(net_sock_t *s, void *buf, size_t len, uint32_t timeout_ms) {
    uint32_t start = net_port_ms();
    u16_t n;

    if (s == NULL) {
        return NET_EINVAL;
    }
    if (len == 0) {
        return 0;
    }

    while (s->rx == NULL) {
        if (s->peer_closed) {
            return 0;           /* the end */
        }
        if (s->error != NET_OK) {
            return s->error;
        }
        net_poll();
        if ((s->rx == NULL) && (link_state != LINK_UP)) {
            return NET_ELINK;
        }
        if ((s->rx == NULL) && expired(start, timeout_ms)) {
            return NET_ETIMEDOUT;
        }
        if (s->rx == NULL) {
            net_port_idle();
        }
    }

    if (len > 0xffff) {
        len = 0xffff;
    }
    n = pbuf_copy_partial(s->rx, buf, (u16_t)len, 0);
    s->rx = pbuf_free_header(s->rx, n);
    if (s->pcb != NULL) {
        tcp_recved(s->pcb, n);
    }
    return (int)n;
}

void net_close(net_sock_t *s) {
    if (s == NULL) {
        return;
    }
    if (s->pcb != NULL) {
        tcp_arg(s->pcb, NULL);
        tcp_recv(s->pcb, NULL);
        tcp_err(s->pcb, NULL);
        if (tcp_close(s->pcb) != ERR_OK) {
            tcp_abort(s->pcb);
        }
        s->pcb = NULL;
    }
    if (s->rx != NULL) {
        pbuf_free(s->rx);
    }
    free(s);
    net_poll();
}

/* ------------------------------------------------------------------------ */
/* UDP                                                                      */
/* ------------------------------------------------------------------------ */

#define UDP_QUEUE   4           /* datagrams kept until read; more are dropped */

struct net_udp {
    struct udp_pcb *pcb;
    struct {
        struct pbuf *p;
        uint32_t addr;
        uint16_t port;
    } queue[UDP_QUEUE];
    int head, count;
};

static void udp_recv_cb(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port) {
    net_udp_t *u = (net_udp_t *)arg;
    int slot;

    (void)pcb;
    if (u->count == UDP_QUEUE) {
        pbuf_free(p);           /* (UDP may lose datagrams anyway) */
        return;
    }
    slot = (u->head + u->count) % UDP_QUEUE;
    u->queue[slot].p = p;
    u->queue[slot].addr = ip4_addr_get_u32(ip_2_ip4(addr));
    u->queue[slot].port = port;
    u->count++;
}

net_udp_t *net_udp_open(uint16_t local_port, int *err) {
    net_udp_t *u;
    int dummy;

    if (err == NULL) {
        err = &dummy;
    }
    if (link_state != LINK_UP) {
        *err = NET_ELINK;
        return NULL;
    }
    u = (net_udp_t *)calloc(1, sizeof(net_udp_t));
    if (u == NULL) {
        *err = NET_ENOMEM;
        return NULL;
    }
    u->pcb = udp_new_ip_type(IPADDR_TYPE_V4);
    if (u->pcb == NULL) {
        free(u);
        *err = NET_ENOMEM;
        return NULL;
    }
    if (udp_bind(u->pcb, IP_ADDR_ANY, local_port) != ERR_OK) {
        udp_remove(u->pcb);
        free(u);
        *err = NET_EINVAL;
        return NULL;
    }
    udp_recv(u->pcb, udp_recv_cb, u);
    *err = NET_OK;
    return u;
}

int net_udp_sendto(net_udp_t *u, uint32_t addr, uint16_t port, const void *data, size_t len) {
    struct pbuf *p;
    ip_addr_t dest;
    err_t e;

    if ((u == NULL) || (len > NET_UDP_MAX)) {
        return NET_EINVAL;
    }
    if (link_state != LINK_UP) {
        return NET_ELINK;
    }
    p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)len, PBUF_RAM);
    if (p == NULL) {
        return NET_ENOMEM;
    }
    memcpy(p->payload, data, len);
    ip_addr_set_ip4_u32(&dest, addr);
    e = udp_sendto(u->pcb, p, &dest, port);
    pbuf_free(p);
    net_poll();
    return (e == ERR_OK) ? (int)len : from_lwip(e);
}

int net_udp_recvfrom(net_udp_t *u, void *buf, size_t len, uint32_t *addr, uint16_t *port,
                     uint32_t timeout_ms) {
    const uint32_t start = net_port_ms();
    struct pbuf *p;
    u16_t n;

    if (u == NULL) {
        return NET_EINVAL;
    }
    while (u->count == 0) {
        net_poll();
        if ((u->count == 0) && (link_state != LINK_UP)) {
            return NET_ELINK;
        }
        if ((u->count == 0) && expired(start, timeout_ms)) {
            return NET_ETIMEDOUT;
        }
        if (u->count == 0) {
            net_port_idle();
        }
    }

    p = u->queue[u->head].p;
    if (addr != NULL) {
        *addr = u->queue[u->head].addr;
    }
    if (port != NULL) {
        *port = u->queue[u->head].port;
    }
    u->head = (u->head + 1) % UDP_QUEUE;
    u->count--;

    if (len > 0xffff) {
        len = 0xffff;
    }
    n = pbuf_copy_partial(p, buf, (u16_t)len, 0);
    pbuf_free(p);
    return (int)n;
}

void net_udp_close(net_udp_t *u) {
    if (u == NULL) {
        return;
    }
    udp_remove(u->pcb);
    while (u->count > 0) {
        pbuf_free(u->queue[u->head].p);
        u->head = (u->head + 1) % UDP_QUEUE;
        u->count--;
    }
    free(u);
}

/* ------------------------------------------------------------------------ */

const char *net_strerror(int err) {
    switch (err) {
        case NET_OK:        return "no error";
        case NET_ETIMEDOUT: return "timed out";
        case NET_ELINK:     return "the PPP link isn't up";
        case NET_EBUSY:     return "the serial port is the console's";
        case NET_EINVAL:    return "invalid argument";
        case NET_ENOMEM:    return "out of network buffers";
        case NET_ENOTFOUND: return "host not found";
        case NET_EREFUSED:  return "connection refused";
        case NET_ERESET:    return "connection reset";
        case NET_ECLOSED:   return "connection closed";
        case NET_EPPP:      return "PPP negotiation failed";
        default:            return "unknown error";
    }
}
