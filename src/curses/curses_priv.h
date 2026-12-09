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

// What the parts of the curses library share, but programs don't see

#ifndef _CURSES_PRIV_H_
#define _CURSES_PRIV_H_

#include "curses.h"

// The screen as the windows last said it should be (doupdate() shows it)
extern WINDOW *_cur_newscr;

// Terminal modes
extern bool _cur_echo;          // echo typed characters
extern bool _cur_nl;            // return is newline, as typed
extern bool _cur_endwin;        // endwin() has been called, and not undone
extern int _cur_cursor;         // curs_set(): 0 hidden, 1 or 2 shown

WINDOW *_cur_makewin(int nlines, int ncols, int begy, int begx);
void _cur_touch(WINDOW *win, int y, int from, int to);

// The terminal itself (port.c): the only part that knows about Mega-DOS
void _cur_out(const char *s, int n);
void _cur_outs(const char *s);
void _cur_flush(void);
int _cur_read(void);            // a key, waiting for it
bool _cur_ready(void);          // is a key waiting?
unsigned long _cur_ms(void);    // a millisecond clock
const char *_cur_getenv(const char *name);

#endif
