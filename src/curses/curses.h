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
 * curses for Mega-DOS: a small curses, for programs that draw on a VT100
 * (or ANSI) terminal, as the console is, and on the ACRTC-3's screen,
 * which shows the same. It has what umoria needs, and the calls most
 * curses programs use, written so more can be added: see README.md.
 *
 * Windows keep what they hold; refresh() sends only what has changed on
 * the screen since last time, as cursor moves and characters.
 *
 * Plain C, without #pragma once, so vbcc on the board can use it too.
 */

#ifndef _MEGA_CURSES_H_
#define _MEGA_CURSES_H_

#include <stddef.h>
#include <stdarg.h>
#include <ctype.h>              // TRUE and FALSE

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(__cplusplus) && !defined(__bool_true_false_are_defined) && !defined(bool)
typedef unsigned char bool;
#endif

#ifndef TRUE
#define TRUE    1
#endif
#ifndef FALSE
#define FALSE   0
#endif
#ifndef OK
#define OK      0
#endif
#ifndef ERR
#define ERR     (-1)
#endif

/*
 * A character on the screen, with its attributes above it: the character
 * is the bottom 8 bits (A_CHARTEXT)
 */
typedef unsigned long chtype;
typedef unsigned long attr_t;

#define A_NORMAL        0UL
#define A_CHARTEXT      0x000000ffUL
#define A_ATTRIBUTES    0xffffff00UL
#define A_STANDOUT      0x00000100UL    // shown as reverse video
#define A_UNDERLINE     0x00000200UL
#define A_REVERSE       0x00000400UL
#define A_BLINK         0x00000800UL
#define A_DIM           0x00001000UL
#define A_BOLD          0x00002000UL

typedef struct _win_st WINDOW;

struct _win_st {
    int _cury, _curx;           // the cursor, in the window
    int _maxy, _maxx;           // its size: lines and columns
    int _begy, _begx;           // where it is on the screen
    attr_t _attrs;              // added to each character written
    chtype **_line;             // its contents, a line at a time
    short *_firstch;            // the changed part of each line, or
    short *_lastch;             //   _NOCHANGE
    bool _clear;                // clearok(): redraw the whole screen
    bool _scroll;               // scrollok(): scroll at the bottom
    bool _leaveok;              // leaveok(): the cursor can go anywhere
    bool _keypad;               // keypad() (kept, not yet used)
    int _delay;                 // getch(): -1 waits, 0 doesn't, n: n ms
};

#define _NOCHANGE   (-1)

extern WINDOW *stdscr;          // the screen as the program draws it
extern WINDOW *curscr;          // the screen as it is
extern int LINES;
extern int COLS;

// Starting and stopping (screen.c)
WINDOW *initscr(void);
int endwin(void);
bool isendwin(void);

// Terminal modes (screen.c): input is always a character at a time
int cbreak(void);
int nocbreak(void);
int raw(void);
int noraw(void);
int echo(void);
int noecho(void);
int nl(void);
int nonl(void);
int keypad(WINDOW *win, bool on);
int meta(WINDOW *win, bool on);
int intrflush(WINDOW *win, bool on);
int clearok(WINDOW *win, bool on);
int leaveok(WINDOW *win, bool on);
int scrollok(WINDOW *win, bool on);
int idlok(WINDOW *win, bool on);
int nodelay(WINDOW *win, bool on);
void timeout(int delay);
void wtimeout(WINDOW *win, int delay);

// Windows (window.c)
WINDOW *newwin(int nlines, int ncols, int begy, int begx);
int delwin(WINDOW *win);
int overwrite(const WINDOW *src, WINDOW *dst);
int overlay(const WINDOW *src, WINDOW *dst);
int touchwin(WINDOW *win);
int untouchwin(WINDOW *win);
int touchline(WINDOW *win, int start, int count);

// Drawing (window.c)
int wmove(WINDOW *win, int y, int x);
int waddch(WINDOW *win, chtype ch);
int waddnstr(WINDOW *win, const char *str, int n);
int waddstr(WINDOW *win, const char *str);
int wprintw(WINDOW *win, const char *fmt, ...);
int vwprintw(WINDOW *win, const char *fmt, va_list args);
int printw(const char *fmt, ...);
int mvprintw(int y, int x, const char *fmt, ...);
int mvwprintw(WINDOW *win, int y, int x, const char *fmt, ...);
int werase(WINDOW *win);
int wclear(WINDOW *win);
int wclrtoeol(WINDOW *win);
int wclrtobot(WINDOW *win);
int wscrl(WINDOW *win, int n);
chtype winch(WINDOW *win);
int wattron(WINDOW *win, attr_t attrs);
int wattroff(WINDOW *win, attr_t attrs);
int wattrset(WINDOW *win, attr_t attrs);
int wstandout(WINDOW *win);
int wstandend(WINDOW *win);

// Showing it (refresh.c)
int wnoutrefresh(WINDOW *win);
int doupdate(void);
int wrefresh(WINDOW *win);
int curs_set(int visibility);
int mvcur(int oldy, int oldx, int newy, int newx);
int beep(void);
int flash(void);

// Input (input.c)
int wgetch(WINDOW *win);
int ungetch(int ch);
int flushinp(void);
int napms(int ms);

// The rest are the same calls on stdscr, or after a move
#define getyx(w, y, x)      ((y) = (w)->_cury, (x) = (w)->_curx)
#define getbegyx(w, y, x)   ((y) = (w)->_begy, (x) = (w)->_begx)
#define getmaxyx(w, y, x)   ((y) = (w)->_maxy, (x) = (w)->_maxx)
#define getcury(w)          ((w)->_cury)
#define getcurx(w)          ((w)->_curx)
#define getmaxy(w)          ((w)->_maxy)
#define getmaxx(w)          ((w)->_maxx)

#define move(y, x)          wmove(stdscr, (y), (x))
#define addch(ch)           waddch(stdscr, (ch))
#define addstr(s)           waddstr(stdscr, (s))
#define addnstr(s, n)       waddnstr(stdscr, (s), (n))
#define erase()             werase(stdscr)
#define clear()             wclear(stdscr)
#define clrtoeol()          wclrtoeol(stdscr)
#define clrtobot()          wclrtobot(stdscr)
#define refresh()           wrefresh(stdscr)
#define getch()             wgetch(stdscr)
#define inch()              winch(stdscr)
#define scrl(n)             wscrl(stdscr, (n))
#define scroll(w)           wscrl((w), 1)
#define attron(a)           wattron(stdscr, (a))
#define attroff(a)          wattroff(stdscr, (a))
#define attrset(a)          wattrset(stdscr, (a))
#define standout()          wstandout(stdscr)
#define standend()          wstandend(stdscr)

#define mvwaddch(w, y, x, ch)   (wmove((w), (y), (x)) == ERR ? ERR : waddch((w), (ch)))
#define mvwaddstr(w, y, x, s)   (wmove((w), (y), (x)) == ERR ? ERR : waddstr((w), (s)))
#define mvwaddnstr(w, y, x, s, n) (wmove((w), (y), (x)) == ERR ? ERR : waddnstr((w), (s), (n)))
#define mvwinch(w, y, x)        (wmove((w), (y), (x)) == ERR ? (chtype)ERR : winch(w))
#define mvwgetch(w, y, x)       (wmove((w), (y), (x)) == ERR ? ERR : wgetch(w))
#define mvaddch(y, x, ch)       mvwaddch(stdscr, (y), (x), (ch))
#define mvaddstr(y, x, s)       mvwaddstr(stdscr, (y), (x), (s))
#define mvaddnstr(y, x, s, n)   mvwaddnstr(stdscr, (y), (x), (s), (n))
#define mvinch(y, x)            mvwinch(stdscr, (y), (x))
#define mvgetch(y, x)           mvwgetch(stdscr, (y), (x))

#ifdef __cplusplus
}
#endif

#endif
