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

/* acrtc3: the screen, the card, colours, and the lines and fills underneath it all */

#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "acrtc3_int.h"

#define DAC_WRITE_ADDR  0
#define DAC_PALETTE     1
#define DAC_PIXEL_MASK  2

acrtc3_state_t acrtc3_s;

/* Three pages fit in the 512KB of video memory: a picture is 76800 words */
const uint32_t acrtc3_page_addr[MAX_PAGES] = { 0x00000, 0x13000, 0x26000 };

void (*acrtc3__mark)(int x0, int y0, int x1, int y1);

/* The console's colours (CGA's) */
static const uint8_t console_palette[ACRTC3_COLOURS][3] = {
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0xaa}, {0x00, 0xaa, 0x00}, {0x00, 0xaa, 0xaa},
    {0xaa, 0x00, 0x00}, {0xaa, 0x00, 0xaa}, {0xaa, 0x55, 0x00}, {0xaa, 0xaa, 0xaa},
    {0x55, 0x55, 0x55}, {0x55, 0x55, 0xff}, {0x55, 0xff, 0x55}, {0x55, 0xff, 0xff},
    {0xff, 0x55, 0x55}, {0xff, 0x55, 0xff}, {0xff, 0xff, 0x55}, {0xff, 0xff, 0xff},
};

static void con_write(const char *str)
{
    if (acrtc3_s.con_fd >= 0) {
        (void)write(acrtc3_s.con_fd, (void *)str, strlen(str));
    }
}

int acrtc3__wait_status(uint16_t mask)
{
    for (long n = 0; n < POLL_LIMIT; n++) {
        if ((HW_SR() & mask) == mask) {
            return 1;
        }
    }
    return 0;
}

static void stopped(void)
{
    acrtc3_s.ok = 0;
    acrtc3_s.error = "the video card stopped taking commands";
}

/*
 * A word into the FIFO. The status is only read when the words there's
 * known to be room for have gone: an empty FIFO has room for FIFO_WORDS.
 */
void acrtc3__put(uint16_t w)
{
    if (!acrtc3_s.ok) {
        return;
    }
    if (acrtc3_s.fifo_room == 0) {
        long n = 0;

        for (;;) {
            const uint16_t st = HW_SR();

            if (st & SR_WFE) {
                acrtc3_s.fifo_room = FIFO_WORDS;
                break;
            }
            if (st & SR_WFR) {
                acrtc3_s.fifo_room = 1;
                break;
            }
            if (++n > POLL_LIMIT) {
                stopped();
                return;
            }
        }
    }
    HW_DR(w);
    acrtc3_s.fifo_room--;
}

static uint16_t solid(int colour)
{
    return (uint16_t)((colour & 0x0f) * 0x1111);
}

static uint16_t ptr_hi(uint32_t addr)
{
    return (uint16_t)((1 << 14) | ((addr >> 12) & 0xff));  /* DN 1: the base screen */
}

static uint16_t ptr_lo(uint32_t addr)
{
    return (uint16_t)((addr & 0xfff) << 4);
}

void acrtc3__set_rwp(uint32_t addr)
{
    acrtc3__put(CMD_WPR | PR_RWPH);
    acrtc3__put(ptr_hi(addr));
    acrtc3__put(CMD_WPR | PR_RWPL);
    acrtc3__put(ptr_lo(addr));
}

/* Drawing's relative to this page's top left */
void acrtc3__origin(int page)
{
    const uint32_t addr = acrtc3_page_addr[page];

    acrtc3__put(CMD_ORG);
    acrtc3__put(ptr_hi(addr));
    acrtc3__put(ptr_lo(addr));
    acrtc3_s.pen_x = acrtc3_s.pen_y = -30000;
}

void acrtc3__show_page(int page)
{
    const uint32_t addr = acrtc3_page_addr[page];

    /* The low word first: it's the one that changes least */
    HW_AR(AR_SARL1);
    HW_DR((uint16_t)(addr & 0xffff));
    HW_AR(AR_SARH1);
    HW_DR((uint16_t)((addr >> 16) & 0x0f));
    HW_AR(AR_FIFO);
    acrtc3_s.fifo_room = 0;
}

void acrtc3__clear_page(int page, int colour)
{
    acrtc3__set_rwp(acrtc3_page_addr[page]);
    acrtc3__put(CMD_CLR);
    acrtc3__put(solid(colour));
    acrtc3__put(LINE_WORDS - 1);
    acrtc3__put((uint16_t)-(ACRTC3_HEIGHT - 1));
}

/* CL0 and CL1 both: the pattern then doesn't matter */
void acrtc3__card_colour(int colour)
{
    if (colour != acrtc3_s.card_colour) {
        acrtc3__put(CMD_WPR | PR_CL0);
        acrtc3__put(solid(colour));
        acrtc3__put(CMD_WPR | PR_CL1);
        acrtc3__put(solid(colour));
        acrtc3_s.card_colour = colour;
    }
}

/* A line that's on the screen, in the card's colour: the move's left out if the pen's there */
void acrtc3__raw_line(int x0, int y0, int x1, int y1)
{
    if ((x0 != acrtc3_s.pen_x) || (y0 != acrtc3_s.pen_y)) {
        acrtc3__put(CMD_AMOVE);
        acrtc3__put((uint16_t)x0);
        acrtc3__put((uint16_t)-y0);         /* the card's y goes up */
    }
    acrtc3__put(CMD_ALINE);
    acrtc3__put((uint16_t)x1);
    acrtc3__put((uint16_t)-y1);
    acrtc3_s.pen_x = x1;
    acrtc3_s.pen_y = y1;
}

/*
 * A filled rectangle that's on the screen, in the card's colour: whole
 * words (four pixels) cleared, and the columns either side as lines
 */
void acrtc3__raw_fill(int x, int y, int w, int h)
{
    const int xa = (x + 3) & ~3, xb = (x + w) & ~3;

    if (xb <= xa) {
        for (int px = x; px < x + w; px++) {
            acrtc3__raw_line(px, y, px, y + h - 1);
        }
        return;
    }
    acrtc3__set_rwp(acrtc3_page_addr[acrtc3_s.draw] + (uint32_t)y * LINE_WORDS + (uint32_t)(xa >> 2));
    acrtc3__put(CMD_CLR);
    acrtc3__put(solid(acrtc3_s.card_colour));
    acrtc3__put((uint16_t)(((xb - xa) >> 2) - 1));
    acrtc3__put((uint16_t)-(h - 1));
    for (int px = x; px < xa; px++) {
        acrtc3__raw_line(px, y, px, y + h - 1);
    }
    for (int px = xb; px < x + w; px++) {
        acrtc3__raw_line(px, y, px, y + h - 1);
    }
}

static void dac_write(int reg, uint8_t val)
{
    HW_DAC(reg, val);
    for (volatile int i = 0; i < 4; i++) {
    }
}

void acrtc3_set_palette(int colour, uint8_t r, uint8_t g, uint8_t b)
{
    if (!acrtc3_s.open) {
        return;
    }
    dac_write(DAC_WRITE_ADDR, (uint8_t)(colour & 0x0f));
    dac_write(DAC_PALETTE, r >> 2);         /* the RAMDAC has 6 bits */
    dac_write(DAC_PALETTE, g >> 2);
    dac_write(DAC_PALETTE, b >> 2);
}

void acrtc3_palette(const uint8_t rgb[ACRTC3_COLOURS][3])
{
    if (!acrtc3_s.open) {
        return;
    }
    dac_write(DAC_PIXEL_MASK, 0x0f);
    dac_write(DAC_WRITE_ADDR, 0);
    for (int i = 0; i < ACRTC3_COLOURS; i++) {
        for (int c = 0; c < 3; c++) {
            dac_write(DAC_PALETTE, rgb[i][c] >> 2);
        }
    }
}

int acrtc3_open(void)
{
    if (acrtc3_s.open) {
        return 0;
    }
    memset(&acrtc3_s, 0, sizeof(acrtc3_s));
    acrtc3_s.con_fd = open("//con", O_WRONLY, 0);
    if (acrtc3_s.con_fd < 0) {
        acrtc3_s.error = "there's no ACRTC-3 screen (//con)";
        return -1;
    }

    /* The console's alternate screen (cleared), no cursor: then the card's ours */
    con_write("\033[?1049h\033[?25l");
    if (!acrtc3__wait_status(SR_CED | SR_WFE)) {
        con_write("\033[?1049l\033[?25h");
        close(acrtc3_s.con_fd);
        acrtc3_s.con_fd = -1;
        acrtc3_s.error = "the video card isn't responding";
        return -1;
    }
    HW_AR(AR_FIFO);

    acrtc3_s.open = 1;
    acrtc3_s.ok = 1;
    acrtc3_s.error = "";
    acrtc3_s.colour = ACRTC3_WHITE;
    acrtc3_s.card_colour = -1;
    acrtc3_s.background = ACRTC3_BLACK;
    acrtc3_s.pages = 1;
    acrtc3_s.mode = ACRTC3_KEEP;
    acrtc3__mark = NULL;
    acrtc3_palette(console_palette);
    acrtc3__show_page(0);
    acrtc3__origin(0);
    return 0;
}

void acrtc3_close(void)
{
    if (!acrtc3_s.open) {
        return;
    }
    acrtc3_wait();
    /* The console puts its screen, colours and the card's settings back */
    con_write("\033[?1049l\033[?25h");
    close(acrtc3_s.con_fd);
    acrtc3_s.con_fd = -1;
    for (int i = 0; i < MAX_PAGES; i++) {
        free(acrtc3_s.marks[i]);
        acrtc3_s.marks[i] = NULL;
    }
    acrtc3__mark = NULL;
    acrtc3_s.open = 0;
}

const char *acrtc3_error(void)
{
    return acrtc3_s.error ? acrtc3_s.error : "";
}

int acrtc3_ok(void)
{
    return acrtc3_s.open && acrtc3_s.ok;
}

void acrtc3_wait(void)
{
    if (acrtc3_s.ok && !acrtc3__wait_status(SR_WFE | SR_CED)) {
        stopped();
    }
}

void acrtc3_colour(int colour)
{
    acrtc3_s.colour = colour & 0x0f;
}

void acrtc3_background(int colour)
{
    acrtc3_s.background = colour & 0x0f;
}

void acrtc3_clear(void)
{
    if (!acrtc3_s.open) {
        return;
    }
    acrtc3__clear_page(acrtc3_s.draw, acrtc3_s.background);
    acrtc3_s.nmarks[acrtc3_s.draw] = 0;
    acrtc3_s.overflow[acrtc3_s.draw] = 0;
}
