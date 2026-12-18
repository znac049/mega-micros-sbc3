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
#include <extras.h>

#include "micromon.h"

void cpu_spin(uint32_t n);
void cpu_spin_n(uint32_t n);

#define SPIN_LOOPS      12                      // 12 x 65536 DBRAs: ~94ms at 50MHz, ~295ms at 16MHz
#define SPIN_CLOCKS     ((uint32_t)SPIN_LOOPS * ((65535 * 6) + 10 + 2 + 2 + 6))

/*
 * Timing against the PI/T's counter, with interrupts off. The counter runs
 * from the PI/T's 10MHz clock through its /32 prescaler: a count every
 * 3.2us, down from 312 to 0 (the 1ms tick), and then again.
 *
 * Each sample waits for the counter to start again from the top, reads
 * it, runs SHORT_N or LONG_N DBRAs and reads it again. Both lengths have
 * the same overheads (the call, the reads), so the difference between
 * them is just (LONG_N - SHORT_N) DBRAs at 6 clocks each. LONG_N is under
 * 1ms even at 16MHz, so it never runs past a reload. A short spin of a
 * varying length before each first read keeps the reads from always
 * landing at the same point between counts, so that the parts of a count
 * average out.
 */
#define SHORT_N         500
#define LONG_N          2000
#define PAIRS           128
#define PIT_US_X10      32                      // 3.2us a count
#define WAIT_LIMIT      100000L                 // polls of the PI/T for a reload

// The counter (below $10000: only the low two bytes). NO if it won't hold still.
static bool_t pit_count(uint16_t *count) {
    for (int tries = 0; tries < 4; tries++) {
        uint8_t m1 = *pit_cntrm;
        uint8_t l = *pit_cntrl;
        uint8_t m2 = *pit_cntrm;

        if (m1 == m2) {
            *count = (uint16_t)((m1 << 8) | l);
            return YES;
        }
    }
    return NO;
}

/*
 * The counts n DBRAs take, or -1. Interrupts are off just for this (about
 * 1ms): the tick that's due when it ends (its ZDS is left set) is taken
 * then, so no tick's lost.
 */
static int spin_counts(uint32_t n, uint32_t skew) {
    lock_state_t sr;
    uint16_t c0, c1;
    long polls = 0;
    int result = -1;

    LOCK(sr);

    // Until the counter's been reloaded (ZDS: the tick's interrupt, now held off)
    while (((*pit_tsr & 1) == 0) && (++polls < WAIT_LIMIT)) {
        ;
    }
    if (polls < WAIT_LIMIT) {
        cpu_spin_n(skew);
        if (pit_count(&c0)) {
            cpu_spin_n(n);
            if (pit_count(&c1) && (c1 < c0)) {
                result = c0 - c1;
            }
        }
    }

    UNLOCK(sr);

    return result;
}

/*
 * The CPU clock in kHz from the PI/T's counter, or 0 if that didn't work
 * (the counter couldn't be read, or the timer isn't running).
 */
static uint32_t clock_from_counter(void) {
    uint32_t counts = 0;

    for (uint32_t i = 0; i < PAIRS; i++) {
        uint32_t skew = 1 + ((i * 37) % 61);    // 1-61 DBRAs: up to ~3 counts
        int s = spin_counts(SHORT_N, skew);
        int l = spin_counts(LONG_N, skew);

        if ((s < 0) || (l <= s)) {
            return 0;
        }
        counts += (uint32_t)(l - s);
    }

    // clocks / (counts x 3.2us), in kHz: clocks x 10000 / (32 x counts)
    return ((uint32_t)PAIRS * (LONG_N - SHORT_N) * 6 * (10000 / 16)) / (counts * (PIT_US_X10 / 16));
}

/*
 * The CPU clock in MHz, to the nearest MHz (so 33 for 33.33MHz).
 *
 * A loop that takes a known number of clocks (from the instruction cache,
 * so ROM wait states don't matter) is timed with the PI/T, which has its
 * own 10MHz clock: by its counter, with interrupts off, as above. If that
 * doesn't work, by its 1ms tick, which is less exact: the tick's own
 * interrupt takes a couple of percent of the time (40MHz was measured as
 * 39.16MHz that way), and the time's only known to the nearest tick.
 */
uint32_t cpu_clock_khz = 0;             // as last measured (for the banner, at startup)

int measure_cpu_clock(void) {
    uint32_t start;
    uint32_t elapsed;
    uint32_t khz;

    khz = clock_from_counter();

    if (khz == 0) {
        // Start just after a tick, so the time is known to within one tick
        start = ticks();
        while (ticks() == start) {
            ;
        }
        start = ticks();

        cpu_spin(SPIN_LOOPS);

        elapsed = ticks() - start;

        // The true time is between elapsed and elapsed+1 ms: take the middle
        khz = (2 * SPIN_CLOCKS) / ((2 * elapsed) + 1);
    }
    cpu_clock_khz = khz;

    return (int)((khz + 500) / 1000);
}

// BIOS_CPU_CLOCK: the CPU clock in kHz, as measured at startup
int bios_cpu_clock(int unused1, int unused2, int unused3) {
    (void)unused1;
    (void)unused2;
    (void)unused3;

    return (int)cpu_clock_khz;
}
