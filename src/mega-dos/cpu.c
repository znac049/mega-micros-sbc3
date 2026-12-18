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
#include "console.h"

void cpu_spin(uint32_t n);

#define SPIN_LOOPS      12                      // 12 x 65536 DBRAs: ~94ms at 50MHz, ~295ms at 16MHz
#define SPIN_CLOCKS     ((uint32_t)SPIN_LOOPS * ((65535 * 6) + 10 + 2 + 2 + 6))

/*
 * The CPU clock in MHz, to the nearest MHz (so 33 for 33.33MHz).
 *
 * A loop that takes a known number of clocks (cpu_spin(), run from the
 * instruction cache, so ROM wait states don't matter) is timed against the
 * PI/T's 1ms tick, which has its own 10MHz clock. Interrupts stay on: the
 * tick handler steals well under 1% of the time.
 *
 * But the console's output is sent by interrupt, a character at a time,
 * and at startup the banner's still going out: an interrupt per character
 * during the loop took a couple of percent (40MHz measured as 39.2). So
 * the console's finished first.
 */
uint32_t cpu_clock_khz = 0;             // as last measured (for the banner, at startup)

int measure_cpu_clock(void) {
    uint32_t start;
    uint32_t elapsed;
    uint32_t khz;

    // Nothing to send while it runs (see above)
    console_flush();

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
