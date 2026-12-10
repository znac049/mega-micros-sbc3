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
 * Showing a formatted page a screen at a time, with curses: moving by
 * pages, lines and halves, searching (matches shown in reverse video),
 * and help.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "man.h"

#define CTRL(c)     ((c) & 0x1f)
#define ESC         0x1b

static char search[64];

// Keys: the arrow and page keys' sequences as single codes
enum { K_UP = 0x100, K_DOWN, K_PGUP, K_PGDN, K_HOME, K_END };

static int read_key(void) {
    int c = getch();

    if (c != ESC) {
        return c;
    }

    // A key's escape sequence arrives at once: on its own, it's Escape
    timeout(100);
    c = getch();
    if ((c == '[') || (c == 'O')) {
        int d = getch();

        switch (d) {
            case 'A': c = K_UP; break;
            case 'B': c = K_DOWN; break;
            case 'H': c = K_HOME; break;
            case 'F': c = K_END; break;
            case '1': case '4': case '5': case '6': case '7': case '8': {
                int e = getch();

                if (e == '~') {
                    c = ((d == '5') ? K_PGUP : (d == '6') ? K_PGDN :
                         ((d == '1') || (d == '7')) ? K_HOME : K_END);
                }
                else {
                    c = ESC;
                }
                break;
            }
            default:
                c = ESC;
        }
    }
    else {
        c = ESC;
    }
    timeout(-1);
    return c;
}

// Does line l have the search text at column i (any case)?
static bool match_at(const line_t *l, int i) {
    int n = (int)strlen(search);

    if ((n == 0) || (i + n > l->len)) {
        return FALSE;
    }
    for (int k = 0; k < n; k++) {
        int a = (int)(l->cells[i + k] & A_CHARTEXT);

        if (tolower(a) != tolower((unsigned char)search[k])) {
            return FALSE;
        }
    }
    return TRUE;
}

static bool line_matches(const line_t *l) {
    for (int i = 0; i < l->len; i++) {
        if (match_at(l, i)) {
            return TRUE;
        }
    }
    return FALSE;
}

static void draw(page_t *pg, int top, const char *title, const char *msg) {
    int rows = LINES - 1;
    char status[160];
    int last = (top + rows < pg->count) ? (top + rows) : pg->count;
    int n;

    for (int r = 0; r < rows; r++) {
        int ln = top + r;

        move(r, 0);
        if (ln < pg->count) {
            line_t *l = &pg->lines[ln];
            int hl = 0;
            int len = (l->len < COLS - 1) ? l->len : (COLS - 1);

            for (int i = 0; i < len; i++) {
                if (match_at(l, i)) {
                    hl = (int)strlen(search);
                }
                addch(l->cells[i] | ((hl > 0) ? A_REVERSE : 0));
                if (hl > 0) {
                    hl--;
                }
            }
        }
        clrtoeol();
    }

    if (msg != NULL) {
        snprintf(status, sizeof(status), " %s", msg);
    }
    else if (pg->count == 0) {
        snprintf(status, sizeof(status), " %s  (empty)", title);
    }
    else {
        snprintf(status, sizeof(status), " %s  lines %d-%d of %d %s  h help, q quit",
                 title, top + 1, last, pg->count,
                 (last >= pg->count) ? "(END)" : "");
    }
    n = (int)strlen(status);
    move(rows, 0);
    attrset(A_REVERSE);
    for (int i = 0; i < COLS - 1; i++) {
        addch((i < n) ? (unsigned char)status[i] : ' ');
    }
    attrset(A_NORMAL);
    move(rows, (msg != NULL) ? (int)strlen(status) : 0);
    refresh();
}

// The search text, typed on the status line; FALSE if it was abandoned
static bool ask_search(void) {
    char buf[sizeof(search)];
    int n = 0;
    int rows = LINES - 1;

    for (;;) {
        int c;

        move(rows, 0);
        attrset(A_REVERSE);
        addch('/');
        for (int i = 0; i < n; i++) {
            addch((unsigned char)buf[i]);
        }
        for (int i = n + 1; i < COLS - 1; i++) {
            addch(' ');
        }
        attrset(A_NORMAL);
        move(rows, n + 1);
        refresh();

        c = getch();
        if ((c == '\n') || (c == '\r')) {
            break;
        }
        if ((c == ESC) || (c == CTRL('C')) || (c == CTRL('G'))) {
            return FALSE;
        }
        if ((c == '\b') || (c == 0x7f)) {
            if (n == 0) {
                return FALSE;
            }
            n--;
        }
        else if ((c == CTRL('U')) || (c == CTRL('W'))) {
            n = 0;
        }
        else if ((c >= ' ') && (c < 0x7f) && (n < (int)sizeof(buf) - 1)) {
            buf[n++] = (char)c;
        }
    }

    if (n > 0) {
        memcpy(search, buf, (size_t)n);
        search[n] = '\0';
    }
    return search[0] != '\0';
}

// The next line from 'from' on (dir 1) or back (dir -1) with a match, or -1
static int find(page_t *pg, int from, int dir) {
    for (int l = from; (l >= 0) && (l < pg->count); l += dir) {
        if (line_matches(&pg->lines[l])) {
            return l;
        }
    }
    return -1;
}

void page_through(page_t *pg, const char *title) {
    int rows = LINES - 1;
    int top = 0;
    const char *msg = NULL;

    for (;;) {
        int max_top = (pg->count > rows) ? (pg->count - rows) : 0;
        int c;

        if (top > max_top) {
            top = max_top;
        }
        if (top < 0) {
            top = 0;
        }
        draw(pg, top, title, msg);
        msg = NULL;

        c = read_key();
        switch (c) {
            case 'q': case 'Q': case ERR:
                return;

            case ' ': case 'f': case 'z': case CTRL('F'): case CTRL('V'): case K_PGDN:
                top += rows;
                break;
            case 'b': case 'w': case CTRL('B'): case K_PGUP:
                top -= rows;
                break;
            case '\n': case '\r': case 'j': case 'e': case CTRL('E'): case CTRL('N'): case K_DOWN:
                top++;
                break;
            case 'k': case 'y': case CTRL('Y'): case CTRL('P'): case CTRL('K'): case K_UP:
                top--;
                break;
            case 'd': case CTRL('D'):
                top += rows / 2;
                break;
            case 'u': case CTRL('U'):
                top -= rows / 2;
                break;
            case 'g': case '<': case K_HOME:
                top = 0;
                break;
            case 'G': case '>': case K_END:
                top = max_top;
                break;
            case CTRL('L'): case CTRL('R'):
                clearok(curscr, TRUE);
                break;

            case '/':
                if (ask_search()) {
                    int l = find(pg, top + 1, 1);

                    if (l < 0) {
                        l = find(pg, 0, 1);         // round from the top
                    }
                    if (l < 0) {
                        msg = "Not found";
                    }
                    else {
                        top = l;
                    }
                }
                break;
            case 'n': case 'N': {
                int l;

                if (search[0] == '\0') {
                    msg = "Nothing to search for: type / first";
                    break;
                }
                l = find(pg, top + ((c == 'n') ? 1 : -1), (c == 'n') ? 1 : -1);
                if (l < 0) {
                    msg = (c == 'n') ? "No more: that's the last" : "No more: that's the first";
                }
                else {
                    top = l;
                }
                break;
            }

            case 'h': case 'H': case '?': {
                page_t help = { NULL, 0, 0 };

                render_markdown(pager_help, COLS - 1, &help);
                page_through(&help, "Help");
                free_page(&help);
                break;
            }

            default:
                msg = "Unknown key: h for help, q to quit";
        }
    }
}
