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
 * Showing windows on the terminal. wnoutrefresh() copies what has changed
 * in a window to _cur_newscr, the screen as it should be; doupdate()
 * compares that with curscr, the screen as it is, and sends only the
 * differences: VT100 cursor moves, attributes and characters.
 */

#include <stdio.h>
#include <string.h>

#include "curses_priv.h"

#define BLANK   ((chtype)' ')
#define GAP     4               // rewrite up to this many cells, not move over them

static int term_y = -1;         // where the terminal's cursor is: -1 unknown
static int term_x = -1;
static attr_t term_attrs;       // the attributes it has in effect
static int shown_cursor = 1;    // how curs_set() last left the cursor

static void move_to(int y, int x) {
    char seq[32];

    if ((y == term_y) && (x == term_x)) {
        return;
    }
    snprintf(seq, sizeof(seq), "\033[%d;%dH", y + 1, x + 1);
    _cur_outs(seq);
    term_y = y;
    term_x = x;
}

static void set_attrs(attr_t attrs) {
    char seq[24] = "\033[0";

    attrs &= A_ATTRIBUTES;
    if (attrs == term_attrs) {
        return;
    }

    if (attrs & A_BOLD)                     strcat(seq, ";1");
    if (attrs & A_DIM)                      strcat(seq, ";2");
    if (attrs & A_UNDERLINE)                strcat(seq, ";4");
    if (attrs & A_BLINK)                    strcat(seq, ";5");
    if (attrs & (A_REVERSE | A_STANDOUT))   strcat(seq, ";7");
    strcat(seq, "m");
    _cur_outs(seq);
    term_attrs = attrs;
}

// Write a cell, at the cursor
static void put_cell(int y, int x, chtype c) {
    char ch = (char)(c & A_CHARTEXT);

    set_attrs(c & A_ATTRIBUTES);
    _cur_out(&ch, 1);
    curscr->_line[y][x] = c;

    /*
     * At the right edge, terminals differ (wrap now, or at the next
     * character), so where the cursor is isn't known
     */
    term_x = (x + 1 < COLS) ? (x + 1) : -1;
    if (term_x < 0) {
        term_y = -1;
    }
}

int wnoutrefresh(WINDOW *win) {
    WINDOW *scr = _cur_newscr;

    if (win == NULL) {
        return ERR;
    }

    // wrefresh(curscr) redraws the whole screen
    if (win == curscr) {
        curscr->_clear = TRUE;
        return OK;
    }

    for (int y = 0; y < win->_maxy; y++) {
        int sy = y + win->_begy;
        int first = win->_firstch[y];
        int last = win->_lastch[y];

        if ((first == _NOCHANGE) || (sy < 0) || (sy >= scr->_maxy)) {
            continue;
        }
        for (int x = first; x <= last; x++) {
            int sx = x + win->_begx;

            if ((sx >= 0) && (sx < scr->_maxx)) {
                scr->_line[sy][sx] = win->_line[y][x];
            }
        }
        _cur_touch(scr, sy, first + win->_begx, last + win->_begx);
        win->_firstch[y] = win->_lastch[y] = _NOCHANGE;
    }

    if (win->_clear) {
        scr->_clear = TRUE;
        win->_clear = FALSE;
    }

    if (!win->_leaveok) {
        scr->_cury = win->_cury + win->_begy;
        scr->_curx = win->_curx + win->_begx;
    }

    return OK;
}

// Bring one line of the terminal up to date
static void update_line(int y) {
    chtype *want = _cur_newscr->_line[y];
    chtype *have = curscr->_line[y];
    int last_want = COLS - 1;
    int last_have = COLS - 1;

    // Where each ends, not counting blanks: past that, one clear does
    while ((last_want >= 0) && (want[last_want] == BLANK)) {
        last_want--;
    }
    while ((last_have >= 0) && (have[last_have] == BLANK)) {
        last_have--;
    }

    for (int x = 0; x < COLS; x++) {
        if (want[x] == have[x]) {
            continue;
        }

        // Blank from here on, where something is shown: clear to the end
        if ((x > last_want) && (x <= last_have)) {
            move_to(y, x);
            set_attrs(A_NORMAL);
            _cur_outs("\033[K");
            for (int k = x; k < COLS; k++) {
                have[k] = BLANK;
            }
            break;
        }

        // The bottom right cell: writing it scrolls some terminals
        if ((y == LINES - 1) && (x == COLS - 1)) {
            break;
        }

        // A short way along the same line: rewrite what's between
        if ((y == term_y) && (term_x >= 0) && (x > term_x) && (x - term_x <= GAP)) {
            bool same = TRUE;

            for (int k = term_x; k < x; k++) {
                if ((want[k] != have[k]) || ((have[k] & A_ATTRIBUTES) != term_attrs)) {
                    same = FALSE;
                    break;
                }
            }
            if (same) {
                for (int k = term_x; k < x; k++) {
                    put_cell(y, k, have[k]);
                }
            }
        }

        move_to(y, x);
        put_cell(y, x, want[x]);
    }
}

int doupdate(void) {
    WINDOW *scr = _cur_newscr;

    if ((scr == NULL) || (curscr == NULL)) {
        return ERR;
    }
    _cur_endwin = FALSE;

    if (curscr->_clear || scr->_clear) {
        _cur_outs("\033[0m\033[H\033[2J");
        term_attrs = A_NORMAL;
        term_y = term_x = 0;
        for (int y = 0; y < LINES; y++) {
            for (int x = 0; x < COLS; x++) {
                curscr->_line[y][x] = BLANK;
            }
            _cur_touch(scr, y, 0, COLS - 1);
        }
        curscr->_clear = scr->_clear = FALSE;
    }

    for (int y = 0; y < LINES; y++) {
        if (scr->_firstch[y] != _NOCHANGE) {
            update_line(y);
            scr->_firstch[y] = scr->_lastch[y] = _NOCHANGE;
        }
    }

    if (_cur_cursor != shown_cursor) {
        _cur_outs((_cur_cursor == 0) ? "\033[?25l" : "\033[?25h");
        shown_cursor = _cur_cursor;
    }

    set_attrs(A_NORMAL);
    move_to(scr->_cury, scr->_curx);
    curscr->_cury = scr->_cury;
    curscr->_curx = scr->_curx;
    _cur_flush();

    return OK;
}

int wrefresh(WINDOW *win) {
    if (wnoutrefresh(win) == ERR) {
        return ERR;
    }
    return doupdate();
}

// 0 hides the cursor, 1 or 2 shows it. Returns what it was
int curs_set(int visibility) {
    int was = _cur_cursor;

    if ((visibility < 0) || (visibility > 2)) {
        return ERR;
    }
    _cur_cursor = visibility;
    if ((visibility == 0) != (shown_cursor == 0)) {
        _cur_outs((visibility == 0) ? "\033[?25l" : "\033[?25h");
        shown_cursor = visibility;
        _cur_flush();
    }
    return was;
}

// Move the terminal's cursor straight away (as after endwin())
int mvcur(int oldy, int oldx, int newy, int newx) {
    (void)oldy;
    (void)oldx;
    if ((newy < 0) || (newx < 0) || (newy >= LINES) || (newx >= COLS)) {
        return ERR;
    }
    term_y = term_x = -1;
    move_to(newy, newx);
    _cur_flush();
    return OK;
}

int beep(void) {
    _cur_outs("\007");
    _cur_flush();
    return OK;
}

int flash(void) {
    return beep();
}
