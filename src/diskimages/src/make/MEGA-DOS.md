# make on Mega-DOS

This is [pdpmake](https://github.com/rmyorston/pdpmake), Ron Yorston's
public domain POSIX make, with its default extensions (`ifdef`/`ifeq`
conditionals, `:=`, double-colon rules, chained inference rules, `-C`, and
more: see its README), taken from its GitHub repository at commit 02f03e2. See `pdpmake.1` for how to use it.
It's installed on the tools disk as `make`.

## How it runs commands

Each line of a rule is run with `system()`, which on Mega-DOS runs it as
though it had been typed at the prompt: built-in commands (`rm -f`,
`copy`, `mkdir -p`, `echo`, ...), scripts such as `vcl`, and programs
(which must be relocatable: the standard builds are). make carries on
when the command is done, and stops if it failed, as usual (`-k`, `-i`
and a `-` before the command work as normal).

## Compiling C

`$(CC)` is `cc` (in the tools disk's `bin`), which runs vbcc, vasm and
vlink as cc does on Unix, so make's built-in rules work: `.c.o`
(`$(CC) $(CFLAGS) -c $<`) and `.c` (`$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<`).
The default `CFLAGS` is `-O1`, which cc takes as vbcc's `-O=991`. See
`man cc` (or `src/diskimages/src/cc/cc.c`) for cc's options, and the tools disk's
`src/Makefile` for an example.

`$(AR)` is `ar`, also in the tools disk's `bin`, so the built-in `.c.a`
rule (`$(AR) $(ARFLAGS) $@ $*.o`) works, as do `lib.a(member.o)` targets.
See `man ar` (or `src/diskimages/src/ar/ar.c`) for its options.

## What's different

- There's no shell, so a line is one command: no `;`, `&&`, `|`,
  redirection or `$$(...)`. Use a line for each command. Quotes work as
  in a shell (`"..."`, `'...'`), so `-DMSG="hello world"` is one argument.
- Commands' output can't be captured, so `VAR != command` and
  `$(shell command)` come out empty.
- Parallel builds (`-j`) run one command at a time.
- Options must come before targets and macro definitions on the command
  line (`make -k all`, not `make all -k`).
- Environment variables work as on Unix: they become macros (unless `-e`
  says otherwise), and `MAKEFLAGS` and macros given on the command line are
  passed to a `$(MAKE)` run from a rule. As the command line is replaced
  by the monitor too, a `$NAME` left in a command after make has finished
  with it (`$$HOME` in a Makefile) is replaced from the environment.
- File times come from the filesystem: to the second on ext2, to two
  seconds on FAT. A file made within the same second as what it's made
  from counts as up to date.
- `make -t` touches a file by writing its first byte back.
- A break (Ctrl-C) stops the command and make.
- Wildcards in file names (`$(wildcard ...)`, `*.c` in a prerequisite)
  work in the last part of a path only.

## Changes to pdpmake's sources

Everything else Mega-DOS needs is in `mega_compat.h`, `mega_compat.c` and
`compat/`. The sources themselves differ from pdpmake's only here, each
under `#ifdef __MEGA_DOS__` or harmless elsewhere:

- `make.h`: `TRUE` and `FALSE` are `#undef`ed first, and `file` is renamed
  (Mega-DOS's `<stdio.h>` has a `struct file` of its own).
- `modtime.c`: a file's time comes from `st_mtime` (Mega-DOS has no
  `st_mtim`).
- `make.c`: commands aren't given a `set -e;` prefix.
