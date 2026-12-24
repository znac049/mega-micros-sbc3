/*
 * The BIOS, as far as ping, ntp and wget need it, on the host:
 *
 *   console        nothing typed (so nothing stops them)
 *   BIOS_TIME      a pretend RTC: NET_TEST_RTC_OFFSET seconds from the
 *                  host's clock (default 0)
 *   BIOS_SET_TIME  sets it, and prints what it was set to, and when
 */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

#include "bios.h"
#include "extras.h"

static long rtc_offset;
static int rtc_offset_read;

uint32_t ticks(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((ts.tv_sec * 1000) + (ts.tv_nsec / 1000000));
}

int megados_syscall(int number, int p1, int p2, int p3) {
    (void)p2;
    (void)p3;

    if (!rtc_offset_read) {
        const char *s = getenv("NET_TEST_RTC_OFFSET");

        rtc_offset = (s != NULL) ? atol(s) : 0;
        rtc_offset_read = 1;
    }

    switch (number) {
        case BIOS_CHAR_AVAILABLE:
            return 0;

        case BIOS_GETCHAR:
            return -1;

        case BIOS_TIME:
            return (int)(time(NULL) + rtc_offset);

        case BIOS_SET_TIME: {
            struct timespec ts;

            clock_gettime(CLOCK_REALTIME, &ts);
            /* How far the set time is from the host's clock, in ms */
            printf("[shim] RTC set to %d, %+ld ms from the host's clock\n", p1,
                   ((long)p1 - (long)ts.tv_sec) * 1000 - (long)(ts.tv_nsec / 1000000));
            rtc_offset = (long)p1 - (long)ts.tv_sec;
            return 0;
        }

        default:
            return -1;
    }
}
