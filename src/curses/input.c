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

// Keys

#include "curses_priv.h"

#define PUSHBACK    16

static int pushed[PUSHBACK];
static int n_pushed;

int ungetch(int ch) {
    if (n_pushed == PUSHBACK) {
        return ERR;
    }
    pushed[n_pushed++] = ch;
    return OK;
}

// A key: waiting for one (delay < 0), or for up to delay ms (0: not at all)
static int read_key(int delay) {
    unsigned long start;

    if (delay < 0) {
        return _cur_read();
    }

    start = _cur_ms();
    for (;;) {
        if (_cur_ready()) {
            return _cur_read();
        }
        if ((delay == 0) || ((_cur_ms() - start) >= (unsigned long)delay)) {
            return ERR;
        }
    }
}

/*
 * A key, after showing the window (as refresh() does). Return is '\n'
 * unless nonl() was called; with echo(), the key is shown in the window.
 */
int wgetch(WINDOW *win) {
    int c;

    if (n_pushed > 0) {
        return pushed[--n_pushed];
    }
    if (win == NULL) {
        return ERR;
    }

    wrefresh(win);

    c = read_key(win->_delay);
    if (c == ERR) {
        return ERR;
    }
    c &= 0xff;

    if ((c == '\r') && _cur_nl) {
        c = '\n';
    }

    if (_cur_echo && (c >= ' ') && (c < 0x7f)) {
        waddch(win, (chtype)c);
        wrefresh(win);
    }

    return c;
}

// Throw away keys typed and not read yet
int flushinp(void) {
    n_pushed = 0;
    while (_cur_ready()) {
        (void)_cur_read();
    }
    return OK;
}

int napms(int ms) {
    unsigned long start = _cur_ms();

    while ((_cur_ms() - start) < (unsigned long)ms) {
    }
    return OK;
}
