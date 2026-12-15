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

/* acrtc3: pages, and pictures drawn on one while another's shown */

#include <stdlib.h>
#include <extras.h>
#include "acrtc3_int.h"

#define FIRST_MARKS     256
#define MOST_MARKS      16384

/* Note what's drawn on the page, to rub it out before its next picture */
static void mark(int x0, int y0, int x1, int y1)
{
    const int p = acrtc3_s.draw;
    acrtc3_mark_t *m;

    if (acrtc3_s.overflow[p]) {
        return;
    }
    if (acrtc3_s.nmarks[p] == acrtc3_s.max_marks[p]) {
        const int more = acrtc3_s.max_marks[p] ? 2 * acrtc3_s.max_marks[p] : FIRST_MARKS;
        acrtc3_mark_t *grown = (more <= MOST_MARKS) ?
                               realloc(acrtc3_s.marks[p], (size_t)more * sizeof(*grown)) : NULL;

        if (grown == NULL) {
            acrtc3_s.overflow[p] = 1;   /* it'll be cleared instead */
            return;
        }
        acrtc3_s.marks[p] = grown;
        acrtc3_s.max_marks[p] = more;
    }
    m = &acrtc3_s.marks[p][acrtc3_s.nmarks[p]++];
    m->x0 = (int16_t)x0;
    m->y0 = (int16_t)y0;
    m->x1 = (int16_t)x1;
    m->y1 = (int16_t)y1;
}

int acrtc3_pages(int pages, int mode)
{
    if (!acrtc3_s.open || (pages < 1) || (pages > MAX_PAGES) ||
        (mode < ACRTC3_KEEP) || (mode > ACRTC3_RUB_OUT)) {
        return -1;
    }
    acrtc3_wait();

    /* All the pages start clear, and the first's shown */
    for (int i = 0; i < pages; i++) {
        acrtc3__clear_page(i, acrtc3_s.background);
        acrtc3_s.nmarks[i] = 0;
        acrtc3_s.overflow[i] = 0;
        acrtc3_s.hidden_at[i] = ticks() - HIDDEN_MS;
    }
    acrtc3_wait();
    acrtc3__show_page(0);
    acrtc3_s.shown = 0;
    acrtc3_s.draw = (pages > 1) ? 1 : 0;
    acrtc3_s.pages = pages;
    acrtc3_s.mode = mode;
    acrtc3__mark = (mode == ACRTC3_RUB_OUT) ? mark : NULL;
    acrtc3__origin(acrtc3_s.draw);
    return 0;
}

void acrtc3_frame_begin(void)
{
    const int p = acrtc3_s.draw;

    if (!acrtc3_s.open) {
        return;
    }

    /* Not until the card can't still be showing it */
    if (acrtc3_s.pages > 1) {
        while (ticks() - acrtc3_s.hidden_at[p] < HIDDEN_MS) {
        }
    }
    acrtc3__origin(p);

    if ((acrtc3_s.mode == ACRTC3_CLEAR) ||
        ((acrtc3_s.mode == ACRTC3_RUB_OUT) && acrtc3_s.overflow[p])) {
        acrtc3__clear_page(p, acrtc3_s.background);
    }
    else if (acrtc3_s.mode == ACRTC3_RUB_OUT) {
        acrtc3__card_colour(acrtc3_s.background);
        for (int i = 0; i < acrtc3_s.nmarks[p]; i++) {
            const acrtc3_mark_t *m = &acrtc3_s.marks[p][i];

            if (m->x1 < 0) {
                acrtc3__raw_fill(m->x0, m->y0, -m->x1, m->y1);
            }
            else {
                acrtc3__raw_line(m->x0, m->y0, m->x1, m->y1);
            }
        }
    }
    acrtc3_s.nmarks[p] = 0;
    acrtc3_s.overflow[p] = 0;
}

void acrtc3_frame_end(void)
{
    if (!acrtc3_s.open) {
        return;
    }
    acrtc3_wait();                      /* all of it drawn */
    if (acrtc3_s.pages > 1) {
        acrtc3__show_page(acrtc3_s.draw);
        acrtc3_s.hidden_at[acrtc3_s.shown] = ticks();
        acrtc3_s.shown = acrtc3_s.draw;
        acrtc3_s.draw = (acrtc3_s.draw + 1) % acrtc3_s.pages;
        acrtc3__origin(acrtc3_s.draw);
    }
}
