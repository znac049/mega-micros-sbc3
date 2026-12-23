/*
 * libnet's machine underneath, for Mega-DOS: the serial port through the
 * raw serial BIOS calls (BIOS_SER_READ, _WRITE, _BAUD), and the 1ms tick.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>
#include <bios.h>
#include <extras.h>

#include "net.h"
#include "net_port.h"

static int ser_port = -1;

int net_port_open(int port, uint32_t baud) {
    uint8_t junk[64];
    int n;

    if ((port < 0) || (port > 1)) {
        return NET_EINVAL;
    }

    // Is it ours? (Not the console's.) Then throw away what's waiting
    n = syscall(BIOS_SER_READ, port, (int)junk, sizeof(junk));
    if (n < 0) {
        return (errno == EBUSY) ? NET_EBUSY : NET_EINVAL;
    }
    while (n > 0) {
        n = syscall(BIOS_SER_READ, port, (int)junk, sizeof(junk));
    }

    if ((baud != 0) && (syscall(BIOS_SER_BAUD, port, (int)baud, 0) < 0)) {
        return NET_EINVAL;
    }

    ser_port = port;
    return NET_OK;
}

void net_port_close(void) {
    ser_port = -1;
}

int net_port_read(uint8_t *buf, int max) {
    int n;

    if (ser_port < 0) {
        return 0;
    }
    n = syscall(BIOS_SER_READ, ser_port, (int)buf, max);
    return (n < 0) ? 0 : n;
}

void net_port_write(const uint8_t *buf, int len) {
    if (ser_port >= 0) {
        syscall(BIOS_SER_WRITE, ser_port, (int)buf, len);
    }
}

uint32_t net_port_ms(void) {
    return ticks();
}

void net_port_idle(void) {
}

/* lwIP's random numbers: PPP's magic numbers, DNS query IDs */
uint32_t net_port_rand(void) {
    static uint32_t state;

    if (state == 0) {
        state = ticks() ^ ((uint32_t)syscall(BIOS_TIME, 0, 0, 0) * 2654435761u) ^ 0x9e3779b9u;
    }
    // xorshift32
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

void net_port_diag(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

void net_port_assert(const char *msg, const char *file, int line) {
    printf("lwIP: %s (%s:%d)\n", msg, file, line);
    exit(1);
}
