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

// Starting and stopping curses, and the terminal's modes

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "curses_priv.h"

WINDOW *stdscr;
WINDOW *curscr;
WINDOW *_cur_newscr;
int LINES;
int COLS;

bool _cur_echo = TRUE;
bool _cur_nl = TRUE;
bool _cur_endwin = FALSE;
int _cur_cursor = 1;

// The terminal's size: LINES and COLUMNS from the environment, or 24 x 80
static int env_size(const char *name, int def) {
    const char *v = _cur_getenv(name);
    int n = (v != NULL) ? atoi(v) : 0;

    return ((n > 0) && (n < 1000)) ? n : def;
}

WINDOW *initscr(void) {
    if (stdscr != NULL) {
        // Again: just start drawing again
        _cur_endwin = FALSE;
        clearok(curscr, TRUE);
        return stdscr;
    }

    LINES = env_size("LINES", 24);
    COLS = env_size("COLUMNS", 80);

    curscr = _cur_makewin(LINES, COLS, 0, 0);
    _cur_newscr = _cur_makewin(LINES, COLS, 0, 0);
    stdscr = _cur_makewin(LINES, COLS, 0, 0);
    if ((curscr == NULL) || (_cur_newscr == NULL) || (stdscr == NULL)) {
        return NULL;
    }

    // What's on the terminal now isn't known: the first refresh clears it
    clearok(curscr, TRUE);
    _cur_endwin = FALSE;

    return stdscr;
}

/*
 * Put the terminal back for ordinary output: normal characters, the
 * cursor showing, at the bottom left. A refresh() after this starts
 * curses again, redrawing the whole screen.
 */
int endwin(void) {
    char seq[32];

    if (stdscr == NULL) {
        return ERR;
    }

    snprintf(seq, sizeof(seq), "\033[%d;1H", LINES);
    _cur_outs("\033[0m");
    _cur_outs(seq);
    _cur_outs("\033[?25h");
    _cur_flush();

    _cur_endwin = TRUE;
    clearok(curscr, TRUE);

    return OK;
}

bool isendwin(void) {
    return _cur_endwin;
}

/*
 * Input is always a character at a time, without echo from the terminal
 * side, so these only change what curses itself does
 */
int cbreak(void)    { return OK; }
int nocbreak(void)  { return OK; }
int raw(void)       { return OK; }
int noraw(void)     { return OK; }
int echo(void)      { _cur_echo = TRUE; return OK; }
int noecho(void)    { _cur_echo = FALSE; return OK; }
int nl(void)        { _cur_nl = TRUE; return OK; }
int nonl(void)      { _cur_nl = FALSE; return OK; }

int keypad(WINDOW *win, bool on) {
    if (win == NULL) {
        return ERR;
    }
    win->_keypad = on;
    return OK;
}

int meta(WINDOW *win, bool on)      { (void)win; (void)on; return OK; }
int intrflush(WINDOW *win, bool on) { (void)win; (void)on; return OK; }
int idlok(WINDOW *win, bool on)     { (void)win; (void)on; return OK; }

int clearok(WINDOW *win, bool on) {
    if (win == NULL) {
        return ERR;
    }
    win->_clear = on;
    return OK;
}

int leaveok(WINDOW *win, bool on) {
    if (win == NULL) {
        return ERR;
    }
    win->_leaveok = on;
    return OK;
}

int scrollok(WINDOW *win, bool on) {
    if (win == NULL) {
        return ERR;
    }
    win->_scroll = on;
    return OK;
}

int nodelay(WINDOW *win, bool on) {
    if (win == NULL) {
        return ERR;
    }
    win->_delay = on ? 0 : -1;
    return OK;
}

void wtimeout(WINDOW *win, int delay) {
    if (win != NULL) {
        win->_delay = (delay < 0) ? -1 : delay;
    }
}

void timeout(int delay) {
    wtimeout(stdscr, delay);
}
