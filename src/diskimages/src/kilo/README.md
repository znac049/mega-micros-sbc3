# kilo on the Mega-Micros SBC-3

[kilo](https://github.com/antirez/kilo) is Salvatore Sanfilippo's small text
editor: about 1,300 lines of C that drive the terminal with VT100 escape
codes, so it works over the serial console. This is kilo as of commit
323d93b (January 2025), BSD licence (see LICENSE). It goes on the tools
disk.

    kilo <file>

| Key | |
|---|---|
| Ctrl-S | save |
| Ctrl-Q | quit (press it 4 times to quit without saving changes) |
| Ctrl-F | find (arrow keys for the next or previous match, Enter to stop there, Esc to go back) |
| arrows, Home, End, Page Up/Down | move |

C files (`.c`, `.h`, `.cpp`) get syntax colouring.

## Changes for the board

They're in kilo.c, inside `#ifdef MEGA_MICROS` (built with `-DMEGA_MICROS`):

- No termios: the console is a serial port, which is already raw (no echo,
  no line editing). Instead of raw mode's 100ms read timeout, `term_read()`
  waits up to 100ms for a key with `char_available()` and `ticks()`.
- The screen size comes from the terminal itself (kilo's `ESC[6n` query);
  if it doesn't answer, 80x24 is assumed. There's no SIGWINCH, so a
  terminal window that's resized isn't noticed until kilo is run again.
- `time()` is the millisecond counter divided by 1000, as the board may
  have no clock (it's only used to clear status messages after 5 seconds).
- `getline()` is included; saving opens the file with `O_TRUNC` instead of
  calling `ftruncate()`. Neither is in the library.
- The screen is cleared on exit.

Two small improvements that aren't board-specific: Home and End work
(kilo reads them but did nothing with them, and PuTTY's `ESC[1~`/`ESC[4~`
forms are understood too), and other special keys are ignored instead of
being inserted into the text as junk.

## Terminal settings

Ctrl-S and Ctrl-Q are also XOFF and XON. If the terminal program does
software flow control, it will take them for itself, and Ctrl-S will seem
to freeze the screen: turn flow control off (PuTTY doesn't use it; in Tera
Term it's Setup -> Serial port -> Flow control: none).
