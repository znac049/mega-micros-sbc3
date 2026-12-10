# kilo - a small text editor

## Synopsis

```
kilo <file>
```

## Description

**kilo** is Salvatore Sanfilippo's small text editor, about 1,300 lines of C,
which drives the terminal with VT100 escape codes, so it works over the
serial console. It edits **_<file>_**, which is created when it's first saved
if it isn't there.

C and C++ files (`.c`, `.h`, `.cpp`, `.hpp`, `.cc`) are shown in colour:
comments, keywords, strings and numbers.

It's on the ROM disk (**/rom0/bin**) and the tools disk.

## Keys

| Key | |
|---|---|
| `Ctrl-S` | save |
| `Ctrl-Q` | quit; with unsaved changes, press it 3 more times to quit without saving |
| `Ctrl-F` | find: type the text, then the arrow keys go to the next or previous match, `Return` stops there, `Esc` goes back to where you were |
| arrow keys | move |
| `Home`, `End` | the start or end of the line |
| `Page Up`, `Page Down` | a screen up or down |
| `Backspace`, `Delete`, `Ctrl-H` | delete the character before the cursor |
| `Return` | a new line |

`Ctrl-C` is ignored, so it can't lose changes.

## Notes

The screen's size is asked of the terminal when **kilo** starts. If the
terminal doesn't answer, 80 by 24 is assumed. A terminal window that's
resized while **kilo** runs isn't noticed.

Some terminal programs use `Ctrl-S` and `Ctrl-Q` for flow control
(XON/XOFF) and never pass them on. If saving or quitting does nothing, turn
software flow control off in the terminal program.

Status messages clear after 5 seconds, timed by the board's millisecond
counter.

## See also

The upstream project: <https://github.com/antirez/kilo>.
