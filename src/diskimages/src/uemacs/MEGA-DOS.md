# uemacs - µEMACS, a small Emacs

## Synopsis

```
uemacs [<option>] [<file> ...]
```

## Description

**uemacs** is µEMACS 4.2 (Renaud Fivet's "ue", from uEmacs/PK 4.0 and
MicroEMACS 3.9e), from https://github.com/znac049/uemacs. It edits several
files at once, in as many windows, with Emacs's keys, searching, keyboard
macros and a command language for startup files. It's on the tools disk.

It needs a terminal that understands VT100 (ANSI) sequences, as the serial
console usually is, or the ACRTC-3's screen. It's 24 x 80 unless `LINES`
and `COLUMNS` say otherwise: `set LINES 30` uses all of the ACRTC-3's
screen. When it ends, the console's own text comes back.

## Options

| Option | |
|---|---|
| `+<n>`, `-g<n>` | start at line **_<n>_** (`+` on its own: at the end) |
| `-v` | view the files (read only) |
| `-s<string>` | start by searching for **_<string>_** |
| `-x <file>` | run the command file **_<file>_** |
| `@<file>` | run **_<file>_** instead of the startup file |
| `-r` | restricted: no running commands, or reading or writing other files |
| `--help`, `--version` | |

## Keys

`C-` is Ctrl, and `M-` is Meta: Escape and then the key (or Alt, on the
SBC-3's keyboard). F1 shows the help file.

| Key | |
|---|---|
| `C-X C-F` | open a file (Tab completes the name) |
| `C-X C-S` | save |
| `C-X C-W` | save as |
| `C-X C-C` | quit |
| `C-G` | stop what's being typed |
| `C-S`, `C-R` | search forwards, backwards: type the text, then Escape |
| `C-X S`, `C-X R` | search as you type |
| `M-R` | replace |
| `M-Space`, `C-W`, `C-Y` | mark, cut to it, paste (`C-K` cuts to the end of the line) |
| `C-X 2`, `C-X 1`, `C-X O` | split the window, back to one, the next window |
| `C-X B`, `C-X C-B` | another buffer, the list of them |
| `M-<`, `M->` | the start, the end |
| `C-X !` | run a Mega-DOS command, and wait for Space or Return |

The arrow keys, Page Up and Page Down work too, and Home and End go to
the start and end (set up by the startup file).

## Files

uemacs runs the startup file `emacs.rc` from `$HOME`, if that's set, or
the current directory, or `lib/uemacs/` on any disk. The tools disk has
one there (µEMACS's `ue.rc`), which sets up the help (F1, `M-?`) and a
tab width of 4, and the help file, `emacs.hlp`. A copy of `emacs.rc` in
your own directory can change anything.

## Not on Mega-DOS

There's no shell to go into (`C-X C`). Files
aren't locked. Characters are shown in Latin-1 (what the ACRTC-3's font
has, and what its keyboard types): the rest show as `?`, though they're
kept in the file.

## Changes for Mega-DOS

All are under `__MEGA_DOS__` (set by the Makefile), so the sources still
build for other systems:

- `estruct.h`: Mega-DOS's settings, first: m68k-linux-gnu-gcc defines
  `__linux__` and `__unix__`, so the guesses after them would say UNIX.
- `megados.c` (new): the screen and keyboard. Output is buffered and
  written to the console, using only sequences it understands, and the
  alternate screen (`ESC [ ?1049h`); reverse video is sent only when it
  changes. The terminal isn't asked to scroll: the console has no
  scrolling region, and making one from deleting and inserting lines
  moved the mode line about, slowly on the ACRTC-3, so the display writes
  the lines that change instead. Input waits 100ms after an Escape for a `[`, so Escape on its
  own is still Meta. `termio.c`, `posix.c` and `tcap.c` aren't built.
- `input.c`: file name completion lists the directory itself, with
  `opendir()`, instead of asking the shell to `echo name*` into a file.
- `spawn.c`: `C-X !` and `C-X $` run the command with `system()`.
  `C-X @` (a command's output in a window) and `C-X #` (filter the
  buffer through a command) use Mega-DOS's redirection (`cmd > file`,
  `cmd < in > out`), so they need a ROM that has it. Their temporary
  files go in `TMPDIR`, or `HOME`, or the current directory. A filter
  that fails (a non-zero status, or an unknown command) leaves the
  buffer as it was; `C-X @` shows the output either way, error messages
  included.
- `flook.c`: looks in `lib/uemacs` on each disk, and splits `PATH` at `:`.
- `utf8.c`: no `wcwidth()`; every character is one wide.
- `main.c`: no `setlocale()`.
- `retcode.h`: libmega's `ctype.h` defines `TRUE` and `FALSE`.
- `bindable.c` (`exit()` is in libmega's `unistd.h`), `wrapper.c`
  (no `mkstemp()`), `search.c` (`BELL`), `eval.c` (a const warning).

uEmacs/PK's copying policy (README) allows it for any non-commercial
purpose.
