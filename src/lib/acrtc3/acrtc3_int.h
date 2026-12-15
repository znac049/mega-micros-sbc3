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

/* The acrtc3 library's own: the card, and the state shared by its parts */

#ifndef _ACRTC3_INT_H_
#define _ACRTC3_INT_H_

#include <stdint.h>
#include <acrtc3.h>

#define ACRTC_AR        ((volatile uint16_t *)0xAA0000)  /* write: address register */
#define ACRTC_SR        ((volatile uint16_t *)0xAA0000)  /* read: status */
#define ACRTC_DR        ((volatile uint16_t *)0xAA0002)  /* data */
#define RAMDAC_BASE     0xA90000

/* The registers (a test build on another machine can stand in for them) */
#ifndef HW_SR
#define HW_SR()         (*ACRTC_SR)
#define HW_AR(r)        (*ACRTC_AR = (r))
#define HW_DR(w)        (*ACRTC_DR = (w))
#define HW_DAC(r, v)    (*(volatile uint16_t *)(RAMDAC_BASE + 2 * (r)) = (v))
#endif

#define SR_CED          0x20            /* command end */
#define SR_WFR          0x02            /* write FIFO ready (not full) */
#define SR_WFE          0x01            /* write FIFO empty */

#define AR_FIFO         0x00
#define AR_SARH1        0xcc            /* base screen start address */
#define AR_SARL1        0xce

#define CMD_ORG         0x0400
#define CMD_WPR         0x0800
#define CMD_DWT         0x2800
#define CMD_CLR         0x5800
#define CMD_AMOVE       0x8000
#define CMD_ALINE       0x8800          /* no area checks, COL 00, replace */

#define PR_CL0          0x00
#define PR_CL1          0x01
#define PR_RWPH         0x0c
#define PR_RWPL         0x0d

#define LINE_WORDS      (ACRTC3_WIDTH / 4)
#define FIFO_WORDS      8               /* words free when the FIFO's empty */
#define POLL_LIMIT      200000L

#define MAX_PAGES       3
#define HIDDEN_MS       18              /* a page taken off the screen is left a frame and a bit */

/* What a page had drawn on it, to rub out */
typedef struct {
    int16_t x0, y0, x1, y1;             /* a line; or a filled rectangle, x1 < 0: -w, h */
} acrtc3_mark_t;

typedef struct {
    int open;
    int ok;
    int con_fd;
    const char *error;
    int fifo_room;

    int colour;                         /* for drawing (what the program asked for) */
    int card_colour;                    /* in CL0 and CL1 (-1: not known) */
    int pen_x, pen_y;                   /* where the card's drawing pointer is */
    int background;

    int pages, mode;
    int draw, shown;                    /* the page being drawn on, and on the screen */
    uint32_t hidden_at[MAX_PAGES];
    int in_frame;

    acrtc3_mark_t *marks[MAX_PAGES];    /* ACRTC3_RUB_OUT: what's on each page */
    int nmarks[MAX_PAGES], max_marks[MAX_PAGES];
    int overflow[MAX_PAGES];            /* too much to keep track of: clear it instead */
} acrtc3_state_t;

extern acrtc3_state_t acrtc3_s;
extern const uint32_t acrtc3_page_addr[MAX_PAGES];

void acrtc3__put(uint16_t w);
int acrtc3__wait_status(uint16_t mask);
void acrtc3__card_colour(int colour);
void acrtc3__set_rwp(uint32_t addr);
void acrtc3__origin(int page);
void acrtc3__show_page(int page);
void acrtc3__clear_page(int page, int colour);
void acrtc3__raw_line(int x0, int y0, int x1, int y1);  /* on the screen already, no marks */
void acrtc3__raw_fill(int x, int y, int w, int h);      /* on the screen already, no marks */

/* Set by the frames' part when it's keeping marks, so the drawing doesn't need it */
extern void (*acrtc3__mark)(int x0, int y0, int x1, int y1);

#endif
