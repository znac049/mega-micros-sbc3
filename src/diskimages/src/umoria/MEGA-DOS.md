# Umoria on Mega-DOS

This is [Umoria](https://github.com/dungeons-of-moria/umoria) 5.7.15, the
C++14 version, built for Mega-DOS with gcc, the C library's C++ headers
(`<string>`, `<cstdio>`, ...) and Mega-DOS's own curses (`src/curses`).
It goes on the tools disk.

## Playing

    umoria              start, or carry on with the saved game
    umoria -n           start a new game
    umoria -r           with the roguelike keys (hjkl...)
    umoria -d           show the high scores

It needs a terminal of at least 80 x 24 that understands VT100 (ANSI)
sequences, as the serial console usually is; the ACRTC-3's screen shows it
too. Ctrl-X saves and quits, and `?` lists the commands.

## Files

The program is `bin/umoria`, and its files are in `games/umoria` on the
same disk: `data/` (help, title screens), `scores.dat`, and the saved game,
`game.sav`. The game goes there when it starts, finding it from its own
path (`/cf0a/bin/umoria` uses `/cf0a/games/umoria`); `set UMORIA_DIR
<dir>` points it somewhere else. The disk has to be writable, for the
scores and saved games.

## Changes for Mega-DOS

All are under `#ifdef __MEGA_DOS__` (or harmless elsewhere), so the
sources still build as before for other systems:

- `headers.h`: a Mega-DOS section; no `<iostream>`.
- `curses.h`: uses Mega-DOS's `<curses.h>`.
- `main.cpp`: goes to the game's directory first (above), and reports a
  missing score file with `fprintf()` rather than `std::cerr`.
- `ui_io.cpp`: checks for a key with curses' `timeout()` rather than
  `select()`; the player's default name is `$USER` (there are no user
  accounts); no `setuid()`, `~` expansion or `getpwuid()`; the bell is
  curses' `beep()`.
- `ui.h`: no `topen()`/`tfopen()` (the `~` expansion).
- `game_save.cpp`, `wizard.cpp`: no `<sstream>`; `wizard.cpp` makes its ID
  range text with `snprintf()`.

The Makefile replaces the CMake build: it compiles the sources as C++14
without warnings (as upstream does), and makes `data/splash.txt` and
`data/versions.txt` from their `.in` files with the version and date, as
CMake's `configure_file()` does.
