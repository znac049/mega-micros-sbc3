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
 * mandel: draws the Mandelbrot set, full screen (640x480, 16 colours), on
 * the ACRTC-3, a line at a time as it's worked out.
 *
 *   mandel [-i iterations] [<x> <y> <width>]
 *
 * x, y: the middle of the picture (default -0.5, 0); width: how much of
 * the real axis it shows (default 3.2; the height is three quarters of
 * it). -i: the most iterations for a point (default 64, up to 4000):
 * more shows more detail at the edge, and takes longer.
 *
 *   mandel                                  the whole set
 *   mandel -i 128 -0.75 0.1 0.06            Seahorse Valley
 *   mandel -i 200 -0.7453 0.1127 0.0065     a spiral in it
 *
 * A key stops it early; when it's finished, a key goes back to the
 * console, which says how long it took.
 *
 * The 68030 here has no FPU, so the sums are in fixed point: 8 bits of
 * integer and 24 of fraction, with the 68030's 32x32->64-bit multiply.
 * That's good for widths down to about 0.0005; below that the pixels
 * become blocks. Points in the main cardioid and the circle to its left
 * are known to be in the set, so they aren't iterated, and a picture
 * centred on the real axis is worked out for its top half and mirrored.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <extras.h>

#define WIDTH           640
#define HEIGHT          480
#define WORDS_PER_LINE  (WIDTH / 4)

#define FRAC            24
#define ONE             ((int32_t)1 << FRAC)
#define FIX(d)          ((int32_t)((d) * (double)ONE))

#define DEFAULT_ITER    64
#define MAX_ITER        4000

/* The ACRTC (HD63484) and RAMDAC on the ACRTC-3 */
#define ACRTC_AR        ((volatile uint16_t *)0xAA0000)  /* write: address register */
#define ACRTC_SR        ((volatile uint16_t *)0xAA0000)  /* read: status */
#define ACRTC_DR        ((volatile uint16_t *)0xAA0002)  /* data */
#define RAMDAC_BASE     0xA90000

#define SR_CED          0x20    /* command end */
#define SR_WFR          0x02    /* write FIFO ready (not full) */
#define SR_WFE          0x01    /* write FIFO empty */

#define AR_FIFO         0x00
#define CMD_WPR         0x0800
#define CMD_DWT         0x2800
#define PR_RWPH         0x0c
#define PR_RWPL         0x0d
#define BASE_SCREEN     1

#define DAC_WRITE_ADDR  0
#define DAC_PALETTE     1
#define DAC_PIXEL_MASK  2

#define POLL_LIMIT      200000L

static int con_fd = -1;

static void con_write(const char *s)
{
    if (con_fd >= 0) {
        (void)write(con_fd, (void *)s, strlen(s));
    }
}

static int wait_status(uint16_t mask)
{
    for (long n = 0; n < POLL_LIMIT; n++) {
        if ((*ACRTC_SR & mask) == mask) {
            return 1;
        }
    }
    return 0;
}

static int cwrite(uint16_t value)
{
    if (!wait_status(SR_WFR)) {
        return 0;
    }
    *ACRTC_DR = value;
    return 1;
}

static void dac_write(int reg, uint8_t val)
{
    *(volatile uint16_t *)(RAMDAC_BASE + 2 * reg) = val;
    for (volatile int i = 0; i < 4; i++) {
    }
}

/*
 * 0: black (in the set). 1-15: round a colour wheel, dark blue through
 * cyan, white and yellow to red and back towards blue, so the bands
 * near the edge stand out.
 */
static const uint8_t palette[16][3] = {
    {  0,   0,   0},
    {  0,   0, 100}, {  0,  30, 160}, {  0,  80, 220}, {  0, 150, 255},
    { 40, 210, 255}, {140, 240, 255}, {255, 255, 255}, {255, 240, 140},
    {255, 210,  40}, {255, 150,   0}, {240,  80,   0}, {200,  30,   0},
    {150,   0,  40}, {100,   0,  90}, { 50,   0, 110},
};

static void write_palette(void)
{
    dac_write(DAC_PIXEL_MASK, 0x0f);
    dac_write(DAC_WRITE_ADDR, 0);
    for (int i = 0; i < 16; i++) {
        for (int c = 0; c < 3; c++) {
            dac_write(DAC_PALETTE, palette[i][c] >> 2);
        }
    }
}

/* Start writing a line of pixels at the start of screen line y */
static int start_line(int y)
{
    const uint32_t addr = (uint32_t)y * WORDS_PER_LINE;
    const uint16_t hi = (uint16_t)((BASE_SCREEN << 14) | ((addr >> 12) & 0xff));
    const uint16_t lo = (uint16_t)((addr & 0xfff) << 4);

    return cwrite(CMD_WPR | PR_RWPH) && cwrite(hi) &&
           cwrite(CMD_WPR | PR_RWPL) && cwrite(lo) &&
           cwrite(CMD_DWT) && cwrite(WORDS_PER_LINE - 1) && cwrite(0);
}

/* A line of colours (0-15), four pixels a word, the leftmost in the low bits */
static int put_line(int y, const uint8_t *colour)
{
    if (!start_line(y)) {
        return 0;
    }
    for (int x = 0; x < WIDTH; x += 4) {
        const uint16_t word = (uint16_t)(colour[x + 3] << 12 | colour[x + 2] << 8 |
                                         colour[x + 1] << 4 | colour[x]);
        if (!cwrite(word)) {
            return 0;
        }
    }
    return 1;
}

static inline int32_t fmul(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) >> FRAC);
}

/* Is c in the main cardioid or the period-2 circle (so certainly in the set)? */
static int known_inside(int32_t cr, int32_t ci)
{
    const int32_t x = cr - ONE / 4;
    const int32_t y2 = fmul(ci, ci);
    const int32_t q = fmul(x, x) + y2;
    const int32_t xp1 = cr + ONE;

    if (fmul(q, q + x) < y2 / 4) {
        return 1;
    }
    return fmul(xp1, xp1) + y2 < ONE / 16;
}

/* How many iterations before c escapes, or max if it doesn't */
static int iterate(int32_t cr, int32_t ci, int max)
{
    int32_t zr = 0, zi = 0;

    for (int n = 0; n < max; n++) {
        const int32_t zr2 = fmul(zr, zr);
        const int32_t zi2 = fmul(zi, zi);

        if (zr2 + zi2 > 4 * ONE) {
            return n;
        }
        zi = (int32_t)(((int64_t)zr * zi) >> (FRAC - 1)) + ci;
        zr = zr2 - zi2 + cr;
    }
    return max;
}

static void usage(void)
{
    fprintf(stderr, "usage: mandel [-i iterations] [<x> <y> <width>]\n");
    exit(1);
}

static double number(const char *s)
{
    char *end;
    double d = strtod(s, &end);

    if ((end == s) || (*end != '\0')) {
        fprintf(stderr, "mandel: '%s' isn't a number\n", s);
        exit(1);
    }
    return d;
}

int main(int argc, char *argv[])
{
    static uint8_t line[WIDTH];
    double cx = -0.5, cy = 0.0, width = 3.2;
    int max_iter = DEFAULT_ITER;
    int first = 1;
    int32_t step, left, top;
    int rows, mirrored;
    int stopped = 0;
    const char *problem = NULL;
    uint32_t started, took = 0;

    if ((argc > 2) && (strcmp(argv[1], "-i") == 0)) {
        max_iter = (int)number(argv[2]);
        if ((max_iter < 1) || (max_iter > MAX_ITER)) {
            fprintf(stderr, "mandel: iterations from 1 to %d\n", MAX_ITER);
            return 1;
        }
        first = 3;
    }
    if (argc - first == 3) {
        cx = number(argv[first]);
        cy = number(argv[first + 1]);
        width = number(argv[first + 2]);
    }
    else if (argc != first) {
        usage();
    }
    if ((width <= 0.0) || (width > 16.0) || (cx < -8.0) || (cx > 8.0) || (cy < -8.0) || (cy > 8.0)) {
        fprintf(stderr, "mandel: x and y from -8 to 8, width up to 16\n");
        return 1;
    }

    /* Each pixel's middle: the left column at x - width/2 + step/2, the top row likewise */
    step = FIX(width / WIDTH);
    if (step == 0) {
        fprintf(stderr, "mandel: too narrow for the fixed-point sums\n");
        return 1;
    }
    left = FIX(cx) - step * (WIDTH / 2) + step / 2;
    top = FIX(cy) + step * (HEIGHT / 2) - step / 2;

    /* Centred on the real axis: the bottom half is the top half upside down */
    mirrored = (FIX(cy) == 0);
    rows = mirrored ? HEIGHT / 2 : HEIGHT;

    con_fd = open("//con", O_WRONLY, 0);
    if (con_fd < 0) {
        fprintf(stderr, "mandel: there's no ACRTC-3 screen (//con)\n");
        return 1;
    }

    /* The console's alternate screen (clear), no cursor; then the card is ours */
    con_write("\033[?1049h\033[?25l");
    if (!wait_status(SR_CED | SR_WFE)) {
        problem = "the video card isn't responding";
        goto done;
    }
    *ACRTC_AR = AR_FIFO;
    write_palette();

    started = ticks();
    for (int y = 0; y < rows; y++) {
        const int32_t ci = top - step * y;
        int32_t cr = left;

        for (int x = 0; x < WIDTH; x++, cr += step) {
            int n;

            if (known_inside(cr, ci)) {
                line[x] = 0;
                continue;
            }
            n = iterate(cr, ci, max_iter);
            line[x] = (n >= max_iter) ? 0 : (uint8_t)(1 + n % 15);
        }

        if (!put_line(y, line) || (mirrored && !put_line(HEIGHT - 1 - y, line))) {
            problem = "the video card stopped taking the picture";
            goto done;
        }

        if (char_available()) {
            (void)getchar();
            stopped = 1;
            break;
        }
    }
    took = ticks() - started;
    if (!wait_status(SR_CED)) {
        problem = "the video card didn't finish the picture";
        goto done;
    }

    /* Leave it up until a key */
    if (!stopped) {
        (void)getchar();
    }

done:
    con_write("\033[?1049l\033[?25h");
    close(con_fd);

    if (problem != NULL) {
        fprintf(stderr, "mandel: %s\n", problem);
        return 1;
    }
    printf("%s in %lu.%02lu s (%d iterations at most)\n", stopped ? "Stopped" : "Drawn",
           (unsigned long)(took / 1000), (unsigned long)((took % 1000) / 10), max_iter);
    return 0;
}
