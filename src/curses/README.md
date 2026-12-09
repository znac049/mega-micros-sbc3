# curses for Mega-DOS

A small curses library, for full-screen programs on the console: a VT100
(or ANSI) terminal on the serial port, and the ACRTC-3's screen, which
shows the same. It began with what umoria needs, and has the calls most
curses programs use; it's laid out so more can be added.

## Using it

    #include <curses.h>

and link with `-lcurses`: `EXTRA_LIBS = -lcurses` in a program's Makefile
(with `stdenv.mk`), or `cc ... -lcurses` on the board. It works from C and
C++, and `curses.h` is plain C, so vbcc can use it too.

The screen is 24 lines of 80 columns, unless the environment says
otherwise: `set LINES 30` and `set COLUMNS 80` for the ACRTC-3's whole
screen, say.

## How it works

Windows keep what they hold, a `chtype` (character and attributes) for
each cell. `wnoutrefresh()` copies the parts of a window that have changed
to the screen as it should be; `doupdate()` compares that with `curscr`,
the screen as it is, and sends only the differences, as cursor moves,
attributes and characters, so redrawing is quick even on a serial line.
`refresh()` is both. The bottom right cell is never written, as that
scrolls some terminals.

| File | |
|---|---|
| `curses.h` | the interface: types, functions and the stdscr macros |
| `curses_priv.h` | what the parts share |
| `screen.c` | `initscr()`, `endwin()`, terminal modes |
| `window.c` | windows, and drawing in them |
| `refresh.c` | sending changes to the terminal |
| `input.c` | keys, with timeouts |
| `port.c` | the only file that knows about Mega-DOS: console output (a buffer at a time), keys and the clock |

## What's there

- **Starting and stopping:** `initscr`, `endwin`, `isendwin`.
- **Modes:** `cbreak`, `nocbreak`, `raw`, `noraw`, `echo`, `noecho`, `nl`, `nonl`,
  `keypad`, `meta`, `intrflush`, `clearok`, `leaveok`, `scrollok`, `idlok`,
  `nodelay`, `timeout`, `wtimeout`. Input is always a key at a time, so
  `cbreak` and `raw` change nothing.
- **Windows:** `newwin`, `delwin`, `overwrite`, `overlay`, `touchwin`, `untouchwin`, `touchline`.
- **Drawing:** `move`, `addch`, `addstr`, `addnstr`, `printw`, `erase`, `clear`,
  `clrtoeol`, `clrtobot`, `scrl`, `scroll`, `inch`, `attron`, `attroff`,
  `attrset`, `standout`, `standend`, each with its `w`, `mv` and `mvw` forms
  where curses has them; `getyx`, `getbegyx`, `getmaxyx`.
- **Attributes:** `A_NORMAL`, `A_STANDOUT` (reverse), `A_REVERSE`, `A_BOLD`,
  `A_UNDERLINE`, `A_BLINK`, `A_DIM`. The ACRTC-3's screen shows bold and
  reverse.
- **Showing it:** `refresh`, `wrefresh`, `wnoutrefresh`, `doupdate`, `curs_set`,
  `mvcur`, `beep`, `flash`. `wrefresh(curscr)` redraws the whole screen.
- **Keys:** `getch`, `wgetch`, `ungetch`, `flushinp`, `napms`. Return comes as
  `'\n'` unless `nonl()`.

## Not yet

Colour (`start_color`, `init_pair`, `COLOR_PAIR`), function and arrow keys
(`keypad` is remembered, but escape sequences aren't turned into `KEY_*`
codes), subwindows and pads, `box` and line drawing, `getstr`/`scanw`,
insert and delete (`insch`, `delch`, `insertln`, `deleteln`), and
terminals other than VT100s (there's no terminfo). Each can be added in the
file it belongs with; `refresh.c` would use insert and delete line for
scrolling.
