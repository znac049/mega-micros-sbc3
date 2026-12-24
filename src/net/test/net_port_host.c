/*
 * libnet's machine underneath, for the host test (Linux): the "serial port"
 * is a file descriptor (NET_TEST_FD: one end of a socket pair, run.py), and
 * the clock is the system's.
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

#include "net.h"
#include "net_port.h"

static int fd = -1;

int net_port_open(int port, uint32_t baud) {
    const char *s = getenv("NET_TEST_FD");

    (void)baud;
    if ((port < 0) || (port > 1) || (s == NULL)) {
        return NET_EINVAL;
    }
    fd = atoi(s);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    return NET_OK;
}

void net_port_close(void) {
    fd = -1;
}

int net_port_read(uint8_t *buf, int max) {
    ssize_t n;

    if (fd < 0) {
        return 0;
    }
    n = read(fd, buf, (size_t)max);
    return (n < 0) ? 0 : (int)n;
}

void net_port_write(const uint8_t *buf, int len) {
    while ((fd >= 0) && (len > 0)) {
        ssize_t n = write(fd, buf, (size_t)len);

        if (n < 0) {
            if ((errno == EAGAIN) || (errno == EINTR)) {
                usleep(1000);
                continue;
            }
            return;
        }
        buf += n;
        len -= (int)n;
    }
}

uint32_t net_port_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((ts.tv_sec * 1000) + (ts.tv_nsec / 1000000));
}

void net_port_idle(void) {
    usleep(500);
}

uint32_t net_port_rand(void) {
    static int seeded;

    if (!seeded) {
        srand((unsigned)net_port_ms() ^ (unsigned)getpid());
        seeded = 1;
    }
    return ((uint32_t)rand() << 16) ^ (uint32_t)rand();
}

void net_port_diag(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

void net_port_assert(const char *msg, const char *file, int line) {
    printf("lwIP: %s (%s:%d)\n", msg, file, line);
    abort();
}
