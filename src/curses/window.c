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

// Windows, and drawing in them

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "curses_priv.h"

#define BLANK   ((chtype)' ')
#define TABSIZE 8

// Mark part of a line changed, for the next refresh
void _cur_touch(WINDOW *win, int y, int from, int to) {
    if ((win->_firstch[y] == _NOCHANGE) || (from < win->_firstch[y])) {
        win->_firstch[y] = (short)from;
    }
    if ((win->_lastch[y] == _NOCHANGE) || (to > win->_lastch[y])) {
        win->_lastch[y] = (short)to;
    }
}

WINDOW *_cur_makewin(int nlines, int ncols, int begy, int begx) {
    WINDOW *win;

    if ((nlines <= 0) || (ncols <= 0)) {
        return NULL;
    }

    win = calloc(1, sizeof(WINDOW));
    if (win == NULL) {
        return NULL;
    }

    win->_maxy = nlines;
    win->_maxx = ncols;
    win->_begy = begy;
    win->_begx = begx;
    win->_delay = -1;
    win->_line = calloc((size_t)nlines, sizeof(chtype *));
    win->_firstch = calloc((size_t)nlines, sizeof(short));
    win->_lastch = calloc((size_t)nlines, sizeof(short));
    if ((win->_line == NULL) || (win->_firstch == NULL) || (win->_lastch == NULL)) {
        delwin(win);
        return NULL;
    }

    for (int y = 0; y < nlines; y++) {
        win->_line[y] = malloc((size_t)ncols * sizeof(chtype));
        if (win->_line[y] == NULL) {
            delwin(win);
            return NULL;
        }
        for (int x = 0; x < ncols; x++) {
            win->_line[y][x] = BLANK;
        }
        _cur_touch(win, y, 0, ncols - 1);
    }

    return win;
}

/*
 * A window of nlines by ncols at (begy, begx) on the screen. 0 for nlines
 * or ncols means to the bottom or right of the screen.
 */
WINDOW *newwin(int nlines, int ncols, int begy, int begx) {
    if (nlines == 0) {
        nlines = LINES - begy;
    }
    if (ncols == 0) {
        ncols = COLS - begx;
    }
    if ((begy < 0) || (begx < 0) || (begy + nlines > LINES) || (begx + ncols > COLS)) {
        return NULL;
    }

    return _cur_makewin(nlines, ncols, begy, begx);
}

int delwin(WINDOW *win) {
    if (win == NULL) {
        return ERR;
    }

    if (win->_line != NULL) {
        for (int y = 0; y < win->_maxy; y++) {
            free(win->_line[y]);
        }
    }
    free(win->_line);
    free(win->_firstch);
    free(win->_lastch);
    free(win);

    return OK;
}

int touchline(WINDOW *win, int start, int count) {
    if ((win == NULL) || (start < 0) || (start >= win->_maxy)) {
        return ERR;
    }
    for (int y = start; (y < start + count) && (y < win->_maxy); y++) {
        _cur_touch(win, y, 0, win->_maxx - 1);
    }
    return OK;
}

int touchwin(WINDOW *win) {
    return (win == NULL) ? ERR : touchline(win, 0, win->_maxy);
}

int untouchwin(WINDOW *win) {
    if (win == NULL) {
        return ERR;
    }
    for (int y = 0; y < win->_maxy; y++) {
        win->_firstch[y] = win->_lastch[y] = _NOCHANGE;
    }
    return OK;
}

// Copy where the windows overlap on the screen: blanks too, or not
static int copy_win(const WINDOW *src, WINDOW *dst, bool blanks) {
    int top, left, bottom, right;

    if ((src == NULL) || (dst == NULL)) {
        return ERR;
    }

    top = (src->_begy > dst->_begy) ? src->_begy : dst->_begy;
    left = (src->_begx > dst->_begx) ? src->_begx : dst->_begx;
    bottom = ((src->_begy + src->_maxy) < (dst->_begy + dst->_maxy)) ?
             (src->_begy + src->_maxy) : (dst->_begy + dst->_maxy);
    right = ((src->_begx + src->_maxx) < (dst->_begx + dst->_maxx)) ?
            (src->_begx + src->_maxx) : (dst->_begx + dst->_maxx);

    for (int sy = top; sy < bottom; sy++) {
        chtype *from = src->_line[sy - src->_begy];
        chtype *to = dst->_line[sy - dst->_begy];
        int changed_from = -1, changed_to = -1;

        for (int sx = left; sx < right; sx++) {
            chtype c = from[sx - src->_begx];
            int dx = sx - dst->_begx;

            if (!blanks && ((c & A_CHARTEXT) == ' ')) {
                continue;
            }
            if (to[dx] != c) {
                to[dx] = c;
                if (changed_from < 0) {
                    changed_from = dx;
                }
                changed_to = dx;
            }
        }
        if (changed_from >= 0) {
            _cur_touch(dst, sy - dst->_begy, changed_from, changed_to);
        }
    }

    return OK;
}

int overwrite(const WINDOW *src, WINDOW *dst) {
    return copy_win(src, dst, TRUE);
}

int overlay(const WINDOW *src, WINDOW *dst) {
    return copy_win(src, dst, FALSE);
}

int wmove(WINDOW *win, int y, int x) {
    if ((win == NULL) || (y < 0) || (x < 0) || (y >= win->_maxy) || (x >= win->_maxx)) {
        return ERR;
    }
    win->_cury = y;
    win->_curx = x;
    return OK;
}

// Scroll the window's contents up n lines (down, if n is negative)
int wscrl(WINDOW *win, int n) {
    if ((win == NULL) || !win->_scroll) {
        return ERR;
    }

    while (n > 0) {
        chtype *top = win->_line[0];

        memmove(&win->_line[0], &win->_line[1], (size_t)(win->_maxy - 1) * sizeof(chtype *));
        win->_line[win->_maxy - 1] = top;
        for (int x = 0; x < win->_maxx; x++) {
            top[x] = BLANK;
        }
        n--;
    }
    while (n < 0) {
        chtype *bottom = win->_line[win->_maxy - 1];

        memmove(&win->_line[1], &win->_line[0], (size_t)(win->_maxy - 1) * sizeof(chtype *));
        win->_line[0] = bottom;
        for (int x = 0; x < win->_maxx; x++) {
            bottom[x] = BLANK;
        }
        n++;
    }

    return touchwin(win);
}

// To the start of the next line, scrolling at the bottom if allowed
static int new_line(WINDOW *win) {
    win->_curx = 0;
    if (win->_cury < win->_maxy - 1) {
        win->_cury++;
        return OK;
    }
    return wscrl(win, 1);
}

int waddch(WINDOW *win, chtype ch) {
    int c = (int)(ch & A_CHARTEXT);

    if (win == NULL) {
        return ERR;
    }

    switch (c) {
        case '\n':
            wclrtoeol(win);
            return new_line(win);

        case '\r':
            win->_curx = 0;
            return OK;

        case '\b':
            if (win->_curx > 0) {
                win->_curx--;
            }
            return OK;

        case '\t': {
            int next = ((win->_curx / TABSIZE) + 1) * TABSIZE;

            while (win->_curx < next) {
                if (waddch(win, ' ' | (ch & A_ATTRIBUTES)) == ERR) {
                    return ERR;
                }
                if (win->_curx == 0) {
                    break;                  // wrapped
                }
            }
            return OK;
        }
    }

    // Other control characters are shown as ^X
    if ((c < ' ') || (c == 0x7f)) {
        if (waddch(win, '^' | (ch & A_ATTRIBUTES)) == ERR) {
            return ERR;
        }
        return waddch(win, (chtype)((c == 0x7f) ? '?' : (c + '@')) | (ch & A_ATTRIBUTES));
    }

    ch = (chtype)c | (ch & A_ATTRIBUTES) | win->_attrs;
    if (win->_line[win->_cury][win->_curx] != ch) {
        win->_line[win->_cury][win->_curx] = ch;
        _cur_touch(win, win->_cury, win->_curx, win->_curx);
    }

    if (win->_curx < win->_maxx - 1) {
        win->_curx++;
        return OK;
    }

    // At the right edge: wrap, unless at the bottom and it can't scroll
    if ((win->_cury == win->_maxy - 1) && !win->_scroll) {
        return OK;
    }
    return new_line(win);
}

int waddnstr(WINDOW *win, const char *str, int n) {
    if ((win == NULL) || (str == NULL)) {
        return ERR;
    }

    for (int i = 0; ((n < 0) || (i < n)) && (str[i] != '\0'); i++) {
        if (waddch(win, (unsigned char)str[i]) == ERR) {
            return ERR;
        }
    }
    return OK;
}

int waddstr(WINDOW *win, const char *str) {
    return waddnstr(win, str, -1);
}

int vwprintw(WINDOW *win, const char *fmt, va_list args) {
    char buf[512];

    vsnprintf(buf, sizeof(buf), fmt, args);
    return waddstr(win, buf);
}

int wprintw(WINDOW *win, const char *fmt, ...) {
    va_list args;
    int res;

    va_start(args, fmt);
    res = vwprintw(win, fmt, args);
    va_end(args);
    return res;
}

int printw(const char *fmt, ...) {
    va_list args;
    int res;

    va_start(args, fmt);
    res = vwprintw(stdscr, fmt, args);
    va_end(args);
    return res;
}

int mvwprintw(WINDOW *win, int y, int x, const char *fmt, ...) {
    va_list args;
    int res;

    if (wmove(win, y, x) == ERR) {
        return ERR;
    }
    va_start(args, fmt);
    res = vwprintw(win, fmt, args);
    va_end(args);
    return res;
}

int mvprintw(int y, int x, const char *fmt, ...) {
    va_list args;
    int res;

    if (wmove(stdscr, y, x) == ERR) {
        return ERR;
    }
    va_start(args, fmt);
    res = vwprintw(stdscr, fmt, args);
    va_end(args);
    return res;
}

// Blank from (y, x) to the end of that line
static void blank_line(WINDOW *win, int y, int x) {
    chtype *line = win->_line[y];
    int first = -1, last = -1;

    for (; x < win->_maxx; x++) {
        if (line[x] != BLANK) {
            line[x] = BLANK;
            if (first < 0) {
                first = x;
            }
            last = x;
        }
    }
    if (first >= 0) {
        _cur_touch(win, y, first, last);
    }
}

int wclrtoeol(WINDOW *win) {
    if (win == NULL) {
        return ERR;
    }
    blank_line(win, win->_cury, win->_curx);
    return OK;
}

int wclrtobot(WINDOW *win) {
    if (win == NULL) {
        return ERR;
    }
    blank_line(win, win->_cury, win->_curx);
    for (int y = win->_cury + 1; y < win->_maxy; y++) {
        blank_line(win, y, 0);
    }
    return OK;
}

int werase(WINDOW *win) {
    if (win == NULL) {
        return ERR;
    }
    for (int y = 0; y < win->_maxy; y++) {
        blank_line(win, y, 0);
    }
    win->_cury = win->_curx = 0;
    return OK;
}

// As werase(), and the next refresh of it redraws the whole screen
int wclear(WINDOW *win) {
    if (werase(win) == ERR) {
        return ERR;
    }
    win->_clear = TRUE;
    return OK;
}

chtype winch(WINDOW *win) {
    if (win == NULL) {
        return (chtype)ERR;
    }
    return win->_line[win->_cury][win->_curx];
}

int wattron(WINDOW *win, attr_t attrs) {
    if (win == NULL) {
        return ERR;
    }
    win->_attrs |= (attrs & A_ATTRIBUTES);
    return OK;
}

int wattroff(WINDOW *win, attr_t attrs) {
    if (win == NULL) {
        return ERR;
    }
    win->_attrs &= ~(attrs & A_ATTRIBUTES);
    return OK;
}

int wattrset(WINDOW *win, attr_t attrs) {
    if (win == NULL) {
        return ERR;
    }
    win->_attrs = attrs & A_ATTRIBUTES;
    return OK;
}

int wstandout(WINDOW *win) {
    return wattron(win, A_STANDOUT);
}

int wstandend(WINDOW *win) {
    return wattrset(win, A_NORMAL);
}
