/*
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

/*
 * ping - send ICMP echo requests over the PPP link (libnet), and time the
 * replies.
 *
 *   ping [-c count] [-s size] [-i ms] [-W ms] [-b baud] [-p port] [-v] host
 *
 * Brings the link up on SER1 (to the WT32-ETH01 PPP router), pings, and
 * takes the link down again. Ctrl-C or Esc on the console stops it early.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <bios.h>
#include <extras.h>

#include <net.h>

#define CONSOLE_PORT    0

static void usage(void) {
    printf("usage: ping [-c count] [-s size] [-i interval_ms] [-W timeout_ms]\n"
           "            [-b baud] [-p port] [-v] <host>\n"
           "  -c  how many to send (default 4; 0: until stopped)\n"
           "  -s  data bytes in each (default 56, up to 1400)\n"
           "  -i  time between them (default 1000)\n"
           "  -W  how long to wait for each reply (default 2000)\n"
           "  -b  the serial port's speed (default 115200; 0 leaves it)\n"
           "  -p  1 for SER1 (the default), 2 for SER2\n"
           "  -v  show the link coming up\n"
           "Ctrl-C or Esc stops it.\n");
}

/* Ctrl-C or Esc on the console? */
static int stopped(void) {
    while (syscall(BIOS_CHAR_AVAILABLE, CONSOLE_PORT, 0, 0) > 0) {
        const int c = syscall(BIOS_GETCHAR, CONSOLE_PORT, 0, 0) & 0xff;

        if ((c == 3) || (c == 27)) {
            return 1;
        }
    }
    return 0;
}

int main(int argc, char *argv[]) {
    net_config_t cfg = NET_CONFIG_DEFAULT;
    long count = 4, size = 56, interval = 1000, wait = 2000;
    const char *host;
    uint32_t addr;
    long sent = 0, received = 0;
    uint32_t rtt_min = 0xffffffffu, rtt_max = 0, rtt_total = 0;
    int opt, res;

    while ((opt = getopt(argc, argv, "c:s:i:W:b:p:v")) != -1) {
        switch (opt) {
            case 'c': count = atol(optarg); break;
            case 's': size = atol(optarg); break;
            case 'i': interval = atol(optarg); break;
            case 'W': wait = atol(optarg); break;
            case 'b': cfg.baud = (uint32_t)atol(optarg); break;
            case 'p': cfg.port = atoi(optarg) - 1; break;
            case 'v': cfg.verbose = 1; break;
            default:
                usage();
                return 2;
        }
    }
    if ((optind != argc - 1) || (count < 0) || (size < 0) || (size > 1400) ||
        (interval < 0) || (wait <= 0) || (cfg.port < 0) || (cfg.port > 1)) {
        usage();
        return 2;
    }
    host = argv[optind];

    res = net_up(&cfg);
    if (res != NET_OK) {
        printf("ping: can't bring the link up on SER%d: %s\n", cfg.port + 1, net_strerror(res));
        if (res == NET_EBUSY) {
            printf("(The console's on it: move the console to the screen and keyboard.)\n");
        }
        return 1;
    }

    res = net_resolve(host, &addr, 10000);
    if (res != NET_OK) {
        printf("ping: %s: %s\n", host, net_strerror(res));
        net_down();
        return 1;
    }

    printf("PING %s (%s): %ld data bytes\n", host, net_addr_str(addr), size);

    for (long seq = 1; (count == 0) || (seq <= count); seq++) {
        const uint32_t start = ticks();
        uint32_t rtt;
        uint8_t ttl;

        if (stopped()) {
            break;
        }

        res = net_ping(addr, (uint16_t)seq, (uint16_t)size, (uint32_t)wait, &rtt, &ttl);
        sent++;
        if (res == NET_OK) {
            received++;
            rtt_total += rtt;
            if (rtt < rtt_min) {
                rtt_min = rtt;
            }
            if (rtt > rtt_max) {
                rtt_max = rtt;
            }
            printf("%ld bytes from %s: icmp_seq=%ld ttl=%u time=%lu ms\n",
                   size + 8, net_addr_str(addr), seq, ttl, (unsigned long)rtt);
        }
        else if (res == NET_ETIMEDOUT) {
            printf("no reply to icmp_seq=%ld\n", seq);
        }
        else {
            printf("ping: %s\n", net_strerror(res));
            break;
        }

        // The rest of the interval, keeping the link going
        if ((count == 0) || (seq < count)) {
            while ((uint32_t)(ticks() - start) < (uint32_t)interval) {
                net_poll();
                if (stopped()) {
                    count = seq;    // (no more)
                    break;
                }
            }
        }
    }

    printf("--- %s ping statistics ---\n", host);
    printf("%ld packets transmitted, %ld received, %ld%% packet loss\n",
           sent, received, (sent > 0) ? ((sent - received) * 100) / sent : 0);
    if (received > 0) {
        printf("round-trip min/avg/max = %lu/%lu/%lu ms\n", (unsigned long)rtt_min,
               (unsigned long)(rtt_total / (uint32_t)received), (unsigned long)rtt_max);
    }

    net_down();
    return (received > 0) ? 0 : 1;
}
