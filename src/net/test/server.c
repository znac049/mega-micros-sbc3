/*
 * The test's other end: a PPP server, as the WT32-ETH01 router is (lwIP,
 * no authentication, 10.42.0.1 here and 10.42.0.2 for the client, which
 * it's told to use 10.42.0.1 for DNS), with things to test against:
 *
 *   TCP port 7     echo
 *   TCP port 80    HTTP (see "HTTP" below)
 *   UDP port 53    DNS: any name ending ".test" is 10.42.0.1, except
 *                  "nosuch.test", which doesn't exist
 *   UDP port 123   NTP: the host's own clock
 *   ICMP           lwIP answers pings itself
 *
 * Its "serial port" is the file descriptor in NET_TEST_FD (run.py).
 */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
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
#include <sys/time.h>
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

/* ---- NTP: the host's clock ---- */
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void ntp_now(uint8_t *p) {
    struct timespec ts;

    clock_gettime(CLOCK_REALTIME, &ts);
    put32(p, (uint32_t)(ts.tv_sec + 2208988800u));
    put32(p + 4, (uint32_t)(((uint64_t)ts.tv_nsec << 32) / 1000000000u));
}

static void ntp_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port) {
    uint8_t q[48], r[48];
    struct pbuf *out_p;

    (void)arg;
    if (pbuf_copy_partial(p, q, sizeof(q), 0) != sizeof(q)) {
        pbuf_free(p);
        return;
    }
    pbuf_free(p);
    memset(r, 0, sizeof(r));
    r[0] = (0 << 6) | (4 << 3) | 4;     /* version 4, server */
    r[1] = 2;                           /* stratum */
    memcpy(r + 24, q + 40, 8);          /* originate: their transmit time */
    ntp_now(r + 32);                    /* receive */
    usleep(20000);                      /* (a slow server: 20ms between them) */
    ntp_now(r + 40);                    /* transmit */
    printf("server: NTP answered\n");
    out_p = pbuf_alloc(PBUF_TRANSPORT, sizeof(r), PBUF_RAM);
    if (out_p != NULL) {
        memcpy(out_p->payload, r, sizeof(r));
        udp_sendto(pcb, out_p, addr, port);
        pbuf_free(out_p);
    }
}

/*
 * ---- HTTP ----
 *   /small         "hello, world\n", with a Content-Length
 *   /big           50000 bytes of test_byte(), with a Content-Length
 *   /chunked       30000 bytes, chunked, in chunks of 1 to 3000 bytes
 *   /eof           10000 bytes, no length: to the end of the connection
 *   /redirect      302 to /small
 *   /redirect-abs  301 to http://www.test/big
 *   /loop          302 to /loop, for ever
 *   anything else  404
 */
static uint8_t test_byte(uint32_t i) {
    return (uint8_t)((i * 13) + (i >> 9));
}

typedef struct {
    char req[1024];
    size_t req_len;
    int answering;
    char head[256];             /* the headers, then (chunked) each chunk's size line */
    size_t head_len, head_sent;
    uint32_t body_len, body_sent;
    int chunked, eof_style;
    uint32_t chunk_left;        /* (chunked) of the chunk being sent */
    unsigned chunk_no;
    const char *text;           /* a body that's text, not test_byte() */
    int closing;
} http_t;

static void http_push(struct tcp_pcb *pcb, http_t *h) {
    while (!h->closing) {
        u16_t room = tcp_sndbuf(pcb);
        uint8_t buf[512];
        size_t n;

        if ((room == 0) || (tcp_sndqueuelen(pcb) >= TCP_SND_QUEUELEN - 2)) {
            break;
        }
        if (h->head_sent < h->head_len) {
            n = h->head_len - h->head_sent;
            if (n > room) n = room;
            tcp_write(pcb, h->head + h->head_sent, (u16_t)n, TCP_WRITE_FLAG_COPY);
            h->head_sent += n;
            continue;
        }
        if (h->body_sent == h->body_len) {
            if (h->chunked) {
                if (room < 5) break;
                tcp_write(pcb, (h->chunk_no > 0) ? "\r\n0\r\n\r\n" : "0\r\n\r\n",
                          (h->chunk_no > 0) ? 7 : 5, TCP_WRITE_FLAG_COPY);
            }
            tcp_output(pcb);
            tcp_close(pcb);
            h->closing = 1;
            free(h);
            tcp_arg(pcb, NULL);
            return;
        }
        if (h->chunked && (h->chunk_left == 0)) {
            /* The next chunk's size line (after the last one's "\r\n") */
            uint32_t size = 1 + ((h->chunk_no * 997) % 3000);

            if (size > h->body_len - h->body_sent) size = h->body_len - h->body_sent;
            h->head_len = (size_t)snprintf(h->head, sizeof(h->head), "%s%x\r\n",
                                           (h->chunk_no > 0) ? "\r\n" : "", (unsigned)size);
            h->head_sent = 0;
            h->chunk_left = size;
            h->chunk_no++;
            continue;
        }
        n = h->body_len - h->body_sent;
        if (h->chunked && (n > h->chunk_left)) n = h->chunk_left;
        if (n > sizeof(buf)) n = sizeof(buf);
        if (n > room) n = room;
        for (size_t i = 0; i < n; i++) {
            buf[i] = h->text ? (uint8_t)h->text[h->body_sent + i] : test_byte(h->body_sent + (uint32_t)i);
        }
        tcp_write(pcb, buf, (u16_t)n, TCP_WRITE_FLAG_COPY);
        h->body_sent += (uint32_t)n;
        if (h->chunked) h->chunk_left -= (uint32_t)n;
    }
    tcp_output(pcb);
}

static err_t http_sent(void *arg, struct tcp_pcb *pcb, u16_t len) {
    (void)len;
    if (arg != NULL) {
        http_push(pcb, (http_t *)arg);
    }
    return ERR_OK;
}

static void http_answer(http_t *h) {
    static const char hello[] = "hello, world\n";
    char path[256] = "";
    const char *status = "200 OK", *location = NULL;

    sscanf(h->req, "GET %255s", path);
    printf("server: HTTP GET %s\n", path);
    h->answering = 1;
    if (strcmp(path, "/small") == 0) {
        h->text = hello;
        h->body_len = sizeof(hello) - 1;
    }
    else if (strcmp(path, "/big") == 0) {
        h->body_len = 50000;
    }
    else if (strcmp(path, "/chunked") == 0) {
        h->body_len = 30000;
        h->chunked = 1;
    }
    else if (strcmp(path, "/eof") == 0) {
        h->body_len = 10000;
        h->eof_style = 1;
    }
    else if (strcmp(path, "/redirect") == 0) {
        status = "302 Found";
        location = "/small";
    }
    else if (strcmp(path, "/redirect-abs") == 0) {
        status = "301 Moved Permanently";
        location = "http://www.test/big";
    }
    else if (strcmp(path, "/loop") == 0) {
        status = "302 Found";
        location = "/loop";
    }
    else {
        status = "404 Not Found";
    }

    if (location != NULL) {
        h->head_len = (size_t)snprintf(h->head, sizeof(h->head),
            "HTTP/1.1 %s\r\nLocation: %s\r\nContent-Length: 0\r\n\r\n", status, location);
    }
    else if (strncmp(status, "404", 3) == 0) {
        h->text = "not here\n";
        h->body_len = 9;
        h->head_len = (size_t)snprintf(h->head, sizeof(h->head),
            "HTTP/1.1 %s\r\nContent-Length: 9\r\n\r\n", status);
    }
    else if (h->chunked) {
        h->head_len = (size_t)snprintf(h->head, sizeof(h->head),
            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nServer: test\r\n\r\n");
    }
    else if (h->eof_style) {
        h->head_len = (size_t)snprintf(h->head, sizeof(h->head), "HTTP/1.0 200 OK\r\n\r\n");
    }
    else {
        h->head_len = (size_t)snprintf(h->head, sizeof(h->head),
            "HTTP/1.1 200 OK\r\nContent-Length: %u\r\nContent-Type: application/octet-stream\r\n\r\n",
            (unsigned)h->body_len);
    }
}

static err_t http_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    http_t *h = (http_t *)arg;

    (void)err;
    if (p == NULL) {
        if (h != NULL && !h->answering) {
            free(h);
            tcp_arg(pcb, NULL);
            tcp_close(pcb);
        }
        return ERR_OK;
    }
    /* Taken first: closing with data not taken would reset the connection */
    tcp_recved(pcb, p->tot_len);
    if (h != NULL && !h->answering) {
        size_t n = pbuf_copy_partial(p, h->req + h->req_len, (u16_t)(sizeof(h->req) - 1 - h->req_len), 0);

        h->req_len += n;
        h->req[h->req_len] = '\0';
        pbuf_free(p);
        if (strstr(h->req, "\r\n\r\n") != NULL) {
            http_answer(h);
            http_push(pcb, h);
        }
        return ERR_OK;
    }
    pbuf_free(p);
    return ERR_OK;
}

static err_t http_accept(void *arg, struct tcp_pcb *pcb, err_t err) {
    http_t *h = calloc(1, sizeof(http_t));

    (void)arg;
    (void)err;
    tcp_arg(pcb, h);
    tcp_recv(pcb, http_recv);
    tcp_sent(pcb, http_sent);
    return ERR_OK;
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

    {
        struct tcp_pcb *http = tcp_new();
        struct udp_pcb *ntp = udp_new();

        tcp_bind(http, IP_ADDR_ANY, 80);
        http = tcp_listen(http);
        tcp_accept(http, http_accept);
        udp_bind(ntp, IP_ADDR_ANY, 123);
        udp_recv(ntp, ntp_recv, NULL);
    }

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
