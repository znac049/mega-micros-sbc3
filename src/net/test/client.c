/*
 * The test itself: libnet, as a Mega-DOS program uses it, against server.c.
 * Exits 0 if everything worked.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"

#ifdef NET_TEST_STATS           /* (make client-stats: lwIP's counters at the end) */
#include "lwip/stats.h"
#endif

static int failures;

#define CHECK(cond, ...) do {                       \
        if (cond) { printf("  ok    "); }           \
        else { printf("  FAIL  "); failures++; }    \
        printf(__VA_ARGS__);                        \
        printf("\n");                               \
    } while (0)

static void echo_test(size_t total) {
    static uint8_t out[65536], in[65536];
    net_sock_t *s;
    size_t sent = 0, got = 0;
    int err;

    for (size_t i = 0; i < total; i++) {
        out[i] = (uint8_t)((i * 7) + (i >> 8));
    }

    s = net_connect_host("echo.test", 7, 10000, &err);
    CHECK(s != NULL, "connect echo.test:7 (%s)", net_strerror(err));
    if (s == NULL) {
        return;
    }

    /* Send in pieces, reading back as we go, as a real program would */
    while (got < total) {
        if (sent < total) {
            size_t chunk = total - sent;
            int n;

            if (chunk > 700) {
                chunk = 700;
            }
            n = net_send(s, out + sent, chunk, 30000);
            if (n < 0) {
                CHECK(0, "send: %s", net_strerror(n));
                break;
            }
            sent += (size_t)n;
        }
        {
            int n = net_recv(s, in + got, total - got, (sent < total) ? 1 : 30000);

            if ((n == NET_ETIMEDOUT) && (sent < total)) {
                continue;
            }
            if (n <= 0) {
                CHECK(0, "recv after %u bytes: %s", (unsigned)got, (n == 0) ? "closed" : net_strerror(n));
                break;
            }
            got += (size_t)n;
        }
    }
    CHECK((got == total) && (memcmp(in, out, total) == 0), "%u bytes echoed back intact", (unsigned)total);
    net_close(s);
}

int main(void) {
    net_config_t cfg = NET_CONFIG_DEFAULT;
    uint32_t addr, rtt;
    uint8_t ttl;
    net_sock_t *s;
    int res, err;

    setvbuf(stdout, NULL, _IOLBF, 0);
    cfg.verbose = 1;

    res = net_up(&cfg);
    CHECK(res == NET_OK, "net_up (%s)", net_strerror(res));
    if (res != NET_OK) {
        return 1;
    }

    CHECK(strcmp(net_addr_str(net_local_addr()), "10.42.0.2") == 0, "local address %s", net_addr_str(net_local_addr()));
    CHECK(strcmp(net_addr_str(net_peer_addr()), "10.42.0.1") == 0, "peer address %s", net_addr_str(net_peer_addr()));
    CHECK(strcmp(net_addr_str(net_dns_server(0)), "10.42.0.1") == 0, "DNS server %s", net_addr_str(net_dns_server(0)));

    net_addr_parse("10.42.0.1", &addr);
    for (uint16_t seq = 1; seq <= 3; seq++) {
        res = net_ping(addr, seq, 56, 3000, &rtt, &ttl);
        CHECK(res == NET_OK, "ping 10.42.0.1 seq %u: %s, %ums, ttl %u", seq, net_strerror(res), (unsigned)rtt, ttl);
    }
    /* (A corrupted packet is lost, not resent: on a noisy line, try again) */
    for (uint16_t seq = 10; seq < 16; seq++) {
        res = net_ping(addr, seq, 1400, 5000, &rtt, &ttl);
        if (res == NET_OK) {
            break;
        }
    }
    CHECK(res == NET_OK, "ping 1400 bytes: %s, %ums", net_strerror(res), (unsigned)rtt);
    net_addr_parse("10.42.0.99", &addr);
    res = net_ping(addr, 5, 56, 1500, &rtt, &ttl);
    CHECK(res == NET_ETIMEDOUT, "ping nobody times out (%s)", net_strerror(res));

    res = net_resolve("echo.test", &addr, 5000);
    CHECK((res == NET_OK) && (strcmp(net_addr_str(addr), "10.42.0.1") == 0), "resolve echo.test: %s %s",
          net_strerror(res), (res == NET_OK) ? net_addr_str(addr) : "");
    res = net_resolve("nosuch.test", &addr, 5000);
    CHECK(res == NET_ENOTFOUND, "resolve nosuch.test: %s", net_strerror(res));

    echo_test(100);
    echo_test(20000);

    s = net_connect_host("echo.test", 9, 5000, &err);
    CHECK((s == NULL) && (err == NET_EREFUSED), "connect to a closed port: %s", net_strerror(err));

    net_down();
    CHECK(!net_is_up(), "net_down");

    /* And again, as the next program would */
    res = net_up(&cfg);
    CHECK(res == NET_OK, "net_up again (%s)", net_strerror(res));
    net_addr_parse("10.42.0.1", &addr);
    res = net_ping(addr, 1, 56, 3000, &rtt, &ttl);
    CHECK(res == NET_OK, "ping after reconnecting: %s", net_strerror(res));
    net_down();

#ifdef NET_TEST_STATS
    stats_display();
#endif
    printf("%s: %d failure%s\n", failures ? "FAILED" : "PASSED", failures, (failures == 1) ? "" : "s");
    return failures ? 1 : 0;
}
