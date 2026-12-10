# man - show a manual page

## Synopsis

```
man
man <name>
man <file>
man -k <word>
man -c <name>
```

## Description

**man** shows a manual page: a Markdown document, formatted for the
terminal and shown a screen at a time. Headings, paragraphs, **bold**,
*emphasis* (underlined), `code` (bold), lists, quotes, code blocks and
tables are all laid out to fit the screen.

With no arguments, it lists the pages there are.

**_<name>_** is looked for as **_<name>_.md** in each directory on
**MANPATH**. A **_<file>_** with a `/` in its name, or one ending `.md` that's
in the current directory, is shown as it is, so any Markdown file can be read
with **man**: `man /cf0a/src/README.md`.

## Options

| Option | |
|---|---|
| `-k` *word* | list the pages whose name or title has *word* in it, in any case |
| `-c` | print the page, formatted, without paging (and without bold) |

## Keys

| Keys | |
|---|---|
| `Space` `f` `PgDn` | a screen on |
| `b` `w` `PgUp` | a screen back |
| `Return` `j` `Down` | a line on |
| `k` `y` `Up` | a line back |
| `d` `u` | half a screen on, or back |
| `g` `<` `Home` | the top |
| `G` `>` `End` | the end |
| `/` *text* `Return` | search for *text*, in any case; matches are shown in reverse |
| `n` `N` | the next match, or the one before |
| `Ctrl-L` | redraw the screen |
| `h` `?` | help |
| `q` | quit |

## Environment

- **MANPATH**: the directories to look in, separated by `:`, as for
  **PATH**. A `*` as the first part of one means every mounted disk.
  Without it, **man** looks in the **man** directory on each disk, as if it
  were `set MANPATH /*/man`.
- **LINES**, **COLUMNS**: the screen's size, if it isn't 24 by 80:
  `set LINES 30` for the whole of the ACRTC-3's screen.

## Writing pages

A page is a Markdown file in a **man** directory: start it with a `#`
heading, which **man -k** shows as its title, and use `##` headings for its
sections. Fenced code blocks (between lines of three backquotes) are shown
as they are, so they're the place for synopses and examples.

## See also

**megados** (the monitor and its commands), **cc**, **make**, **ar**, **curses**.
