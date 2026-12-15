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
 * Drawing on the ACRTC-3's screen (an HD63484 and a 16-colour RAMDAC),
 * from a program: 640 x 480, 16 colours.
 *
 *   if (acrtc3_open() != 0) {
 *       fprintf(stderr, "%s\n", acrtc3_error());
 *       return 1;
 *   }
 *   acrtc3_colour(ACRTC3_WHITE);
 *   acrtc3_line(0, 0, 639, 479);
 *   acrtc3_text("HELLO", 100, 100, 3);
 *   ...
 *   acrtc3_close();
 *
 * acrtc3_open() takes the screen from the console (its alternate screen,
 * as a full-screen program does), and acrtc3_close() gives it back, with
 * the console's colours; it's given back anyway when the program ends.
 *
 * x goes across and y down, from (0, 0) at the top left; everything's
 * clipped to the screen. Lines, dots, rectangles, circles and text are
 * drawn by the card, in the colour from acrtc3_colour(); a row of pixels
 * of any colours is written with acrtc3_pixels().
 *
 * For moving pictures there are pages (acrtc3_pages()): each picture is
 * drawn between acrtc3_frame_begin() and acrtc3_frame_end() on a page
 * that isn't on the screen, then shown. With three pages a page is never
 * drawn on while it might still be on the screen, so nothing's ever seen
 * half drawn. A page can be cleared for each picture, or have just the
 * last picture's lines and rectangles rubbed out (drawn again in the
 * background colour), which is much quicker when they don't cover much.
 */

#ifndef _ACRTC3_H_
#define _ACRTC3_H_

#include <stdint.h>

#define ACRTC3_WIDTH    640
#define ACRTC3_HEIGHT   480
#define ACRTC3_COLOURS  16

/* The colours as acrtc3_open() sets them (the console's, VGA's 16) */
enum {
    ACRTC3_BLACK, ACRTC3_BLUE, ACRTC3_GREEN, ACRTC3_CYAN,
    ACRTC3_RED, ACRTC3_MAGENTA, ACRTC3_BROWN, ACRTC3_LIGHT_GREY,
    ACRTC3_DARK_GREY, ACRTC3_LIGHT_BLUE, ACRTC3_LIGHT_GREEN, ACRTC3_LIGHT_CYAN,
    ACRTC3_LIGHT_RED, ACRTC3_LIGHT_MAGENTA, ACRTC3_YELLOW, ACRTC3_WHITE
};

/* The screen */
int acrtc3_open(void);                  /* 0, or -1: acrtc3_error() says why */
void acrtc3_close(void);
const char *acrtc3_error(void);
int acrtc3_ok(void);                    /* 0 once the card's stopped answering */
void acrtc3_wait(void);                 /* until the card's drawn everything sent */

/* Colours: red, green and blue 0-255 */
void acrtc3_palette(const uint8_t rgb[ACRTC3_COLOURS][3]);
void acrtc3_set_palette(int colour, uint8_t r, uint8_t g, uint8_t b);
void acrtc3_colour(int colour);         /* for what's drawn next */
void acrtc3_background(int colour);     /* for clearing and rubbing out: 0 to start with */
void acrtc3_clear(void);                /* the page being drawn on, in the background colour */

/* Drawing, in the current colour */
void acrtc3_dot(int x, int y);
void acrtc3_line(int x0, int y0, int x1, int y1);
void acrtc3_lines(const int16_t *xy, int points, int closed);  /* x, y, x, y, ... */
void acrtc3_rect(int x, int y, int w, int h);
void acrtc3_fill(int x, int y, int w, int h);
void acrtc3_circle(int x, int y, int r);
void acrtc3_text(const char *s, int x, int y, int scale);      /* 6 x 7 pixels a letter at 1 */
int acrtc3_text_width(const char *s, int scale);

/* A row of pixels, of any colours (0-15), from (x, y) to the right */
void acrtc3_pixels(int x, int y, int n, const uint8_t *colours);

/* Pages and frames */
enum {
    ACRTC3_KEEP,                        /* a page keeps what was drawn on it */
    ACRTC3_CLEAR,                       /* it's cleared for each picture */
    ACRTC3_RUB_OUT                      /* its last picture's lines and rectangles are rubbed out */
};
int acrtc3_pages(int pages, int mode);  /* 1 (to start with), 2 or 3; 0, or -1 */
void acrtc3_frame_begin(void);
void acrtc3_frame_end(void);            /* and show it */

#endif
