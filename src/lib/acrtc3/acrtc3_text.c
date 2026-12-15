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

/* acrtc3: text, in a vector font */

#include <string.h>
#include "acrtc3_int.h"

/*
 * A 4 x 6 grid (y down), strokes of points ("xy" pairs) split by spaces,
 * as the vector arcade games drew them. Lower case is drawn as capitals.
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
    ['+'] = "0343 2125",
    ['*'] = "1531 1135 0343",
    ['/'] = "0640",
    ['\\'] = "0046",
    ['='] = "0242 0444",
    ['<'] = "400346",
    ['>'] = "004306",
    ['('] = "30121436",
    [')'] = "10323416",
    ['['] = "30101636",
    [']'] = "10303616",
    ['.'] = "2526",
    [','] = "2516",
    [':'] = "2122 2425",
    [';'] = "2122 2415",
    ['!'] = "2024 2526",
    ['?'] = "0110304142322324 2526",
    ['\''] = "2021",
    ['"'] = "1011 3031",
    ['_'] = "0646",
    ['#'] = "1016 3036 0242 0444",
    ['%'] = "0640 0011 3546",
    ['$'] = "40000343460606 2026",
    ['&'] = "4612112031320405162644",
    ['@'] = "34321214344440000646",
    ['^'] = "032043",
    ['|'] = "2026",
};

int acrtc3_text_width(const char *s, int scale)
{
    const int n = (int)strlen(s);

    return n ? (n * 6 - 2) * scale : 0;
}

void acrtc3_text(const char *s, int x, int y, int scale)
{
    if (scale < 1) {
        scale = 1;
    }
    for (; *s; s++, x += 6 * scale) {
        int ch = (unsigned char)*s;
        const char *g;
        int have = 0, lx = 0, ly = 0;

        if ((ch >= 'a') && (ch <= 'z')) {
            ch -= 'a' - 'A';
        }
        g = (ch < 128) ? glyphs[ch] : NULL;
        if (g == NULL) {
            continue;
        }
        while (*g) {
            int gx, gy;

            if (*g == ' ') {
                have = 0;
                g++;
                continue;
            }
            gx = x + (g[0] - '0') * scale;
            gy = y + (g[1] - '0') * scale;
            if (have) {
                acrtc3_line(lx, ly, gx, gy);
            }
            lx = gx;
            ly = gy;
            have = 1;
            g += 2;
        }
    }
}
