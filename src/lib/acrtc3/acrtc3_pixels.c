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

/* acrtc3: rows of pixels, of any colours */

#include "acrtc3_int.h"

/*
 * Whole words (four pixels, the leftmost in the low bits) are written
 * straight into video memory (DWT); a few pixels either side, as dots
 */
void acrtc3_pixels(int x, int y, int n, const uint8_t *colours)
{
    int xa, xb;

    if (!acrtc3_s.open || (y < 0) || (y >= ACRTC3_HEIGHT)) {
        return;
    }
    if (x < 0) {
        colours -= x;
        n += x;
        x = 0;
    }
    if (x + n > ACRTC3_WIDTH) {
        n = ACRTC3_WIDTH - x;
    }
    if (n <= 0) {
        return;
    }

    xa = (x + 3) & ~3;
    xb = (x + n) & ~3;
    if (xb <= xa) {
        xa = xb = x + n;                /* (no whole words: all dots) */
    }
    for (int px = x; px < xa; px++) {
        acrtc3__card_colour(colours[px - x] & 0x0f);
        acrtc3__raw_line(px, y, px, y);
    }
    if (xb > xa) {
        acrtc3__set_rwp(acrtc3_page_addr[acrtc3_s.draw] + (uint32_t)y * LINE_WORDS +
                        (uint32_t)(xa >> 2));
        acrtc3__put(CMD_DWT);
        acrtc3__put((uint16_t)(((xb - xa) >> 2) - 1));
        acrtc3__put(0);
        for (int px = xa; px < xb; px += 4) {
            const uint8_t *c = &colours[px - x];

            acrtc3__put((uint16_t)((c[3] & 0x0f) << 12 | (c[2] & 0x0f) << 8 |
                                   (c[1] & 0x0f) << 4 | (c[0] & 0x0f)));
        }
    }
    for (int px = (xb > xa) ? xb : x + n; px < x + n; px++) {
        acrtc3__card_colour(colours[px - x] & 0x0f);
        acrtc3__raw_line(px, y, px, y);
    }
}
