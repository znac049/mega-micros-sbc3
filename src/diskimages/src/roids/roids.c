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
 * roids: a rock-shooting game that plays like Atari's Asteroids Deluxe
 * (1981), drawn with the ACRTC-3's line drawing, and played with the PS/2
 * keyboard's presses and releases (keys.h).
 *
 *   roids [-t]
 *
 * It isn't a port: the shapes of the ship, rocks and wedges, and the way
 * the shields, torpedoes and scoring work, are taken from the original's
 * source, the rest is written to behave like it.
 *
 * The screen is drawn as vectors: every line is an ALINE command to the
 * ACRTC. There are three pages of video memory: one is shown, one has just
 * been, and the next picture is drawn on the third, so a page is never
 * drawn on until it's been off the screen for a whole frame, and the pages
 * can be swapped at any time. (The raster count can't be used to time the
 * swaps: it reads wrongly when it's read often.) Each page keeps a list of
 * the lines drawn on it, and they're drawn again in black to rub them out
 * before its next picture, which is far quicker than clearing the page.
 *
 * -t draws a test picture instead (lines in every direction and colour,
 * the font, and the frame rate), to check the drawing.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <extras.h>
#include <keys.h>

/* ---------------------------------------------------------------------- */
/* The ACRTC (HD63484) and RAMDAC on the ACRTC-3                          */
/* ---------------------------------------------------------------------- */

#define W               640
#define H               480
#define LINE_WORDS      (W / 4)         /* 4 bits a pixel */

#define ACRTC_AR        ((volatile uint16_t *)0xAA0000)  /* write: address register */
#define ACRTC_SR        ((volatile uint16_t *)0xAA0000)  /* read: status */
#define ACRTC_DR        ((volatile uint16_t *)0xAA0002)  /* data */
#define RAMDAC_BASE     0xA90000

#define SR_CED          0x20            /* command end */
#define SR_WFR          0x02            /* write FIFO ready (not full) */
#define SR_WFE          0x01            /* write FIFO empty */

#define AR_FIFO         0x00
#define AR_SARH1        0xcc            /* base screen start address */
#define AR_SARL1        0xce

#define CMD_ORG         0x0400
#define CMD_WPR         0x0800
#define CMD_CLR         0x5800
#define CMD_AMOVE       0x8000
/*
 * ALINE: no area checks, COL 00 (the pattern's 0s in CL0 and 1s in CL1,
 * both set to the colour, so the pattern doesn't matter), replace
 */
#define CMD_ALINE       0x8800

#define PR_CL0          0x00
#define PR_CL1          0x01
#define PR_RWPH         0x0c
#define PR_RWPL         0x0d

#define FIFO_WORDS      8               /* words free when the FIFO's empty */
#define POLL_LIMIT      200000L

/* Three pages of video memory (512KB): a picture is 76800 words */
#define PAGES           3
static const uint32_t page_addr[PAGES] = { 0x00000, 0x13000, 0x26000 };

/* A page that's been taken off the screen is left this long: a frame and a bit */
#define HIDDEN_MS       18

#define DAC_WRITE_ADDR  0
#define DAC_PALETTE     1
#define DAC_PIXEL_MASK  2

/* The card's registers (a test build on another machine can stand in for them) */
#ifndef HW_SR
#define HW_SR()         (*ACRTC_SR)
#define HW_AR(r)        (*ACRTC_AR = (r))
#define HW_DR(w)        (*ACRTC_DR = (w))
#define HW_DAC(r, v)    (*(volatile uint16_t *)(RAMDAC_BASE + 2 * (r)) = (v))
#endif

static int con_fd = -1;
static int gfx_ok = 1;
static int fifo_room;

static void con_write(const char *s)
{
    if (con_fd >= 0) {
        (void)write(con_fd, (void *)s, strlen(s));
    }
}

static int wait_status(uint16_t mask)
{
    for (long n = 0; n < POLL_LIMIT; n++) {
        if ((HW_SR() & mask) == mask) {
            return 1;
        }
    }
    return 0;
}

/*
 * A word into the FIFO. The status is only read when the words we know
 * there's room for have gone: an empty FIFO has room for FIFO_WORDS.
 */
static void put(uint16_t w)
{
    if (!gfx_ok) {
        return;
    }
    if (fifo_room == 0) {
        long n = 0;

        for (;;) {
            const uint16_t s = HW_SR();

            if (s & SR_WFE) {
                fifo_room = FIFO_WORDS;
                break;
            }
            if (s & SR_WFR) {
                fifo_room = 1;
                break;
            }
            if (++n > POLL_LIMIT) {
                gfx_ok = 0;
                return;
            }
        }
    }
    HW_DR(w);
    fifo_room--;
}

static void dac_write(int reg, uint8_t val)
{
    HW_DAC(reg, val);
    for (volatile int i = 0; i < 4; i++) {
    }
}

/* The colours */
enum {
    C_BLACK, C_WHITE, C_ROCK, C_SAUCER, C_WEDGE, C_SHIELD, C_FLAME, C_DIM,
    C_TITLE, C_SPARK1, C_SPARK2, C_SPARK3, C_SPARK4, C_BAR
};

static const uint8_t palette[16][3] = {
    {  0,   0,   0}, {255, 255, 255}, {150, 180, 255}, {120, 255, 150},
    {255, 100,  80}, { 90, 230, 255}, {255, 170,  50}, {150, 150, 175},
    {255, 230, 100}, {235, 235, 235}, {165, 165, 175}, {105, 105, 115},
    { 55,  55,  65}, { 60, 140, 255}, {255, 255, 255}, {255, 255, 255},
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

static uint16_t ptr_hi(uint32_t addr)
{
    return (uint16_t)((1 << 14) | ((addr >> 12) & 0xff));   /* DN 1: the base screen */
}

static uint16_t ptr_lo(uint32_t addr)
{
    return (uint16_t)((addr & 0xfff) << 4);
}

static void clear_page(int page)
{
    const uint32_t addr = page_addr[page];

    put(CMD_WPR | PR_RWPH);
    put(ptr_hi(addr));
    put(CMD_WPR | PR_RWPL);
    put(ptr_lo(addr));
    put(CMD_CLR);
    put(0);
    put(LINE_WORDS - 1);
    put((uint16_t)-(H - 1));
}

static void show_page(int page)
{
    const uint32_t addr = page_addr[page];

    HW_AR(AR_SARL1);
    HW_DR((uint16_t)(addr & 0xffff));
    HW_AR(AR_SARH1);
    HW_DR((uint16_t)((addr >> 16) & 0x0f));
    HW_AR(AR_FIFO);
}

/* ---------------------------------------------------------------------- */
/* Lines, kept so they can be rubbed out                                  */
/* ---------------------------------------------------------------------- */

#define MAX_SEGS        3000

typedef struct {
    int16_t x0, y0, x1, y1;
} seg_t;

static seg_t segs[PAGES][MAX_SEGS];
static int nsegs[PAGES];
static int back = 1;                    /* the page being drawn */
static int shown;                       /* the page on the screen */
static uint32_t hidden_at[PAGES];       /* when it was taken off the screen */
static int colour = -1;
static int pen_x, pen_y;

static void set_colour(int c)
{
    const uint16_t solid = (uint16_t)((c & 0x0f) * 0x1111);

    if (c != colour) {
        put(CMD_WPR | PR_CL0);
        put(solid);
        put(CMD_WPR | PR_CL1);
        put(solid);
        colour = c;
    }
}

/* A line to the card: the move is left out if the pen's already there */
static void emit(int x0, int y0, int x1, int y1)
{
    if ((x0 != pen_x) || (y0 != pen_y)) {
        put(CMD_AMOVE);
        put((uint16_t)x0);
        put((uint16_t)-y0);
    }
    put(CMD_ALINE);
    put((uint16_t)x1);
    put((uint16_t)-y1);
    pen_x = x1;
    pen_y = y1;
}

enum { OUT_L = 1, OUT_R = 2, OUT_T = 4, OUT_B = 8 };

static int outcode(int x, int y)
{
    int c = 0;

    if (x < 0) {
        c |= OUT_L;
    }
    else if (x >= W) {
        c |= OUT_R;
    }
    if (y < 0) {
        c |= OUT_T;
    }
    else if (y >= H) {
        c |= OUT_B;
    }
    return c;
}

/* Cohen-Sutherland: 0 if none of it's on the screen */
static int clip(int *x0, int *y0, int *x1, int *y1)
{
    int c0 = outcode(*x0, *y0), c1 = outcode(*x1, *y1);

    for (;;) {
        int c, x, y;

        if (!(c0 | c1)) {
            return 1;
        }
        if (c0 & c1) {
            return 0;
        }
        c = c0 ? c0 : c1;
        if (c & OUT_T) {
            x = *x0 + (*x1 - *x0) * (0 - *y0) / (*y1 - *y0);
            y = 0;
        }
        else if (c & OUT_B) {
            x = *x0 + (*x1 - *x0) * (H - 1 - *y0) / (*y1 - *y0);
            y = H - 1;
        }
        else if (c & OUT_R) {
            y = *y0 + (*y1 - *y0) * (W - 1 - *x0) / (*x1 - *x0);
            x = W - 1;
        }
        else {
            y = *y0 + (*y1 - *y0) * (0 - *x0) / (*x1 - *x0);
            x = 0;
        }
        if (c == c0) {
            *x0 = x;
            *y0 = y;
            c0 = outcode(x, y);
        }
        else {
            *x1 = x;
            *y1 = y;
            c1 = outcode(x, y);
        }
    }
}

static void line(int x0, int y0, int x1, int y1, int c)
{
    seg_t *s;

    if (!clip(&x0, &y0, &x1, &y1) || (nsegs[back] >= MAX_SEGS)) {
        return;
    }
    s = &segs[back][nsegs[back]++];
    s->x0 = (int16_t)x0;
    s->y0 = (int16_t)y0;
    s->x1 = (int16_t)x1;
    s->y1 = (int16_t)y1;
    set_colour(c);
    emit(x0, y0, x1, y1);
}

/* A dot: two pixels side by side */
static void dot(int x, int y, int c)
{
    line(x, y, x + 1, y, c);
}

/* Start a picture on the hidden page: rub out what was there */
static void begin_frame(void)
{
    const uint32_t addr = page_addr[back];

    /* Not until the ACRTC can't still be showing it */
    while (ticks() - hidden_at[back] < HIDDEN_MS) {
    }

    put(CMD_ORG);
    put(ptr_hi(addr));
    put(ptr_lo(addr));
    colour = -1;
    pen_x = pen_y = -30000;
    if (nsegs[back]) {
        set_colour(C_BLACK);
        for (int i = 0; i < nsegs[back]; i++) {
            const seg_t *s = &segs[back][i];

            emit(s->x0, s->y0, s->x1, s->y1);
        }
    }
    nsegs[back] = 0;
}

/* Finished: show it (from the next frame), and start on the next page */
static void end_frame(void)
{
    if (gfx_ok && !wait_status(SR_WFE | SR_CED)) {
        gfx_ok = 0;
    }
    show_page(back);
    hidden_at[shown] = ticks();
    shown = back;
    back = (back + 1) % PAGES;
    fifo_room = 0;
}

/* ---------------------------------------------------------------------- */
/* Sums                                                                   */
/* ---------------------------------------------------------------------- */

/* sin, 256 to a turn, 16384 = 1 */
static const int16_t sin_tab[256] = {
         0,    402,    804,   1205,   1606,   2006,   2404,   2801,   3196,   3590,   3981,   4370,
      4756,   5139,   5520,   5897,   6270,   6639,   7005,   7366,   7723,   8076,   8423,   8765,
      9102,   9434,   9760,  10080,  10394,  10702,  11003,  11297,  11585,  11866,  12140,  12406,
     12665,  12916,  13160,  13395,  13623,  13842,  14053,  14256,  14449,  14635,  14811,  14978,
     15137,  15286,  15426,  15557,  15679,  15791,  15893,  15986,  16069,  16143,  16207,  16261,
     16305,  16340,  16364,  16379,  16384,  16379,  16364,  16340,  16305,  16261,  16207,  16143,
     16069,  15986,  15893,  15791,  15679,  15557,  15426,  15286,  15137,  14978,  14811,  14635,
     14449,  14256,  14053,  13842,  13623,  13395,  13160,  12916,  12665,  12406,  12140,  11866,
     11585,  11297,  11003,  10702,  10394,  10080,   9760,   9434,   9102,   8765,   8423,   8076,
      7723,   7366,   7005,   6639,   6270,   5897,   5520,   5139,   4756,   4370,   3981,   3590,
      3196,   2801,   2404,   2006,   1606,   1205,    804,    402,      0,   -402,   -804,  -1205,
     -1606,  -2006,  -2404,  -2801,  -3196,  -3590,  -3981,  -4370,  -4756,  -5139,  -5520,  -5897,
     -6270,  -6639,  -7005,  -7366,  -7723,  -8076,  -8423,  -8765,  -9102,  -9434,  -9760, -10080,
    -10394, -10702, -11003, -11297, -11585, -11866, -12140, -12406, -12665, -12916, -13160, -13395,
    -13623, -13842, -14053, -14256, -14449, -14635, -14811, -14978, -15137, -15286, -15426, -15557,
    -15679, -15791, -15893, -15986, -16069, -16143, -16207, -16261, -16305, -16340, -16364, -16379,
    -16384, -16379, -16364, -16340, -16305, -16261, -16207, -16143, -16069, -15986, -15893, -15791,
    -15679, -15557, -15426, -15286, -15137, -14978, -14811, -14635, -14449, -14256, -14053, -13842,
    -13623, -13395, -13160, -12916, -12665, -12406, -12140, -11866, -11585, -11297, -11003, -10702,
    -10394, -10080,  -9760,  -9434,  -9102,  -8765,  -8423,  -8076,  -7723,  -7366,  -7005,  -6639,
     -6270,  -5897,  -5520,  -5139,  -4756,  -4370,  -3981,  -3590,  -3196,  -2801,  -2404,  -2006,
     -1606,  -1205,   -804,   -402,
};

#define SIN(a)  ((int32_t)sin_tab[(a) & 255])
#define COS(a)  ((int32_t)sin_tab[((a) + 64) & 255])

/* atan(i/32), 256 to a turn */
static const uint8_t atan_tab[33] = {
    0, 1, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 25, 26, 27, 28, 29, 29, 30, 31, 31, 32
};

/*
 * Angles: 0-255, 0 is up and they go clockwise; a direction is
 * (sin a, -cos a), as y goes down the screen
 */
static int heading_to(int32_t dx, int32_t dy)
{
    const int32_t x = -dy, y = dx;
    const int32_t ax = (x < 0) ? -x : x, ay = (y < 0) ? -y : y;
    int a;

    if ((ax == 0) && (ay == 0)) {
        return 0;
    }
    if (ax >= ay) {
        a = atan_tab[(ay * 32) / ax];
    }
    else {
        a = 64 - atan_tab[(ax * 32) / ay];
    }
    if (x < 0) {
        a = 128 - a;
    }
    if (y < 0) {
        a = -a;
    }
    return a & 255;
}

static uint32_t isqrt(uint32_t n)
{
    uint32_t r = 0, b = 1UL << 30;

    while (b > n) {
        b >>= 2;
    }
    while (b) {
        if (n >= r + b) {
            n -= r + b;
            r = (r >> 1) + b;
        }
        else {
            r >>= 1;
        }
        b >>= 2;
    }
    return r;
}

static uint32_t rng = 2463534242UL;

static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* lo to hi, inclusive */
static int rnd_range(int lo, int hi)
{
    return lo + (int)(rnd() % (uint32_t)(hi - lo + 1));
}

/* ---------------------------------------------------------------------- */
/* Shapes and text                                                        */
/* ---------------------------------------------------------------------- */

/*
 * A shape is strokes: a count of points, then the points (x, y, with y
 * down the screen, pointing up), ..., then 0. The ship, rocks and wedges
 * are the original's, upside down (its y went up).
 */
static const int8_t ship_shape[] = {
    9, -24, 32,  32, 24,  48, 8,  0, -16,  -48, 8,  -32, 24,  24, 32,  0, -64,  -24, 32,
    0
};
static const int8_t flame_shape[] = {
    3, -20, 30,  0, 52,  20, 30,
    0
};
static const int8_t rock_shape[] = {
    13, 8, 0,  32, -8,  32, -16,  8, -32,  -16, -32,  -8, -16,  -40, -16,  -40, 8,
        -16, 32,  8, 24,  16, 32,  32, 16,  8, 0,
    0
};
static const int8_t wedge_shape[] = {
    5, 0, 0,  -28, 16,  0, -32,  28, 16,  0, 0,
    0
};
static const int8_t saucer_shape[] = {
    2, -15, 0,  15, 0,
    7, -15, 0,  -7, 5,  7, 5,  15, 0,  7, -4,  -7, -4,  -15, 0,
    4, -7, -4,  -4, -9,  4, -9,  7, -4,
    0
};
static const int8_t shield_shape[] = {
    9, -7, -17,  7, -17,  17, -7,  17, 7,  7, 17,  -7, 17,  -17, 7,  -17, -7,  -7, -17,
    0
};

/*
 * Draw a shape at (x, y) (pixels), turned by angle a and scaled by
 * scale/256 (the mirror flag turns it over), and again on the far side
 * of the screen where it's off the edge (r is how far it reaches)
 */
static void draw_shape(const int8_t *shape, int x, int y, int a, int scale, int mirror,
                       int r, int c)
{
    static int px[16], py[16];
    const int32_t s = SIN(a), co = COS(a);
    int dxs[3], dys[3], nx = 1, ny = 1;

    dxs[0] = dys[0] = 0;
    if (x < r) {
        dxs[nx++] = W;
    }
    else if (x >= W - r) {
        dxs[nx++] = -W;
    }
    if (y < r) {
        dys[ny++] = H;
    }
    else if (y >= H - r) {
        dys[ny++] = -H;
    }

    for (const int8_t *p = shape; *p; ) {
        const int n = *p++;

        for (int i = 0; i < n; i++, p += 2) {
            const int32_t sx = mirror ? -p[0] : p[0], sy = p[1];
            const int32_t rx = sx * co - sy * s, ry = sx * s + sy * co;

            px[i] = (int)((rx * scale + (1L << 21)) >> 22);
            py[i] = (int)((ry * scale + (1L << 21)) >> 22);
        }
        for (int j = 0; j < nx; j++) {
            for (int k = 0; k < ny; k++) {
                const int ox = x + dxs[j], oy = y + dys[k];

                for (int i = 1; i < n; i++) {
                    line(ox + px[i - 1], oy + py[i - 1], ox + px[i], oy + py[i], c);
                }
            }
        }
    }
}

/*
 * The font: a 4 x 6 grid, strokes of points ("xy" pairs) split by spaces,
 * as the vector games drew them
 */
static const char *const glyphs[128] = {
    ['A'] = "0602204246 0343",
    ['B'] = "06003041423303 3344453606",
    ['C'] = "40000646",
    ['D'] = "00204244260600",
    ['E'] = "40000646 0333",
    ['F'] = "400006 0333",
    ['G'] = "42400006464424",
    ['H'] = "0006 4046 0343",
    ['I'] = "0040 2026 0646",
    ['J'] = "04264640",
    ['K'] = "0006 400346",
    ['L'] = "000646",
    ['M'] = "0600224046",
    ['N'] = "06004640",
    ['O'] = "0040460600",
    ['P'] = "0600404303",
    ['Q'] = "004044260600 2446",
    ['R'] = "0600404303 1346",
    ['S'] = "400003434606",
    ['T'] = "0040 2026",
    ['U'] = "00064640",
    ['V'] = "002640",
    ['W'] = "0006244640",
    ['X'] = "0046 4006",
    ['Y'] = "002240 2226",
    ['Z'] = "00400646",
    ['0'] = "0040460600 4006",
    ['1'] = "1120 2026 1636",
    ['2'] = "004043030646",
    ['3'] = "00404606 1343",
    ['4'] = "000343 4046",
    ['5'] = "400003434606",
    ['6'] = "0006464303",
    ['7'] = "004046",
    ['8'] = "0040460600 0343",
    ['9'] = "4303004046",
    ['-'] = "0343",
    ['.'] = "2526",
    [':'] = "2122 2425",
    ['!'] = "2024 2526",
};

static int text_width(const char *s, int scale)
{
    const int n = (int)strlen(s);

    return n ? (n * 6 - 2) * scale : 0;
}

static void text(const char *s, int x, int y, int scale, int c)
{
    for (; *s; s++, x += 6 * scale) {
        const char *g = (*s >= 0) ? glyphs[(int)*s] : NULL;
        int have = 0, lx = 0, ly = 0;

        if (g == NULL) {
            continue;
        }
        for (; *g; ) {
            if (*g == ' ') {
                have = 0;
                g++;
                continue;
            }
            {
                const int gx = x + (g[0] - '0') * scale, gy = y + (g[1] - '0') * scale;

                if (have) {
                    line(lx, ly, gx, gy, c);
                }
                lx = gx;
                ly = gy;
                have = 1;
                g += 2;
            }
        }
    }
}

static void text_centred(const char *s, int y, int scale, int c)
{
    text(s, (W - text_width(s, scale)) / 2, y, scale, c);
}

/* ---------------------------------------------------------------------- */
/* The keyboard                                                           */
/* ---------------------------------------------------------------------- */

enum { K_LEFT, K_RIGHT, K_THRUST, K_SHIELD, K_FIRE, K_START, K_PAUSE, K_QUIT, NUM_K };

static int pressed[NUM_K];             /* went down since it was last looked at */

static int which(int key)
{
    switch (key) {
        case KEY_LEFT: case 'a': case KEY_KP(4): case 'z':
            return K_LEFT;
        case KEY_RIGHT: case 'd': case KEY_KP(6): case 'x':
            return K_RIGHT;
        case KEY_UP: case 'w': case KEY_KP(8):
            return K_THRUST;
        case KEY_DOWN: case 's': case KEY_KP(2): case KEY_KP(5):
            return K_SHIELD;
        case ' ': case KEY_CTRL: case KEY_KP(0):
            return K_FIRE;
        case KEY_ENTER: case KEY_KPENTER: case '1':
            return K_START;
        case 'p':
            return K_PAUSE;
        case KEY_ESCAPE:
            return K_QUIT;
        default:
            return -1;
    }
}

static void read_keys(void)
{
    key_event_t e;

    while (key_event(&e)) {
        const int k = which(e.key);

        if ((k >= 0) && !e.released) {
            pressed[k] = 1;
        }
    }
}

static int held(int k)
{
    switch (k) {
        case K_LEFT:
            return key_held(KEY_LEFT) || key_held('a') || key_held(KEY_KP(4)) || key_held('z');
        case K_RIGHT:
            return key_held(KEY_RIGHT) || key_held('d') || key_held(KEY_KP(6)) || key_held('x');
        case K_THRUST:
            return key_held(KEY_UP) || key_held('w') || key_held(KEY_KP(8));
        case K_SHIELD:
            return key_held(KEY_DOWN) || key_held('s') || key_held(KEY_KP(2)) || key_held(KEY_KP(5));
        default:
            return 0;
    }
}

static int take(int k)
{
    const int p = pressed[k];

    pressed[k] = 0;
    return p;
}

/* ---------------------------------------------------------------------- */
/* The game                                                               */
/* ---------------------------------------------------------------------- */

/* Positions and speeds in 256ths of a pixel (and a frame, at 60 a second) */
#define FP              8
#define WF              ((int32_t)W << FP)
#define HF              ((int32_t)H << FP)
#define PX(v)           ((int)((v) >> FP))

#define SHIP_SCALE      51              /* the original's units / 5 */
#define SHIP_R          9
#define TURN            3               /* angle a frame */
#define THRUST          22
#define MAX_SPEED       (6 << FP)
#define SHOT_SPEED      (7 << FP)
#define SHOT_LIFE       48
#define SHIP_SHOTS      4
#define SAUCER_SHOTS    2
#define FULL_SHIELDS    255

#define MAX_ROCKS       48
#define MAX_SHOTS       (SHIP_SHOTS + SAUCER_SHOTS)
#define MAX_SPARKS      160
#define MAX_WEDGES      8
#define MAX_DEBRIS      8

#define WEDGE_SCALE     90
#define WEDGE_OFFSET    16              /* a wedge's centre from its group's, original units */

#define BONUS_EVERY     10000UL
#define MAX_LIVES       10
#define START_LIVES     3

typedef struct {
    int32_t x, y, vx, vy;
} body_t;

typedef struct {
    int active, size, flip;
    body_t b;
    int32_t ang, spin;                  /* 8.8 */
} rock_t;

typedef struct {
    int active, life, saucers;
    body_t b;
} shot_t;

typedef struct {
    int active, life;
    body_t b;
} spark_t;

enum { W_STAR, W_PAIR, W_ONE };

typedef struct {
    int active, kind, heading, spin;
    body_t b;
} wedge_t;

typedef struct {
    int active, life, ang, spin;
    body_t b;
    int x0, y0, x1, y1;                 /* the line, from its middle, unturned */
} debris_t;

enum { SHIP_ALIVE, SHIP_EXPLODING, SHIP_WAITING, SHIP_NONE };

static struct {
    int state, timer, ang, shields, shield_on, thrust, bump;
    body_t b;
} ship;

static struct {
    int active, small, turn, fire;
    body_t b;
} saucer;

static rock_t rocks[MAX_ROCKS];
static shot_t shots[MAX_SHOTS];
static spark_t sparks[MAX_SPARKS];
static wedge_t wedges[MAX_WEDGES];
static debris_t debris[MAX_DEBRIS];

static const int rock_scale[3] = { 190, 95, 48 };
static const int rock_r[3] = { 28, 14, 7 };
static const int rock_points[3] = { 20, 50, 100 };
static const int wedge_r[3] = { 19, 12, 7 };
static const int wedge_points[3] = { 50, 100, 200 };

static unsigned long score, next_bonus;
static unsigned long high[5];
static int lives, wave, frame;
static int wave_timer, saucer_timer, star_timer, star_launched;
static int playing;                     /* or the attract mode */

static void wrap_pos(body_t *b)
{
    if (b->x < 0) {
        b->x += WF;
    }
    else if (b->x >= WF) {
        b->x -= WF;
    }
    if (b->y < 0) {
        b->y += HF;
    }
    else if (b->y >= HF) {
        b->y -= HF;
    }
}

static void move(body_t *b)
{
    b->x += b->vx;
    b->y += b->vy;
    wrap_pos(b);
}

/* The shorter way from a to b, across the edges */
static int32_t wrap_d(int32_t d, int32_t size)
{
    if (d > size / 2) {
        d -= size;
    }
    else if (d < -size / 2) {
        d += size;
    }
    return d;
}

static int32_t dx_px(const body_t *a, const body_t *b)
{
    return wrap_d(b->x - a->x, WF) >> FP;
}

static int32_t dy_px(const body_t *a, const body_t *b)
{
    return wrap_d(b->y - a->y, HF) >> FP;
}

static int touching(const body_t *a, const body_t *b, int r)
{
    const int32_t dx = dx_px(a, b), dy = dy_px(a, b);

    if ((dx > r) || (dx < -r) || (dy > r) || (dy < -r)) {
        return 0;
    }
    return dx * dx + dy * dy < r * r;
}

/* A speed in a direction */
static void set_velocity(body_t *b, int a, int32_t speed)
{
    b->vx = (SIN(a) * speed) >> 14;
    b->vy = -(COS(a) * speed) >> 14;
}

static void add_score(unsigned long n)
{
    if (!playing) {
        return;
    }
    score += n;
    if (score >= next_bonus) {
        next_bonus += BONUS_EVERY;
        if (lives < MAX_LIVES) {
            lives++;
        }
    }
}

static void explode(const body_t *at, int n, int speed)
{
    for (int i = 0; (i < MAX_SPARKS) && (n > 0); i++) {
        spark_t *s = &sparks[i];

        if (!s->active) {
            s->active = 1;
            s->life = rnd_range(20, 45);
            s->b = *at;
            set_velocity(&s->b, rnd_range(0, 255), rnd_range(speed / 4, speed));
            s->b.vx += at->vx / 2;
            s->b.vy += at->vy / 2;
            n--;
        }
    }
}

static rock_t *new_rock(void)
{
    for (int i = 0; i < MAX_ROCKS; i++) {
        if (!rocks[i].active) {
            memset(&rocks[i], 0, sizeof(rocks[i]));
            rocks[i].active = 1;
            rocks[i].ang = rnd_range(0, 255) << 8;
            rocks[i].spin = rnd_range(-300, 300);
            rocks[i].flip = rnd_range(0, 1);
            return &rocks[i];
        }
    }
    return NULL;
}

static int rocks_left(void)
{
    int n = 0;

    for (int i = 0; i < MAX_ROCKS; i++) {
        n += rocks[i].active;
    }
    for (int i = 0; i < MAX_WEDGES; i++) {
        n += wedges[i].active;
    }
    return n;
}

/* Break a rock: two smaller ones, unless it was small */
static void hit_rock(rock_t *r, int points)
{
    const body_t at = r->b;
    const int size = r->size;

    r->active = 0;
    if (points) {
        add_score(rock_points[size]);
    }
    explode(&at, 10 - 2 * size, 2 << FP);
    if (size == 2) {
        return;
    }
    for (int i = 0; i < 2; i++) {
        rock_t *n = new_rock();
        int32_t speed;

        if (n == NULL) {
            return;
        }
        n->size = size + 1;
        n->b = at;
        speed = (int32_t)isqrt((uint32_t)(at.vx * at.vx + at.vy * at.vy));
        speed = speed * rnd_range(120, 170) / 100 + rnd_range(0, 96);
        if (speed > ((size == 0) ? (5 << FP) / 2 : (7 << FP) / 2)) {
            speed = (size == 0) ? (5 << FP) / 2 : (7 << FP) / 2;
        }
        set_velocity(&n->b, heading_to(at.vx, at.vy) + rnd_range(-40, 40), speed);
    }
}

static void new_wave(void)
{
    const int n = (wave < 4) ? 4 + 2 * wave : 11;

    wave++;
    for (int i = 0; i < n; i++) {
        rock_t *r = new_rock();

        if (r == NULL) {
            break;
        }
        r->size = 0;
        /* At an edge, and not on the ship */
        if (rnd() & 1) {
            r->b.x = rnd_range(0, 1) ? 0 : WF - 1;
            r->b.y = (int32_t)rnd_range(0, H - 1) << FP;
        }
        else {
            r->b.x = (int32_t)rnd_range(0, W - 1) << FP;
            r->b.y = rnd_range(0, 1) ? 0 : HF - 1;
        }
        set_velocity(&r->b, rnd_range(0, 255), rnd_range(128, 320) + 12 * (wave < 10 ? wave : 10));
    }
    star_timer = 300;
    star_launched = 0;
}

static void kill_ship(void)
{
    static const int8_t *s = ship_shape;
    int px[9], py[9];

    explode(&ship.b, 20, 3 << FP);
    /* The ship's lines fly apart */
    for (int i = 0; i < 9; i++) {
        const int32_t sx = s[1 + 2 * i], sy = s[2 + 2 * i];

        px[i] = (int)(((sx * COS(ship.ang) - sy * SIN(ship.ang)) * SHIP_SCALE) >> 22);
        py[i] = (int)(((sx * SIN(ship.ang) + sy * COS(ship.ang)) * SHIP_SCALE) >> 22);
    }
    for (int i = 0; i < MAX_DEBRIS; i++) {
        debris_t *d = &debris[i];
        const int mx = (px[i] + px[i + 1]) / 2, my = (py[i] + py[i + 1]) / 2;

        d->active = 1;
        d->life = rnd_range(70, 110);
        d->ang = 0;
        d->spin = rnd_range(-6, 6);
        d->x0 = px[i] - mx;
        d->y0 = py[i] - my;
        d->x1 = px[i + 1] - mx;
        d->y1 = py[i + 1] - my;
        d->b.x = ship.b.x + (int32_t)mx * 256;
        d->b.y = ship.b.y + (int32_t)my * 256;
        set_velocity(&d->b, heading_to(mx, my) + rnd_range(-20, 20), rnd_range(64, 256));
        d->b.vx += ship.b.vx / 3;
        d->b.vy += ship.b.vy / 3;
    }
    ship.state = SHIP_EXPLODING;
    ship.timer = 150;
    ship.shield_on = 0;
}

/*
 * The shields bounce the ship off something (as heavy as it) that's
 * touching it, at a cost
 */
static void bounce(body_t *o, int r, int cost)
{
    int32_t dx = -dx_px(o, &ship.b), dy = -dy_px(o, &ship.b);    /* from the ship to it */
    int32_t d, nx, ny, vn, overlap;

    d = (int32_t)isqrt((uint32_t)(dx * dx + dy * dy));
    if (d == 0) {
        dx = 1;
        d = 1;
    }
    nx = dx * 256 / d;
    ny = dy * 256 / d;
    vn = ((o->vx - ship.b.vx) * nx + (o->vy - ship.b.vy) * ny) >> 8;
    if (vn < 0) {
        /* Coming together: swap their speeds along the line between them */
        o->vx -= (vn * nx) >> 8;
        o->vy -= (vn * ny) >> 8;
        ship.b.vx += (vn * nx) >> 8;
        ship.b.vy += (vn * ny) >> 8;
    }
    overlap = r - d + 1;
    if (overlap > 0) {
        o->x += (overlap * nx) / 2;
        o->y += (overlap * ny) / 2;
        ship.b.x -= (overlap * nx) / 2;
        ship.b.y -= (overlap * ny) / 2;
        wrap_pos(o);
        wrap_pos(&ship.b);
    }
    if (!ship.bump) {
        ship.shields -= cost;
    }
    ship.bump = 2;
    if (ship.shields <= 0) {
        ship.shields = 0;
        ship.shield_on = 0;
    }
}

static void fire(const body_t *from, int a, int saucers, int32_t speed, int life)
{
    const int first = saucers ? SHIP_SHOTS : 0, last = saucers ? MAX_SHOTS : SHIP_SHOTS;

    for (int i = first; i < last; i++) {
        shot_t *s = &shots[i];

        if (!s->active) {
            s->active = 1;
            s->saucers = saucers;
            s->life = life;
            s->b = *from;
            set_velocity(&s->b, a, speed);
            if (!saucers) {
                s->b.x += s->b.vx * 2;  /* from the nose */
                s->b.y += s->b.vy * 2;
                s->b.vx += from->vx;
                s->b.vy += from->vy;
            }
            return;
        }
    }
}

/* ---- the ship ---- */

static int clear_of_trouble(void)
{
    body_t centre = { WF / 2, HF / 2, 0, 0 };

    for (int i = 0; i < MAX_ROCKS; i++) {
        if (rocks[i].active && touching(&rocks[i].b, &centre, rock_r[rocks[i].size] + 70)) {
            return 0;
        }
    }
    for (int i = 0; i < MAX_WEDGES; i++) {
        if (wedges[i].active && touching(&wedges[i].b, &centre, 90)) {
            return 0;
        }
    }
    return !saucer.active || !touching(&saucer.b, &centre, 120);
}

static void update_ship(void)
{
    switch (ship.state) {
        case SHIP_EXPLODING:
            if (--ship.timer == 0) {
                if (lives > 0) {
                    lives--;            /* the next one */
                    ship.state = SHIP_WAITING;
                    ship.timer = 60;
                }
                else {
                    ship.state = SHIP_NONE;
                }
            }
            return;

        case SHIP_WAITING:
            if (ship.timer) {
                ship.timer--;
            }
            else if (clear_of_trouble()) {
                ship.state = SHIP_ALIVE;
                ship.b.x = WF / 2;
                ship.b.y = HF / 2;
                ship.b.vx = ship.b.vy = 0;
                ship.ang = 0;
                ship.shields = FULL_SHIELDS;
                pressed[K_FIRE] = 0;
            }
            return;

        case SHIP_NONE:
            return;

        default:
            break;
    }

    if (held(K_LEFT)) {
        ship.ang = (ship.ang - TURN) & 255;
    }
    if (held(K_RIGHT)) {
        ship.ang = (ship.ang + TURN) & 255;
    }

    /* Shields: they wear down while they're up, and stop the gun */
    ship.shield_on = held(K_SHIELD) && (ship.shields > 0);
    if (ship.shield_on && ((frame & 3) == 0)) {
        ship.shields--;
    }
    if (ship.bump) {
        ship.bump--;
    }

    ship.thrust = held(K_THRUST);
    if (ship.thrust) {
        const int32_t t = ship.shield_on ? THRUST / 2 : THRUST;
        int32_t speed2;

        ship.b.vx += (SIN(ship.ang) * t) >> 14;
        ship.b.vy -= (COS(ship.ang) * t) >> 14;
        speed2 = ship.b.vx * ship.b.vx + ship.b.vy * ship.b.vy;
        if (speed2 > (int32_t)MAX_SPEED * MAX_SPEED) {
            const int32_t speed = (int32_t)isqrt((uint32_t)speed2);

            ship.b.vx = ship.b.vx * MAX_SPEED / speed;
            ship.b.vy = ship.b.vy * MAX_SPEED / speed;
        }
    }
    else {
        /* It slows down by itself */
        ship.b.vx -= (ship.b.vx + ((ship.b.vx < 0) ? -63 : 63)) / 64;
        ship.b.vy -= (ship.b.vy + ((ship.b.vy < 0) ? -63 : 63)) / 64;
    }
    move(&ship.b);

    if (take(K_FIRE) && !ship.shield_on) {
        fire(&ship.b, ship.ang, 0, SHOT_SPEED, SHOT_LIFE);
    }
}

/* ---- the saucers ---- */

static void update_saucer(void)
{
    if (!saucer.active) {
        if (!playing || (ship.state == SHIP_NONE)) {
            return;
        }
        if (--saucer_timer > 0) {
            return;
        }
        saucer_timer = rnd_range(420, 900) - 25 * (wave < 12 ? wave : 12);
        saucer.active = 1;
        saucer.small = (score >= 40000) || (rnd_range(0, 99) < (int)(score / 1000) + 5 * wave);
        saucer.b.x = rnd_range(0, 1) ? 0 : WF - 1;
        saucer.b.y = (int32_t)rnd_range(60, H - 60) << FP;
        saucer.b.vx = saucer.small ? (9 << FP) / 4 : (13 << FP) / 8;
        if (saucer.b.x) {
            saucer.b.vx = -saucer.b.vx;
        }
        saucer.b.vy = 0;
        saucer.turn = rnd_range(40, 120);
        saucer.fire = 40;
        return;
    }

    /* Across the screen once, changing course now and then */
    saucer.b.x += saucer.b.vx;
    saucer.b.y += saucer.b.vy;
    if ((saucer.b.x < 0) || (saucer.b.x >= WF)) {
        saucer.active = 0;
        return;
    }
    if (saucer.b.y < 0) {
        saucer.b.y += HF;
    }
    else if (saucer.b.y >= HF) {
        saucer.b.y -= HF;
    }
    if (--saucer.turn == 0) {
        const int32_t speed = (saucer.b.vx < 0) ? -saucer.b.vx : saucer.b.vx;

        saucer.turn = rnd_range(40, 120);
        saucer.b.vy = (int32_t)rnd_range(-1, 1) * speed * 3 / 4;
    }

    if (--saucer.fire == 0) {
        int a;

        saucer.fire = saucer.small ? 35 : 50;
        if (saucer.small && (ship.state == SHIP_ALIVE)) {
            /* Aimed, and better as the score goes up */
            const int miss = 24 - (int)((score / 2500 < 20) ? score / 2500 : 20);

            a = heading_to(dx_px(&saucer.b, &ship.b), dy_px(&saucer.b, &ship.b)) +
                rnd_range(-miss, miss);
        }
        else {
            a = rnd_range(0, 255);
        }
        fire(&saucer.b, a, 1, (9 << FP) / 2, 70);
    }
}

static void hit_saucer(int points)
{
    if (points) {
        add_score(saucer.small ? 1000 : 200);
    }
    explode(&saucer.b, 14, 2 << FP);
    saucer.active = 0;
}

/* ---- the wedges ---- */

static wedge_t *new_wedge(int kind, const body_t *at, int heading)
{
    for (int i = 0; i < MAX_WEDGES; i++) {
        wedge_t *w = &wedges[i];

        if (!w->active) {
            w->active = 1;
            w->kind = kind;
            w->b = *at;
            w->heading = heading & 255;
            w->spin = heading & 255;
            return w;
        }
    }
    return NULL;
}

/* Break it up: the star into three pairs, a pair into two */
static void hit_wedge(wedge_t *w, int points)
{
    const body_t at = w->b;

    if (points) {
        add_score(wedge_points[w->kind]);
    }
    explode(&at, 8, 2 << FP);
    w->active = 0;
    if (w->kind == W_STAR) {
        for (int i = 0; i < 3; i++) {
            const int a = w->spin + i * 256 / 6 + 64;
            wedge_t *n = new_wedge(W_PAIR, &at, a);

            if (n) {
                n->spin = a - 64;
                set_velocity(&n->b, a, 3 << (FP - 1));
            }
        }
    }
    else if (w->kind == W_PAIR) {
        for (int i = 0; i < 2; i++) {
            const int a = w->spin + 128 * i;
            wedge_t *n = new_wedge(W_ONE, &at, a);

            if (n) {
                n->b.x += SIN(a) * WEDGE_OFFSET * WEDGE_SCALE >> 14;
                n->b.y -= COS(a) * WEDGE_OFFSET * WEDGE_SCALE >> 14;
                set_velocity(&n->b, a, 2 << FP);
            }
        }
    }
}

static void update_wedges(void)
{
    if (playing && (wave >= 2) && !star_launched && (--star_timer <= 0)) {
        body_t at = { 0, 0, 0, 0 };
        wedge_t *w;

        at.x = rnd_range(0, 1) ? 0 : WF - 1;
        at.y = (int32_t)rnd_range(0, H - 1) << FP;
        w = new_wedge(W_STAR, &at, 0);
        if (w) {
            w->b.vx = rnd_range(0, 1) ? 200 : -200;
            w->b.vy = rnd_range(0, 1) ? 150 : -150;
        }
        star_launched = 1;
    }

    for (int i = 0; i < MAX_WEDGES; i++) {
        wedge_t *w = &wedges[i];

        if (!w->active) {
            continue;
        }
        if (w->kind == W_STAR) {
            if (frame & 1) {
                w->spin++;
            }
        }
        else {
            /* The pieces go for the ship */
            const int rate = (w->kind == W_PAIR) ? 2 : 3;
            const int32_t speed = (w->kind == W_PAIR) ? (3 << FP) / 2 : (15 << FP) / 8;

            if (ship.state == SHIP_ALIVE) {
                const int want = heading_to(dx_px(&w->b, &ship.b), dy_px(&w->b, &ship.b));
                const int turn = (int8_t)(want - w->heading);

                w->heading += (turn > rate) ? rate : (turn < -rate) ? -rate : turn;
                w->heading &= 255;
            }
            set_velocity(&w->b, w->heading, speed);
            if (w->kind == W_PAIR) {
                w->spin += 3;
            }
            else {
                w->spin = w->heading;
            }
        }
        move(&w->b);
    }
}

/* ---- everything else ---- */

static void update_shots(void)
{
    for (int i = 0; i < MAX_SHOTS; i++) {
        shot_t *s = &shots[i];

        if (s->active) {
            move(&s->b);
            if (--s->life == 0) {
                s->active = 0;
            }
        }
    }
}

static void update_rocks(void)
{
    for (int i = 0; i < MAX_ROCKS; i++) {
        rock_t *r = &rocks[i];

        if (r->active) {
            move(&r->b);
            r->ang += r->spin;
        }
    }
}

static void update_bits(void)
{
    for (int i = 0; i < MAX_SPARKS; i++) {
        spark_t *s = &sparks[i];

        if (s->active) {
            move(&s->b);
            if (--s->life == 0) {
                s->active = 0;
            }
        }
    }
    for (int i = 0; i < MAX_DEBRIS; i++) {
        debris_t *d = &debris[i];

        if (d->active) {
            move(&d->b);
            d->ang += d->spin;
            if (--d->life == 0) {
                d->active = 0;
            }
        }
    }
}

static void collisions(void)
{
    const int alive = (ship.state == SHIP_ALIVE);

    /* Shots */
    for (int i = 0; i < MAX_SHOTS; i++) {
        shot_t *s = &shots[i];

        for (int j = 0; s->active && (j < MAX_ROCKS); j++) {
            if (rocks[j].active && touching(&s->b, &rocks[j].b, rock_r[rocks[j].size])) {
                s->active = 0;
                hit_rock(&rocks[j], !s->saucers);
            }
        }
        if (!s->active) {
            continue;
        }
        if (!s->saucers) {
            if (saucer.active && touching(&s->b, &saucer.b, saucer.small ? 7 : 13)) {
                s->active = 0;
                hit_saucer(1);
                continue;
            }
            for (int j = 0; s->active && (j < MAX_WEDGES); j++) {
                if (wedges[j].active && touching(&s->b, &wedges[j].b, wedge_r[wedges[j].kind])) {
                    s->active = 0;
                    hit_wedge(&wedges[j], 1);
                }
            }
        }
        else if (alive && touching(&s->b, &ship.b, ship.shield_on ? 17 : SHIP_R)) {
            s->active = 0;
            if (ship.shield_on) {
                ship.shields -= 31;     /* the shields take it */
                if (ship.shields < 0) {
                    ship.shields = 0;
                }
            }
            else {
                kill_ship();
            }
        }
    }

    /* The saucer and the rocks */
    for (int j = 0; saucer.active && (j < MAX_ROCKS); j++) {
        if (rocks[j].active && touching(&saucer.b, &rocks[j].b, rock_r[rocks[j].size] + 8)) {
            hit_rock(&rocks[j], 0);
            hit_saucer(0);
        }
    }

    if (!alive) {
        return;
    }

    /* The ship and the rocks, the saucer and the wedges */
    for (int j = 0; (ship.state == SHIP_ALIVE) && (j < MAX_ROCKS); j++) {
        rock_t *r = &rocks[j];
        const int reach = rock_r[r->size] + (ship.shield_on ? 15 : SHIP_R - 2);

        if (r->active && touching(&ship.b, &r->b, reach)) {
            if (ship.shield_on) {
                bounce(&r->b, reach, 8);
            }
            else {
                hit_rock(r, 1);
                kill_ship();
            }
        }
    }
    if ((ship.state == SHIP_ALIVE) && saucer.active &&
        touching(&ship.b, &saucer.b, (saucer.small ? 6 : 12) + (ship.shield_on ? 15 : SHIP_R))) {
        if (ship.shield_on && (ship.shields >= 128)) {
            ship.shields -= 128;
            hit_saucer(1);
        }
        else {
            hit_saucer(1);
            kill_ship();
        }
    }
    for (int j = 0; (ship.state == SHIP_ALIVE) && (j < MAX_WEDGES); j++) {
        wedge_t *w = &wedges[j];
        const int reach = wedge_r[w->kind] + (ship.shield_on ? 15 : SHIP_R - 2);

        if (w->active && touching(&ship.b, &w->b, reach)) {
            if (ship.shield_on) {
                bounce(&w->b, reach, 8);
                if (w->kind != W_STAR) {
                    w->heading = heading_to(w->b.vx, w->b.vy);
                }
            }
            else {
                hit_wedge(w, 1);
                kill_ship();
            }
        }
    }
}

static void clear_all(void)
{
    memset(rocks, 0, sizeof(rocks));
    memset(shots, 0, sizeof(shots));
    memset(sparks, 0, sizeof(sparks));
    memset(wedges, 0, sizeof(wedges));
    memset(debris, 0, sizeof(debris));
    memset(&saucer, 0, sizeof(saucer));
}

static void start_game(void)
{
    clear_all();
    playing = 1;
    score = 0;
    next_bonus = BONUS_EVERY;
    lives = START_LIVES;
    wave = 0;
    saucer_timer = 900;
    memset(&ship, 0, sizeof(ship));
    ship.state = SHIP_WAITING;
    ship.timer = 30;
    lives--;                            /* the one that's about to appear (lives: the ones to come) */
    new_wave();
}

static void start_attract(void)
{
    clear_all();
    playing = 0;
    wave = 0;
    memset(&ship, 0, sizeof(ship));
    ship.state = SHIP_NONE;
    new_wave();
}

static void update(void)
{
    frame++;
    update_ship();
    update_rocks();
    update_shots();
    update_saucer();
    update_wedges();
    update_bits();
    collisions();

    if (rocks_left() == 0) {
        if (wave_timer == 0) {
            wave_timer = 120;
        }
        else if (--wave_timer == 0) {
            new_wave();
        }
    }
}

/* ---- drawing it ---- */

static void draw_world(void)
{
    for (int i = 0; i < MAX_ROCKS; i++) {
        const rock_t *r = &rocks[i];

        if (r->active) {
            draw_shape(rock_shape, PX(r->b.x), PX(r->b.y), (int)(r->ang >> 8),
                       rock_scale[r->size], r->flip, rock_r[r->size] + 6, C_ROCK);
        }
    }

    for (int i = 0; i < MAX_WEDGES; i++) {
        const wedge_t *w = &wedges[i];
        const int n = (w->kind == W_STAR) ? 6 : (w->kind == W_PAIR) ? 2 : 1;

        if (!w->active) {
            continue;
        }
        for (int k = 0; k < n; k++) {
            const int a = w->spin + k * 256 / n;
            int x = PX(w->b.x), y = PX(w->b.y);

            if (w->kind == W_STAR) {
                /*
                 * Pointing in, their tips in the middle: their wings meet,
                 * in a hexagon (the wings are at tan 30 degrees)
                 */
                x += (int)((SIN(a) * 32 * WEDGE_SCALE) >> 22);
                y -= (int)((COS(a) * 32 * WEDGE_SCALE) >> 22);
                draw_shape(wedge_shape, x, y, a + 128, WEDGE_SCALE, 0, 22, C_WEDGE);
            }
            else {
                /* A pair: back to back, their wings meeting in the middle */
                if (n > 1) {
                    x += (int)((SIN(a) * WEDGE_OFFSET * WEDGE_SCALE) >> 22);
                    y -= (int)((COS(a) * WEDGE_OFFSET * WEDGE_SCALE) >> 22);
                }
                draw_shape(wedge_shape, x, y, a, WEDGE_SCALE, 0, 16, C_WEDGE);
            }
        }
    }

    if (saucer.active) {
        draw_shape(saucer_shape, PX(saucer.b.x), PX(saucer.b.y), 0, saucer.small ? 128 : 256,
                   0, 16, C_SAUCER);
    }

    for (int i = 0; i < MAX_SHOTS; i++) {
        const shot_t *s = &shots[i];

        if (s->active) {
            const int x = PX(s->b.x), y = PX(s->b.y);

            dot(x, y, s->saucers ? C_SAUCER : C_WHITE);
            dot(x, y + 1, s->saucers ? C_SAUCER : C_WHITE);
        }
    }

    if (ship.state == SHIP_ALIVE) {
        const int x = PX(ship.b.x), y = PX(ship.b.y);

        draw_shape(ship_shape, x, y, ship.ang, SHIP_SCALE, 0, 14, C_WHITE);
        if (ship.thrust && (frame & 2)) {
            draw_shape(flame_shape, x, y, ship.ang, SHIP_SCALE, 0, 14, C_FLAME);
        }
        if (ship.shield_on) {
            draw_shape(shield_shape, x, y, frame, 256, 0, 20,
                       (ship.shields > 48 || (frame & 4)) ? C_SHIELD : C_BAR);
        }
    }

    for (int i = 0; i < MAX_DEBRIS; i++) {
        const debris_t *d = &debris[i];

        if (d->active) {
            const int32_t s = SIN(d->ang), c = COS(d->ang);
            const int x = PX(d->b.x), y = PX(d->b.y);
            const int x0 = (int)((d->x0 * c - d->y0 * s) >> 14), y0 = (int)((d->x0 * s + d->y0 * c) >> 14);
            const int x1 = (int)((d->x1 * c - d->y1 * s) >> 14), y1 = (int)((d->x1 * s + d->y1 * c) >> 14);

            line(x + x0, y + y0, x + x1, y + y1, (d->life > 40) ? C_WHITE : (d->life > 20) ? C_SPARK2 : C_SPARK3);
        }
    }

    for (int i = 0; i < MAX_SPARKS; i++) {
        const spark_t *s = &sparks[i];

        if (s->active) {
            dot(PX(s->b.x), PX(s->b.y), (s->life > 30) ? C_SPARK1 : (s->life > 18) ? C_SPARK2 :
                                        (s->life > 8) ? C_SPARK3 : C_SPARK4);
        }
    }
}

static void draw_hud(void)
{
    char buf[24];

    snprintf(buf, sizeof(buf), "%02lu", score);
    text(buf, 20, 12, 3, C_WHITE);

    snprintf(buf, sizeof(buf), "%02lu", high[0]);
    text_centred(buf, 12, 2, C_DIM);

    for (int i = 0; i < lives && i < MAX_LIVES; i++) {
        draw_shape(ship_shape, 28 + i * 16, 50, 0, 28, 0, 0, C_WHITE);
    }

    /* Shield power */
    if (ship.state == SHIP_ALIVE || ship.state == SHIP_WAITING) {
        const int len = (ship.state == SHIP_ALIVE) ? ship.shields * 100 / FULL_SHIELDS : 100;

        if (len > 0) {
            line(20, 66, 20 + len, 66, C_BAR);
            line(20, 67, 20 + len, 67, C_BAR);
        }
    }
}

static void add_high_score(void)
{
    for (int i = 0; i < 5; i++) {
        if (score > high[i]) {
            memmove(&high[i + 1], &high[i], (4 - i) * sizeof(high[0]));
            high[i] = score;
            return;
        }
    }
}

static void draw_attract(void)
{
    char buf[32];

    text_centred("ROIDS DELUXE", 90, 6, C_TITLE);
    text_centred("HIGH SCORES", 180, 2, C_WHITE);
    for (int i = 0; i < 5; i++) {
        snprintf(buf, sizeof(buf), "%d.  %6lu", i + 1, high[i]);
        text_centred(buf, 210 + 22 * i, 2, high[i] ? C_WHITE : C_DIM);
    }
    text_centred("ARROWS TURN AND THRUST", 350, 2, C_DIM);
    text_centred("SPACE FIRES   DOWN SHIELDS", 374, 2, C_DIM);
    if ((frame / 30) & 1) {
        text_centred("PRESS SPACE TO PLAY", 418, 2, C_WHITE);
    }
    text_centred("ESC QUITS", 446, 1, C_DIM);
}

/* ---------------------------------------------------------------------- */
/* The test picture                                                       */
/* ---------------------------------------------------------------------- */

static void test_picture(void)
{
    uint32_t last = ticks(), frames = 0, fps = 0;
    int a = 0;
    char buf[96];

    for (;;) {
        read_keys();
        if (take(K_QUIT) || take(K_FIRE) || !gfx_ok) {
            return;
        }

        begin_frame();
        line(0, 0, W - 1, 0, C_WHITE);
        line(W - 1, 0, W - 1, H - 1, C_WHITE);
        line(W - 1, H - 1, 0, H - 1, C_WHITE);
        line(0, H - 1, 0, 0, C_WHITE);
        for (int c = 0; c < 16; c++) {
            for (int k = 0; k < 4; k++) {
                line(40 + c * 12 + k, 380, 40 + c * 12 + k, 440, c);
            }
        }
        /* Lines every way from the middle, turning */
        for (int i = 0; i < 32; i++) {
            const int b = a + i * 8;

            line(W / 2, 200, W / 2 + (int)((SIN(b) * 150) >> 14), 200 - (int)((COS(b) * 150) >> 14),
                 1 + (i % 13));
        }
        text("ABCDEFGHIJKLMNOPQRSTUVWXYZ", 20, 20, 2, C_WHITE);
        text("0123456789 -.:!", 20, 44, 2, C_TITLE);
        snprintf(buf, sizeof(buf), "%lu FRAMES A SECOND", (unsigned long)fps);
        text(buf, 260, 400, 2, C_WHITE);
        text("ESC OR SPACE STOPS", 260, 430, 1, C_DIM);
        end_frame();

        a++;
        frames++;
        if (ticks() - last >= 1000) {
            fps = frames;
            frames = 0;
            last = ticks();
        }
    }
}

/* ---------------------------------------------------------------------- */

static void run(void)
{
    uint32_t last = ticks(), acc = 0;
    int paused = 0, over = 0;

    start_attract();
    for (;;) {
        uint32_t now;
        int steps = 0;

        read_keys();
        if (!gfx_ok) {
            return;
        }

        if (!playing) {
            if (take(K_QUIT)) {
                return;
            }
            if (take(K_FIRE) || take(K_START)) {
                start_game();
                over = 0;
                paused = 0;
            }
        }
        else {
            if (take(K_QUIT)) {
                add_high_score();
                start_attract();
                continue;
            }
            if (take(K_PAUSE)) {
                paused = !paused;
            }
            if ((ship.state == SHIP_NONE) && !over) {
                over = 240;             /* GAME OVER for a while */
            }
        }

        /* The game runs at 60 frames a second, whatever the drawing does */
        now = ticks();
        acc += (now - last) * 60;
        last = now;
        if (paused) {
            acc = 0;
        }
        while ((acc >= 1000) && (steps < 4)) {
            update();
            acc -= 1000;
            steps++;
            if (over && (--over == 0)) {
                add_high_score();
                start_attract();
                break;
            }
        }
        if (acc >= 1000) {
            acc = 0;
        }

        begin_frame();
        draw_world();
        if (playing) {
            draw_hud();
            if (over) {
                text_centred("GAME OVER", 200, 5, C_WHITE);
            }
            else if (paused) {
                text_centred("PAUSED", 200, 4, C_WHITE);
            }
        }
        else {
            draw_attract();
        }
        end_frame();
    }
}

int main(int argc, char *argv[])
{
    const char *problem = NULL;
    int test = 0;

    if ((argc == 2) && (strcmp(argv[1], "-t") == 0)) {
        test = 1;
    }
    else if (argc != 1) {
        fprintf(stderr, "usage: roids [-t]\n");
        return 1;
    }

    con_fd = open("//con", O_WRONLY, 0);
    if (con_fd < 0) {
        fprintf(stderr, "roids: there's no ACRTC-3 screen (//con)\n");
        return 1;
    }
    if (keys_start() != 0) {
        fprintf(stderr, "roids: %s\n", (errno == ENOSYS) ? "this ROM doesn't have key events (BIOS_KEYS)"
                                                          : "it needs the PS/2 keyboard");
        close(con_fd);
        return 1;
    }
    rng ^= ticks() * 2654435761UL;
    if (rng == 0) {
        rng = 1;
    }

    /* The console's alternate screen, no cursor; then the card is ours */
    con_write("\033[?1049h\033[?25l");
    if (!wait_status(SR_CED | SR_WFE)) {
        problem = "the video card isn't responding";
        goto done;
    }
    HW_AR(AR_FIFO);
    write_palette();
    for (int i = 0; i < PAGES; i++) {
        clear_page(i);
    }
    show_page(0);
    shown = 0;
    back = 1;

    if (test) {
        test_picture();
    }
    else {
        run();
    }
    if (!gfx_ok) {
        problem = "the video card stopped taking commands";
    }

done:
    keys_stop();
    if (gfx_ok) {
        (void)wait_status(SR_CED | SR_WFE);
    }
    con_write("\033[?1049l\033[?25h");
    close(con_fd);

    if (problem != NULL) {
        fprintf(stderr, "roids: %s\n", problem);
        return 1;
    }
    return 0;
}
