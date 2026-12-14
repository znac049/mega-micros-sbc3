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
 * bench: runs some workloads with the 68030's instruction and data caches
 * in each combination of on and off, and shows how long each took and how
 * many times faster than with both off.
 *
 *   bench [-n scale] [test ...]
 *
 * The workloads, each chosen to show one thing:
 *
 *   loop    arithmetic in registers: almost nothing but instruction
 *           fetches, so the instruction cache is everything
 *   calls   recursion (Fibonacci): code, and the stack's reads and writes
 *   small   summing a 128-byte array over and over: it fits in the 256-
 *           byte data cache, so after the first pass every read hits
 *   large   summing 512KB: far bigger than the data cache, so it misses
 *           (no burst fills on this board) and helps little
 *   copy    memcpy() of 64KB: reads and writes (writes always go to RAM)
 *   sieve   primes below 65536: a 64KB byte array, read and written
 *   fixed   fixed-point multiplies, as mandel does
 *
 * The caches are switched with the monitor's icache and dcache commands
 * (through system()), and put back as they were at the end. dcache needs
 * a ROM whose data cache uses the MMU to keep the I/O area out; without
 * one, only the instruction cache's two columns are run.
 *
 * Each test does the same work every time (its checksum is shown, and must
 * be the same in every column). -n multiplies the work, for longer, steadier
 * times (default 1). Interrupts stay on, so times vary by a few ms.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <extras.h>

#define CACR_EI         0x0001
#define CACR_ED         0x0100

static int scale = 1;

static uint32_t get_cacr(void)
{
    uint32_t v;

    __asm__ volatile ("movec %%cacr,%0" : "=d" (v));
    return v;
}

/* ---- the workloads: each returns a checksum ---- */

static uint32_t t_loop(void)
{
    uint32_t x = 0x12345678, sum = 0;

    for (long i = 0; i < 400000L * scale; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        sum += x;
    }
    return sum;
}

static uint32_t fib(int n)
{
    return (n < 2) ? (uint32_t)n : fib(n - 1) + fib(n - 2);
}

static uint32_t t_calls(void)
{
    uint32_t sum = 0;

    for (int i = 0; i < scale; i++) {
        sum += fib(21);
    }
    return sum;
}

static volatile uint32_t small_buf[32];         /* 128 bytes */

static uint32_t t_small(void)
{
    uint32_t sum = 0;

    for (int i = 0; i < 32; i++) {
        small_buf[i] = (uint32_t)i * 2654435761u;
    }
    for (long pass = 0; pass < 12000L * scale; pass++) {
        for (int i = 0; i < 32; i++) {
            sum += small_buf[i];
        }
    }
    return sum;
}

#define LARGE_WORDS     (512 * 1024 / 4)
static uint32_t *large_buf;

static uint32_t t_large(void)
{
    uint32_t sum = 0;

    for (int pass = 0; pass < 3 * scale; pass++) {
        const volatile uint32_t *p = large_buf;

        for (long i = 0; i < LARGE_WORDS; i++) {
            sum += p[i];
        }
    }
    return sum;
}

#define COPY_BYTES      (64 * 1024)
static uint8_t *copy_from, *copy_to;

static uint32_t t_copy(void)
{
    uint32_t sum = 0;

    for (int pass = 0; pass < 12 * scale; pass++) {
        memcpy(copy_to, copy_from, COPY_BYTES);
        sum += copy_to[pass * 997 % COPY_BYTES];
    }
    return sum;
}

#define SIEVE_SIZE      65536
static uint8_t *sieve_buf;

static uint32_t t_sieve(void)
{
    uint32_t count = 0;

    for (int pass = 0; pass < scale; pass++) {
        memset(sieve_buf, 1, SIEVE_SIZE);
        sieve_buf[0] = sieve_buf[1] = 0;
        for (long i = 2; i * i < SIEVE_SIZE; i++) {
            if (sieve_buf[i]) {
                for (long j = i * i; j < SIEVE_SIZE; j += i) {
                    sieve_buf[j] = 0;
                }
            }
        }
        for (long i = 0; i < SIEVE_SIZE; i++) {
            count += sieve_buf[i];
        }
    }
    return count;
}

static uint32_t t_fixed(void)
{
    int32_t zr = 0x00400000, zi = 0x00200000;   /* 8.24 fixed point */
    uint32_t sum = 0;

    for (long i = 0; i < 150000L * scale; i++) {
        const int32_t a = (int32_t)(((int64_t)zr * zr) >> 24);
        const int32_t b = (int32_t)(((int64_t)zi * zi) >> 24);
        const int32_t c = (int32_t)(((int64_t)zr * zi) >> 23);

        zr = (a - b) & 0x00ffffff;
        zi = c & 0x00ffffff;
        sum += (uint32_t)(zr ^ zi);
    }
    return sum;
}

static const struct {
    const char *name;
    uint32_t (*run)(void);
} tests[] = {
    {"loop",  t_loop},
    {"calls", t_calls},
    {"small", t_small},
    {"large", t_large},
    {"copy",  t_copy},
    {"sieve", t_sieve},
    {"fixed", t_fixed},
};
#define NUM_TESTS       ((int)(sizeof(tests) / sizeof(tests[0])))

/* The cache combinations: instruction cache, data cache */
static const struct {
    int icache, dcache;
    const char *label;
} configs[] = {
    {0, 0, "I off D off"},
    {1, 0, "I on  D off"},
    {0, 1, "I off D on "},
    {1, 1, "I on  D on "},
};
#define NUM_CONFIGS     ((int)(sizeof(configs) / sizeof(configs[0])))

static int set_caches(int icache, int dcache)
{
    if (system(icache ? "icache on" : "icache off") != 0) {
        return 0;
    }
    return system(dcache ? "dcache on" : "dcache off") == 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: bench [-n scale] [test ...]\ntests:");
    for (int t = 0; t < NUM_TESTS; t++) {
        fprintf(stderr, " %s", tests[t].name);
    }
    fprintf(stderr, "\n");
    exit(1);
}

int main(int argc, char *argv[])
{
    static uint32_t ms[NUM_TESTS][NUM_CONFIGS];
    static uint32_t check[NUM_TESTS][NUM_CONFIGS];
    int chosen[NUM_TESTS];
    int any_chosen = 0;
    int configs_run = NUM_CONFIGS;
    int first = 1;
    const uint32_t cacr = get_cacr();

    if ((argc > 2) && (strcmp(argv[1], "-n") == 0)) {
        scale = atoi(argv[2]);
        if ((scale < 1) || (scale > 100)) {
            fprintf(stderr, "bench: the scale is 1 to 100\n");
            return 1;
        }
        first = 3;
    }
    memset(chosen, 0, sizeof(chosen));
    for (int a = first; a < argc; a++) {
        int found = 0;

        for (int t = 0; t < NUM_TESTS; t++) {
            if (strcmp(argv[a], tests[t].name) == 0) {
                chosen[t] = found = any_chosen = 1;
            }
        }
        if (!found) {
            usage();
        }
    }
    if (!any_chosen) {
        for (int t = 0; t < NUM_TESTS; t++) {
            chosen[t] = 1;
        }
    }

    large_buf = malloc(LARGE_WORDS * 4);
    copy_from = malloc(COPY_BYTES);
    copy_to = malloc(COPY_BYTES);
    sieve_buf = malloc(SIEVE_SIZE);
    if (!large_buf || !copy_from || !copy_to || !sieve_buf) {
        fprintf(stderr, "bench: not enough memory (it needs about 800KB)\n");
        return 1;
    }
    for (long i = 0; i < LARGE_WORDS; i++) {
        large_buf[i] = (uint32_t)i * 2246822519u;
    }
    for (long i = 0; i < COPY_BYTES; i++) {
        copy_from[i] = (uint8_t)(i * 7);
    }

    printf("Cache control register at the start: $%08lx (instruction cache %s, data cache %s)\n",
           (unsigned long)cacr, (cacr & CACR_EI) ? "on" : "off", (cacr & CACR_ED) ? "on" : "off");

    for (int c = 0; c < NUM_CONFIGS; c++) {
        if (!set_caches(configs[c].icache, configs[c].dcache)) {
            if (configs[c].dcache) {
                printf("(dcache isn't available in this ROM: only the instruction cache is tried)\n");
                configs_run = 2;
                break;
            }
            fprintf(stderr, "bench: couldn't switch the caches\n");
            return 1;
        }
        printf("%s:", configs[c].label);
        fflush(stdout);
        for (int t = 0; t < NUM_TESTS; t++) {
            uint32_t start;

            if (!chosen[t]) {
                continue;
            }
            start = ticks();
            check[t][c] = tests[t].run();
            ms[t][c] = ticks() - start;
            printf(" %s", tests[t].name);
            fflush(stdout);
        }
        printf("\n");
    }

    /* Back as they were */
    (void)set_caches((cacr & CACR_EI) != 0, (cacr & CACR_ED) != 0);

    printf("\n%-6s", "");
    for (int c = 0; c < configs_run; c++) {
        printf(" %16s", configs[c].label);
    }
    printf("\n");

    for (int t = 0; t < NUM_TESTS; t++) {
        int same = 1;

        if (!chosen[t]) {
            continue;
        }
        printf("%-6s", tests[t].name);
        for (int c = 0; c < configs_run; c++) {
            const uint32_t base = ms[t][0] ? ms[t][0] : 1;
            const uint32_t now = ms[t][c] ? ms[t][c] : 1;
            const uint32_t x100 = base * 100 / now;

            printf(" %6lu ms %2lu.%02lux", (unsigned long)ms[t][c],
                   (unsigned long)(x100 / 100), (unsigned long)(x100 % 100));
            if (check[t][c] != check[t][0]) {
                same = 0;
            }
        }
        printf("  %s\n", same ? "" : "CHECKSUMS DIFFER!");
    }

    /* All the chosen tests together */
    printf("%-6s", "total");
    for (int c = 0; c < configs_run; c++) {
        uint32_t base = 0, now = 0, x100;

        for (int t = 0; t < NUM_TESTS; t++) {
            if (chosen[t]) {
                base += ms[t][0];
                now += ms[t][c];
            }
        }
        x100 = (base ? base : 1) * 100 / (now ? now : 1);
        printf(" %6lu ms %2lu.%02lux", (unsigned long)now,
               (unsigned long)(x100 / 100), (unsigned long)(x100 % 100));
    }
    printf("\n");

    printf("\nTimes in ms, and how many times faster than with both caches off.\n");
    return 0;
}
