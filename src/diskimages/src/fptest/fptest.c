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
 * fptest: says how fast the CPU is (as the monitor measured it) and
 * whether there's a floating point coprocessor, checks that libmega's arithmetic gives the same answers
 * with the FPU as without (on random numbers of every kind), and times
 * the two.
 *
 *   fptest [-n count]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <bios.h>
#include <extras.h>
#include <fpu.h>

#define DEFAULT_COUNT   20000
#define TIMED           20000

static uint32_t rng = 2463534242UL;


static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static double d_of(uint64_t u)
{
    double d;

    memcpy(&d, &u, sizeof(d));
    return d;
}

static uint64_t u_of(double d)
{
    uint64_t u;

    memcpy(&u, &d, sizeof(u));
    return u;
}

static float f_of(uint32_t u)
{
    float f;

    memcpy(&f, &u, sizeof(f));
    return f;
}

static uint32_t uf_of(float f)
{
    uint32_t u;

    memcpy(&u, &f, sizeof(u));
    return u;
}

static int nan_d(uint64_t u)
{
    return (u << 1) > (0x7ffULL << 53);
}

static int nan_f(uint32_t u)
{
    return (u << 1) > (0xffUL << 24);
}

/* Any bit pattern, or (one in two) a number of everyday size */
static uint64_t random_double(void)
{
    uint64_t u = ((uint64_t)rnd() << 32) | rnd();

    if (rnd() & 1) {
        u = (u & ~(0x7ffULL << 52)) | ((uint64_t)(1023 - 40 + (rnd() % 80)) << 52);
    }
    return u;
}

static uint32_t random_float(void)
{
    uint32_t u = rnd();

    if (rnd() & 1) {
        u = (u & ~(0xffUL << 23)) | ((uint32_t)(127 - 20 + (rnd() % 40)) << 23);
    }
    return u;
}

static double op_d(int op, double a, double b)
{
    switch (op) {
        case 0:  return a + b;
        case 1:  return a - b;
        case 2:  return a * b;
        default: return a / b;
    }
}

static float op_f(int op, float a, float b)
{
    switch (op) {
        case 0:  return a + b;
        case 1:  return a - b;
        case 2:  return a * b;
        default: return a / b;
    }
}

static const char *const names[4] = { "add", "subtract", "multiply", "divide" };

/* The same sums with the FPU and without: how many answers differ? */
static int check(long count)
{
    int failed = 0;

    printf("Checking %ld random pairs for each, with the FPU and without:\n", count);
    for (int op = 0; op < 4; op++) {
        long bad = 0, nans = 0, shown = 0;

        rng = 12345 + op;
        for (long i = 0; i < count; i++) {
            const uint64_t a = random_double(), b = random_double();
            uint64_t x, y;

            fpu_use(1);
            x = u_of(op_d(op, d_of(a), d_of(b)));
            fpu_use(0);
            y = u_of(op_d(op, d_of(a), d_of(b)));
            if (x != y) {
                if (nan_d(x) && nan_d(y)) {
                    nans++;
                }
                else if (shown++ < 3) {
                    printf("    %016llx %s %016llx: FPU %016llx, software %016llx\n",
                           (unsigned long long)a, names[op], (unsigned long long)b,
                           (unsigned long long)x, (unsigned long long)y);
                }
                bad += !(nan_d(x) && nan_d(y));
            }
        }
        printf("  double %-8s %s", names[op], bad ? "DIFFERENT" : "the same");
        if (bad) {
            printf(" (%ld)", bad);
        }
        if (nans) {
            printf(" (%ld NaNs with other bits)", nans);
        }
        printf("\n");
        failed |= (bad != 0);

        bad = nans = 0;
        for (long i = 0; i < count; i++) {
            const uint32_t a = random_float(), b = random_float();
            uint32_t x, y;

            fpu_use(1);
            x = uf_of(op_f(op, f_of(a), f_of(b)));
            fpu_use(0);
            y = uf_of(op_f(op, f_of(a), f_of(b)));
            if (x != y) {
                if (nan_f(x) && nan_f(y)) {
                    nans++;
                }
                else {
                    bad++;
                }
            }
        }
        printf("  float  %-8s %s", names[op], bad ? "DIFFERENT" : "the same");
        if (bad) {
            printf(" (%ld)", bad);
        }
        if (nans) {
            printf(" (%ld NaNs with other bits)", nans);
        }
        printf("\n");
        failed |= (bad != 0);
    }
    fpu_use(1);
    return failed;
}

static double da[256], db[256];
static float fa[256], fb[256];

/* Tenths of a microsecond a sum, roughly (the loop's included) */
static uint32_t time_d(int op)
{
    volatile double sink = 0;
    const uint32_t start = ticks();

    for (int i = 0; i < TIMED; i++) {
        sink = op_d(op, da[i & 255], db[i & 255]);
    }
    (void)sink;
    return (ticks() - start) * 10000 / TIMED;
}

static uint32_t time_f(int op)
{
    volatile float sink = 0;
    const uint32_t start = ticks();

    for (int i = 0; i < TIMED; i++) {
        sink = op_f(op, fa[i & 255], fb[i & 255]);
    }
    (void)sink;
    return (ticks() - start) * 10000 / TIMED;
}

static void timing(int fpu)
{
    printf("\nMicroseconds a sum (%d of each):\n", TIMED);
    printf("                  software%s\n", fpu ? "       FPU" : "");
    for (int i = 0; i < 256; i++) {
        da[i] = d_of(((uint64_t)(1023 - 10 + (rnd() % 20)) << 52) | (((uint64_t)rnd() << 32 | rnd()) & 0xfffffffffffffULL));
        db[i] = d_of(((uint64_t)(1023 - 10 + (rnd() % 20)) << 52) | (((uint64_t)rnd() << 32 | rnd()) & 0xfffffffffffffULL));
        fa[i] = (float)da[i];
        fb[i] = (float)db[i];
    }
    for (int t = 0; t < 2; t++) {
        for (int op = 0; op < 4; op++) {
            uint32_t soft, hard = 0;

            fpu_use(0);
            soft = t ? time_f(op) : time_d(op);
            if (fpu) {
                fpu_use(1);
                hard = t ? time_f(op) : time_d(op);
            }
            printf("  %s %-8s %4lu.%lu", t ? "float " : "double", names[op],
                   (unsigned long)(soft / 10), (unsigned long)(soft % 10));
            if (fpu) {
                printf("    %4lu.%lu  (%lu times as fast)", (unsigned long)(hard / 10),
                       (unsigned long)(hard % 10), (unsigned long)(hard ? (soft + hard / 2) / hard : 0));
            }
            printf("\n");
        }
    }
    fpu_use(1);
}

int main(int argc, char *argv[])
{
    long count = DEFAULT_COUNT;
    int fpu, failed = 0;

    if ((argc == 3) && (strcmp(argv[1], "-n") == 0)) {
        count = atol(argv[2]);
    }
    else if (argc != 1) {
        fprintf(stderr, "usage: fptest [-n count]\n");
        return 1;
    }

    {
        /* As the monitor measured it at startup, for its banner */
        const int khz = syscall(BIOS_CPU_CLOCK, 0, 0, 0);

        if (khz > 0) {
            const int hundredths = (khz + 5) / 10;      // of a MHz, rounded

            printf("A 68030 at %d.%02dMHz.\n", hundredths / 100, hundredths % 100);
        }
    }

    fpu = fpu_available();
    if (fpu) {
        printf("A %d floating point coprocessor: libmega's arithmetic uses it.\n\n", fpu);
        failed = check(count);
    }
    else {
        printf("No floating point coprocessor: libmega's arithmetic is all software.\n");
    }
    timing(fpu);

    if (failed) {
        printf("\nThe FPU gave different answers!\n");
        return 1;
    }
    return 0;
}
