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

/* acrtc3: lines, dots, rectangles and circles, clipped to the screen */

#include "acrtc3_int.h"

#define W   ACRTC3_WIDTH
#define H   ACRTC3_HEIGHT

enum { OUT_L = 1, OUT_R = 2, OUT_T = 4, OUT_B = 8 };

static int outcode(long x, long y)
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
static int clip(long *x0, long *y0, long *x1, long *y1)
{
    int c0 = outcode(*x0, *y0), c1 = outcode(*x1, *y1);

    for (;;) {
        long x, y;
        int c;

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

void acrtc3_line(int x0, int y0, int x1, int y1)
{
    long a = x0, b = y0, c = x1, d = y1;

    if (!acrtc3_s.open || !clip(&a, &b, &c, &d)) {
        return;
    }
    acrtc3__card_colour(acrtc3_s.colour);
    acrtc3__raw_line((int)a, (int)b, (int)c, (int)d);
    if (acrtc3__mark) {
        acrtc3__mark((int)a, (int)b, (int)c, (int)d);
    }
}

void acrtc3_dot(int x, int y)
{
    acrtc3_line(x, y, x, y);
}

void acrtc3_lines(const int16_t *xy, int points, int closed)
{
    for (int i = 1; i < points; i++) {
        acrtc3_line(xy[2 * i - 2], xy[2 * i - 1], xy[2 * i], xy[2 * i + 1]);
    }
    if (closed && (points > 2)) {
        acrtc3_line(xy[2 * points - 2], xy[2 * points - 1], xy[0], xy[1]);
    }
}

void acrtc3_rect(int x, int y, int w, int h)
{
    const int r = x + w - 1, b = y + h - 1;

    if ((w <= 0) || (h <= 0)) {
        return;
    }
    if ((w == 1) || (h == 1)) {
        acrtc3_line(x, y, r, b);
        return;
    }
    acrtc3_line(x, y, r, y);
    acrtc3_line(r, y, r, b);
    acrtc3_line(r, b, x, b);
    acrtc3_line(x, b, x, y);
}

void acrtc3_fill(int x, int y, int w, int h)
{
    /* Clipped */
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > W) {
        w = W - x;
    }
    if (y + h > H) {
        h = H - y;
    }
    if (!acrtc3_s.open || (w <= 0) || (h <= 0)) {
        return;
    }
    acrtc3__card_colour(acrtc3_s.colour);
    acrtc3__raw_fill(x, y, w, h);
    if (acrtc3__mark) {
        acrtc3__mark(x, y, -w, h);
    }
}

/* sin, for 64 to a quarter turn, 16384 = 1 */
static const int16_t sin_q[65] = {
        0,   402,   804,  1205,  1606,  2006,  2404,  2801,  3196,  3590,  3981,  4370,
     4756,  5139,  5520,  5897,  6270,  6639,  7005,  7366,  7723,  8076,  8423,  8765,
     9102,  9434,  9760, 10080, 10394, 10702, 11003, 11297, 11585, 11866, 12140, 12406,
    12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
    15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261,
    16305, 16340, 16364, 16379, 16384
};

static long isin(int a)                 /* 256 to a turn */
{
    a &= 255;
    if (a < 64) {
        return sin_q[a];
    }
    if (a < 128) {
        return sin_q[128 - a];
    }
    if (a < 192) {
        return -sin_q[a - 128];
    }
    return -sin_q[256 - a];
}

void acrtc3_circle(int x, int y, int r)
{
    /* As a polygon, with more sides as it gets bigger */
    const int step = (r < 8) ? 16 : (r < 40) ? 8 : (r < 120) ? 4 : 2;
    int px, py;

    if (r <= 0) {
        acrtc3_dot(x, y);
        return;
    }
    px = x + r;
    py = y;
    for (int a = step; a <= 256; a += step) {
        const int nx = x + (int)((r * isin(a + 64) + 8192) >> 14);
        const int ny = y + (int)((r * isin(a) + 8192) >> 14);

        acrtc3_line(px, py, nx, ny);
        px = nx;
        py = ny;
    }
}
