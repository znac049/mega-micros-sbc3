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
 * ntp - set the RTC from an NTP server, over the PPP link (libnet)
 *
 *   ntp [-n] [-q] [-o offset] [-b baud] [-p port] [-v] [server]
 *
 * Asks the server (pool.ntp.org by default) the time, works out the time
 * now from its answer and how long the answer took to come back, and sets
 * the DS1307 just as the next second begins (BIOS_SET_TIME): the DS1307
 * starts its second again when it's set, so the clock's right to within a
 * few milliseconds, not just to the second.
 *
 * The RTC keeps UTC unless -o says otherwise: Mega-DOS's file times
 * (BIOS_TIME) take what the RTC says as UTC.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <bios.h>
#include <extras.h>

#include <net.h>

#define NTP_PORT        123
#define NTP_TO_UNIX     2208988800u     /* 1900 to 1970, in seconds */
#define TRIES           4
#define REPLY_WAIT_MS   2000

static void usage(void) {
    printf("usage: ntp [-n] [-q] [-o offset] [-b baud] [-p port] [-v] [server]\n"
           "  server  the NTP server (default pool.ntp.org)\n"
           "  -n      don't set the clock: just show the time, and how far out it is\n"
           "  -q      quiet: say nothing unless something's wrong\n"
           "  -o      the RTC's offset from UTC, as [+|-]hh[:mm] (default 0: UTC)\n"
           "  -b      the serial port's speed (default 115200; 0 leaves it)\n"
           "  -p      1 for SER1 (the default), 2 for SER2\n"
           "  -v      show the link coming up\n");
}

static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* An NTP timestamp (seconds since 1900, 32 bits of fraction) as Unix ms */
static int64_t ntp_to_ms(const uint8_t *p) {
    uint64_t secs = get32(p);
    const uint32_t frac = get32(p + 4);

    /* Era 1 starts in 2036: a small count of seconds is after it */
    if (secs < 0x80000000u) {
        secs += 0x100000000ull;
    }
    return (int64_t)((secs - NTP_TO_UNIX) * 1000u) + (int64_t)(((uint64_t)frac * 1000u) >> 32);
}

/* "[+|-]hh[:mm]" to seconds; 0 and *ok = 0 if it isn't one */
static long parse_offset(const char *s, int *ok) {
    long sign = 1, h, m = 0;
    char *end;

    *ok = 0;
    if ((*s == '+') || (*s == '-')) {
        sign = (*s == '-') ? -1 : 1;
        s++;
    }
    h = strtol(s, &end, 10);
    if ((end == s) || (h > 14)) {
        return 0;
    }
    if (*end == ':') {
        s = end + 1;
        m = strtol(s, &end, 10);
        if ((end == s) || (m > 59)) {
            return 0;
        }
    }
    if (*end != '\0') {
        return 0;
    }
    *ok = 1;
    return sign * ((h * 3600) + (m * 60));
}

static void show_time(const char *label, int64_t unix_ms) {
    const time_t t = (time_t)(unix_ms / 1000);
    struct tm *tm = gmtime(&t);

    if (tm == NULL) {
        printf("%s: ?\n", label);
        return;
    }
    printf("%s: %04d-%02d-%02d %02d:%02d:%02d.%03d\n", label, tm->tm_year + 1900, tm->tm_mon + 1,
           tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, (int)(unix_ms % 1000));
}

int main(int argc, char *argv[]) {
    net_config_t cfg = NET_CONFIG_DEFAULT;
    const char *server = "pool.ntp.org";
    int set = 1, quiet = 0;
    long offset = 0;
    uint32_t addr;
    net_udp_t *u;
    uint8_t req[48], rep[68];
    int64_t now_ms = 0;
    uint32_t now_tick = 0, rtt = 0;
    int opt, res, ok, got = 0;
    uint8_t stratum = 0;

    while ((opt = getopt(argc, argv, "nqo:b:p:v")) != -1) {
        switch (opt) {
            case 'n': set = 0; break;
            case 'q': quiet = 1; break;
            case 'o':
                offset = parse_offset(optarg, &ok);
                if (!ok) {
                    printf("ntp: '%s' isn't an offset like +1 or -5:30\n", optarg);
                    return 2;
                }
                break;
            case 'b': cfg.baud = (uint32_t)atol(optarg); break;
            case 'p': cfg.port = atoi(optarg) - 1; break;
            case 'v': cfg.verbose = 1; break;
            default:
                usage();
                return 2;
        }
    }
    if ((optind < argc - 1) || (cfg.port < 0) || (cfg.port > 1)) {
        usage();
        return 2;
    }
    if (optind == argc - 1) {
        server = argv[optind];
    }

    res = net_up(&cfg);
    if (res != NET_OK) {
        printf("ntp: can't bring the link up on SER%d: %s\n", cfg.port + 1, net_strerror(res));
        if (res == NET_EBUSY) {
            printf("(The console's on it: move the console to the screen and keyboard.)\n");
        }
        return 1;
    }

    res = net_resolve(server, &addr, 10000);
    if (res != NET_OK) {
        printf("ntp: %s: %s\n", server, net_strerror(res));
        net_down();
        return 1;
    }

    u = net_udp_open(0, &res);
    if (u == NULL) {
        printf("ntp: %s\n", net_strerror(res));
        net_down();
        return 1;
    }

    for (int attempt = 0; (attempt < TRIES) && !got; attempt++) {
        const uint32_t cookie = (uint32_t)rand() ^ ticks();
        uint32_t sent, from;
        uint16_t port;
        int n;

        memset(req, 0, sizeof(req));
        req[0] = (0 << 6) | (4 << 3) | 3;       /* no warning, version 4, client */
        put32(&req[40], cookie);                /* our "transmit time", to match */
        put32(&req[44], ~cookie);

        sent = ticks();
        if (net_udp_sendto(u, addr, NTP_PORT, req, sizeof(req)) < 0) {
            break;
        }

        while ((n = net_udp_recvfrom(u, rep, sizeof(rep), &from, &port, REPLY_WAIT_MS)) >= 0) {
            const uint32_t back = ticks();
            int64_t t2, t3, delay;

            if ((n < 48) || (from != addr) || (port != NTP_PORT) || ((rep[0] & 7) != 4) ||
                (get32(&rep[24]) != cookie) || (get32(&rep[28]) != ~cookie)) {
                continue;               /* not the answer to this one */
            }
            stratum = rep[1];
            if ((stratum == 0) || ((rep[0] >> 6) == 3)) {
                printf("ntp: %s won't say (it isn't synchronised, or it's turned us away)\n", server);
                break;
            }

            /* Its receive and send times; the network's share of the round trip */
            t2 = ntp_to_ms(&rep[32]);
            t3 = ntp_to_ms(&rep[40]);
            rtt = back - sent;
            delay = (int64_t)rtt - (t3 - t2);
            if (delay < 0) {
                delay = 0;
            }
            now_ms = t3 + (delay / 2);          /* the time when the answer arrived */
            now_tick = back;
            got = 1;
            break;
        }
        if (!got && !quiet && (attempt < TRIES - 1)) {
            printf("ntp: no answer from %s, trying again\n", net_addr_str(addr));
        }
    }

    net_udp_close(u);

    if (!got) {
        printf("ntp: no answer from %s (%s)\n", server, net_addr_str(addr));
        net_down();
        return 1;
    }

    if (!quiet) {
        printf("%s (%s), stratum %u, %lu ms there and back\n", server, net_addr_str(addr),
               stratum, (unsigned long)rtt);
    }

    {
        const int64_t rtc_ms = (int64_t)syscall(BIOS_TIME, 0, 0, 0) * 1000;
        int64_t utc_ms = now_ms + (int64_t)(uint32_t)(ticks() - now_tick);
        const int64_t local_ms = utc_ms + ((int64_t)offset * 1000);

        if (!quiet) {
            show_time("UTC", utc_ms);
            if (offset != 0) {
                show_time("RTC time", local_ms);
            }
            if (rtc_ms > 0) {
                /* (The RTC only says which second it's in: +/- 1s) */
                const long diff = (long)((rtc_ms - (local_ms - (local_ms % 1000))) / 1000);

                printf("The RTC was %s", (diff == 0) ? "right (to the second)" : "");
                if (diff != 0) {
                    printf("%ld second%s %s", (diff < 0) ? -diff : diff,
                           ((diff == 1) || (diff == -1)) ? "" : "s", (diff < 0) ? "slow" : "fast");
                }
                printf("\n");
            }
            else {
                printf("The RTC wasn't set\n");
            }
        }

        if (set) {
            /* The next whole second; set the RTC as it begins */
            const int64_t next_ms = (local_ms - (local_ms % 1000)) + 1000;
            const uint32_t wait = (uint32_t)(next_ms - local_ms);
            const uint32_t start = ticks();

            while ((uint32_t)(ticks() - start) < wait) {
                net_poll();
            }
            if (syscall(BIOS_SET_TIME, (int)(uint32_t)(next_ms / 1000), 0, 0) != 0) {
                printf("ntp: couldn't set the RTC (is there one?)\n");
                net_down();
                return 1;
            }
            if (!quiet) {
                printf("RTC set\n");
            }
        }
    }

    net_down();
    return 0;
}
