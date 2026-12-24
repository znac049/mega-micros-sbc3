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

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <extras.h>
#include <machine.h>
#include <setjmp.h>

#include "micromon.h"

/*
 * BIOS_TIME: seconds since 1 January 1970, from the RTC; 0 if there isn't
 * one (or it doesn't hold a sensible time). Also stored in *t if t isn't
 * NULL, as time() does.
 */
time_t bios_time(time_t *t) {
    time_t now = (time_t)ext2_now();

    if (t != NULL) {
        *t = now;
    }

    return now;
}

/*
 * BIOS_SET_TIME: set the RTC to t, seconds since 1 January 1970 (2000 to
 * 2099: the DS1307 keeps two digits of the year). The DS1307 starts its
 * second again when the seconds are written, so for the clock to be right
 * to the millisecond, set it just as a second begins (ntp does).
 */
int bios_set_time(uint32_t t, int unused2, int unused3) {
    ds1307_time_t rtc;
    const uint32_t days = t / 86400;
    const uint32_t secs = t % 86400;
    uint32_t z, era, doe, yoe, doy, mp;
    int32_t y;
    uint32_t m, d;

    (void)unused2;
    (void)unused3;

    if (rtc_present != YES) {
        errno = ENODEV;
        return NOT_OK;
    }

    // Days since 1970 to a date (Howard Hinnant's civil_from_days)
    z = days + 719468;
    era = z / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (int32_t)(yoe + era * 400);
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = (mp < 10) ? mp + 3 : mp - 9;
    y += (m <= 2) ? 1 : 0;

    if ((y < 2000) || (y > 2099)) {
        errno = EINVAL;
        return NOT_OK;
    }

    rtc.year = (uint8_t)(y - 2000);
    rtc.month = (uint8_t)m;
    rtc.date = (uint8_t)d;
    rtc.day = (uint8_t)(((days + 4) % 7) + 1);     // 1 January 1970 was a Thursday (5)
    rtc.hours = (uint8_t)(secs / 3600);
    rtc.minutes = (uint8_t)((secs / 60) % 60);
    rtc.seconds = (uint8_t)(secs % 60);

    if (ds1307_write_time(&rtc) != OK) {
        errno = EIO;
        return NOT_OK;
    }
    return OK;
}

int bios_exit(int exit_code, pid_t pid) {
    // Free up any malloc'd items currently on the heap
    clean_heap(program_pid(pid));

    // Pass control back to the monitor via the 'go' command handler. The
    // status goes separately: longjmp() would turn a status of 0 into 1.
    program_exit_code = exit_code;
    longjmp(go_env, 1);                 // everyone loves a goto, right!
}

int bios_test(int p1, int p2, int p3) {
    printk("bios_test: p1=%08x, p2=%08x, p3=%08x\n", p1, p2, p3);

    return 42;
}