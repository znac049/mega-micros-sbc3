/*
 * The test's other end: a PPP server, as the WT32-ETH01 router is (lwIP,
 * no authentication, 10.42.0.1 here and 10.42.0.2 for the client, which
 * it's told to use 10.42.0.1 for DNS), with things to test against:
 *
 *   TCP port 7     echo
 *   UDP port 53    DNS: any name ending ".test" is 10.42.0.1, except
 *                  "nosuch.test", which doesn't exist
 *   ICMP           lwIP answers pings itself
 *
 * Its "serial port" is the file descriptor in NET_TEST_FD (run.py).
 */
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <errno.h>

#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/ip4_addr.h"
#include "netif/ppp/pppos.h"

static int fd;
static ppp_pcb *ppp;
static struct netif ppp_netif;

/* ---- lwIP's needs ---- */
u32_t sys_now(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32_t)((ts.tv_sec * 1000) + (ts.tv_nsec / 1000000));
}

u32_t sys_jiffies(void) {
    return sys_now();
}

uint32_t net_port_rand(void) {
    return ((uint32_t)rand() << 16) ^ (uint32_t)rand();
}

void net_port_diag(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

void net_port_assert(const char *msg, const char *file, int line) {
    printf("server lwIP: %s (%s:%d)\n", msg, file, line);
    abort();
}

/* ---- PPP ---- */
static u32_t out(ppp_pcb *pcb, const void *data, u32_t len, void *ctx) {
    const uint8_t *p = data;
    u32_t left = len;

    (void)pcb;
    (void)ctx;
    while (left > 0) {
        ssize_t n = write(fd, p, left);

        if (n < 0) {
            if ((errno == EAGAIN) || (errno == EINTR)) {
                usleep(1000);
                continue;
            }
            return 0;
        }
        p += n;
        left -= (u32_t)n;
    }
    return len;
}

static void status(ppp_pcb *pcb, int err, void *ctx) {
    (void)pcb;
    (void)ctx;
    if (err == PPPERR_NONE) {
        printf("server: PPP up\n");
    }
    else {
        printf("server: PPP down (%d), listening again\n", err);
        ppp_listen(ppp);
    }
    fflush(stdout);
}

/* ---- TCP echo, holding off when it can't send (refused data comes back) ---- */
static err_t echo_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    (void)arg;
    (void)err;
    if (p == NULL) {
        tcp_close(pcb);
        return ERR_OK;
    }
    if (tcp_sndbuf(pcb) < p->tot_len) {
        return ERR_MEM;                 /* lwIP keeps it and offers it again */
    }
    for (struct pbuf *q = p; q != NULL; q = q->next) {
        tcp_write(pcb, q->payload, q->len, TCP_WRITE_FLAG_COPY);
    }
    tcp_output(pcb);
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static err_t echo_accept(void *arg, struct tcp_pcb *pcb, err_t err) {
    (void)arg;
    (void)err;
    tcp_recv(pcb, echo_recv);
    return ERR_OK;
}

/* ---- DNS ---- */
static void dns_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port) {
    uint8_t q[512];
    uint8_t r[600];
    char name[256];
    size_t n = 0, i = 12, len;
    int nx;
    struct pbuf *out_p;

    (void)arg;
    len = pbuf_copy_partial(p, q, sizeof(q), 0);
    pbuf_free(p);
    if (len < 17) {
        return;
    }

    /* The question's name */
    while ((i < len) && (q[i] != 0)) {
        size_t l = q[i++];

        if (n > 0) {
            name[n++] = '.';
        }
        while ((l-- > 0) && (i < len) && (n < sizeof(name) - 1)) {
            name[n++] = (char)q[i++];
        }
    }
    name[n] = '\0';
    i += 1 + 4;                         /* the 0, type, class */
    if (i > len) {
        return;
    }

    nx = (n < 5) || (strcmp(name + n - 5, ".test") != 0) || (strcmp(name, "nosuch.test") == 0);
    printf("server: DNS %s -> %s\n", name, nx ? "no such name" : "10.42.0.1");
    fflush(stdout);

    memcpy(r, q, i);
    r[2] = 0x81;                        /* a response; recursion wanted */
    r[3] = nx ? 0x83 : 0x80;            /* recursion available; NXDOMAIN or not */
    r[6] = 0;
    r[7] = nx ? 0 : 1;                  /* answers */
    r[8] = r[9] = r[10] = r[11] = 0;
    if (!nx) {
        const uint8_t ans[] = { 0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 10, 42, 0, 1 };

        memcpy(r + i, ans, sizeof(ans));
        i += sizeof(ans);
    }

    out_p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)i, PBUF_RAM);
    if (out_p != NULL) {
        memcpy(out_p->payload, r, i);
        udp_sendto(pcb, out_p, addr, port);
        pbuf_free(out_p);
    }
}

int main(void) {
    const char *s = getenv("NET_TEST_FD");
    ip4_addr_t a;
    struct tcp_pcb *echo;
    struct udp_pcb *dns;
    uint8_t buf[256];

    if (s == NULL) {
        fprintf(stderr, "server: NET_TEST_FD isn't set\n");
        return 1;
    }
    fd = atoi(s);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    setvbuf(stdout, NULL, _IOLBF, 0);

    lwip_init();

    ppp = pppos_create(&ppp_netif, out, status, NULL);
    IP4_ADDR(&a, 10, 42, 0, 1);
    ppp_set_ipcp_ouraddr(ppp, &a);
    ppp_set_ipcp_dnsaddr(ppp, 0, &a);
    IP4_ADDR(&a, 10, 42, 0, 2);
    ppp_set_ipcp_hisaddr(ppp, &a);
    ppp_set_auth(ppp, PPPAUTHTYPE_NONE, NULL, NULL);
    ppp_set_auth_required(ppp, 0);
    ppp_listen(ppp);

    echo = tcp_new();
    tcp_bind(echo, IP_ADDR_ANY, 7);
    echo = tcp_listen(echo);
    tcp_accept(echo, echo_accept);

    dns = udp_new();
    udp_bind(dns, IP_ADDR_ANY, 53);
    udp_recv(dns, dns_recv, NULL);

    printf("server: listening\n");
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));

        if (n == 0) {
            break;                      /* the other end's gone */
        }
        if (n > 0) {
            pppos_input(ppp, buf, (int)n);
        }
        sys_check_timeouts();
        if (n < 0) {
            usleep(200);
        }
    }
    printf("server: done\n");
    return 0;
}
