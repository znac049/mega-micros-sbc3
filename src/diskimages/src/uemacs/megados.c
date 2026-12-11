/* megados.c -- the terminal for Mega-DOS (termio.h, terminal.h)
 *
 * Mega-DOS's console is a serial terminal, or the ACRTC-3 screen, which
 * understands VT100 escape sequences. It's already raw: no echo, no line
 * editing, so there's nothing to set up. This is the screen driver (the
 * "term" table) and the low-level character I/O (ttopen() and friends)
 * together, as only one is wanted.
 *
 * Output is buffered here and written to fd 1, as Latin-1: that's what the
 * ACRTC-3's font has, and what the SBC-3's keyboard types (its pound sign is
 * $A3). Anything beyond Latin-1 is shown as '?'.
 *
 * The screen's size comes from $LINES and $COLUMNS (default 24 x 80), as
 * for the curses programs; "set LINES 30" uses all of the ACRTC-3 screen.
 *
 * Only sequences the console understands are used: moving the cursor,
 * erasing, inserting and deleting lines (for scrolling), reverse video,
 * and the alternate screen (ESC [ ?1049h / l), so the console's text is
 * back when the editor ends.
 */

#ifdef __MEGA_DOS__

#define termdef 1               /* don't define "term" external */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <extras.h>

#include "estruct.h"
#include "retcode.h"
#include "terminal.h"
#include "termio.h"
#include "utf8.h"

#define MAXROW  64              /* the most the screen can be           */
#define MAXCOL  160
#define MARGIN  8               /* size of minimum margin and           */
#define SCRSIZ  64              /* scroll size for extended lines       */
#define NPAUSE  100             /* # times thru update to pause         */

#define ESC     0x1B
#define BEL     0x07
#define CSI     (128 + 27)      /* ESC [ as one code (input.c)          */

#define ESC_WAIT_MS 100         /* for the rest of an escape sequence   */

int ttrow = HUGE;               /* Row location of HW cursor */
int ttcol = HUGE;               /* Column location of HW cursor */

boolean eolexist = TRUE;        /* does clear to EOL exist?     */
boolean revexist = TRUE;        /* does reverse video exist?    */
boolean sgarbf = TRUE;          /* State of screen unknown      */

char sres[16];                  /* current screen resolution    */

static void mdopen(void);
static void mdclose(void);
static void mdkopen(void);
static void mdkclose(void);
static void mdmove(int row, int col);
static void mdeeol(void);
static void mdeeop(void);
static void mdbeep(void);
static void mdrev(int state);
static int mdcres(char *res);
#if SCROLLCODE
static void mdscroll(int from, int to, int howmany);
#endif

struct terminal term = {
    MAXROW,
    MAXCOL,
    0,                          /* These four are set at open time. */
    0,
    0,
    0,
    MARGIN,
    SCRSIZ,
    NPAUSE,
    mdopen,
    mdclose,
    mdkopen,
    mdkclose,
    ttgetc,
    ttputc,
    ttflush,
    mdmove,
    mdeeol,
    mdeeop,
    mdbeep,
    mdrev,
    mdcres
#if SCROLLCODE
    , mdscroll
#endif
};

/* --- Output */

static char tobuf[256];
static int tolen;

/*
 * Reverse video, as the terminal has it: the display sets it for every
 * character, so only changes are sent (-1: not known)
 */
static int rev_state = -1;

void ttflush(void)
{
    int done = 0;

    while (done < tolen) {
        int n = write(1, tobuf + done, tolen - done);

        if (n <= 0) {
            break;
        }
        done += n;
    }
    tolen = 0;
}

static void put_byte(char c)
{
    if (tolen >= (int) sizeof(tobuf)) {
        ttflush();
    }
    tobuf[tolen++] = c;
}

static void put_str(const char *s)
{
    while (*s) {
        put_byte(*s++);
    }
}

int ttputc(unicode_t c)
{
    put_byte((c < 0x100) ? (char) c : '?');
    return 0;
}

/* --- Input */

/* A byte from the console, waiting at most ms (or for ever, if ms < 0); -1 if none */
static int get_byte(int ms)
{
    unsigned char c;

    if (ms >= 0) {
        uint32_t start = ticks();

        while (!char_available()) {
            if ((int) (ticks() - start) >= ms) {
                return -1;
            }
        }
    }

    return (read(0, &c, 1) == 1) ? c : -1;
}

static int pushed_back = -1;

int ttgetc(void)
{
    int c, next;

    if (pushed_back >= 0) {
        c = pushed_back;
        pushed_back = -1;
        return c;
    }

    c = get_byte(-1);
    if (c < 0) {
        return 0;
    }

    /*
     * ESC [ is the start of a key's escape sequence (an arrow, say): CSI.
     * An ESC on its own (the Escape key, as Meta) has nothing after it.
     */
    if (c == ESC) {
        next = get_byte(ESC_WAIT_MS);
        if (next == '[') {
            return CSI;
        }
        if (next >= 0) {
            pushed_back = next;
        }
    }

    return c;                   /* Latin-1, as typed */
}

int typahead(void)
{
    return (pushed_back >= 0) || char_available();
}

/* --- Opening and closing */

void ttopen(void)
{
    /* The console's alternate screen: its own text is back at the end */
    put_str("\033[?1049h");
    ttflush();
    ttrow = ttcol = HUGE;
    rev_state = -1;
}

void ttclose(void)
{
    put_str("\033[?1049l");
    ttflush();
}

static int env_number(const char *name, int def, int max)
{
    const char *s = getenv(name);
    int n = (s != NULL) ? atoi(s) : 0;

    if (n <= 0) {
        n = def;
    }
    return (n > max) ? max : n;
}

static void mdopen(void)
{
    term.t_mrow = env_number("LINES", 24, MAXROW);
    term.t_nrow = term.t_mrow - 1;
    term.t_mcol = env_number("COLUMNS", 80, MAXCOL);
    term.t_ncol = term.t_mcol;

    strcpy(sres, "MEGADOS");
    ttopen();
}

static void mdclose(void)
{
    mdmove(term.t_nrow, 0);
    mdrev(FALSE);
    ttclose();
}

static void mdkopen(void)
{
}

static void mdkclose(void)
{
}

/* --- The screen */

static void put_number(int n)
{
    char digits[8];

    sprintf(digits, "%d", n);
    put_str(digits);
}

static void mdmove(int row, int col)
{
    put_str("\033[");
    put_number(row + 1);
    put_byte(';');
    put_number(col + 1);
    put_byte('H');
}

static void mdeeol(void)
{
    put_str("\033[K");
}

static void mdeeop(void)
{
    put_str("\033[J");
}

static void mdbeep(void)
{
    put_byte(BEL);
    ttflush();
}

static void mdrev(int state)
{
    state = state ? 1 : 0;
    if (state != rev_state) {
        put_str(state ? "\033[7m" : "\033[0m");
        rev_state = state;
    }
}

static int mdcres(char *res)
{
    return TRUE;                /* the resolution can't change */
}

#if SCROLLCODE
/*
 * Move lines from..from+howmany-1 to to..: the console has no scrolling
 * region, so delete lines where they go away and insert them where they
 * come in (as tcap.c does with dl and al)
 */
static void mdscroll(int from, int to, int howmany)
{
    int i;

    if (to == from) {
        return;
    }
    if (to < from) {
        mdmove(to, 0);
        for (i = from - to; i > 0; i--) {
            put_str("\033[M");
        }
        mdmove(to + howmany, 0);
        for (i = from - to; i > 0; i--) {
            put_str("\033[L");
        }
    }
    else {
        mdmove(from + howmany, 0);
        for (i = to - from; i > 0; i--) {
            put_str("\033[M");
        }
        mdmove(from, 0);
        for (i = to - from; i > 0; i--) {
            put_str("\033[L");
        }
    }
}
#endif

#else
typedef void _pedantic_empty_translation_unit;
#endif /* __MEGA_DOS__ */

/* end of megados.c */
