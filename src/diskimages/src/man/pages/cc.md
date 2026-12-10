# cc - compile and link C programs

## Synopsis

```
cc [-c | -S | -E] [-o file] [-O[n]] [-Idir] [-Dname[=value]]
   [-Ldir] [-lname] [-s] [-v] [-k] file ...
```

## Description

**cc** compiles and links C programs on the board, as **cc** does on Unix, by
running **vbccm68k**, **vasm** and **vlink** in turn.

Files ending `.c` are compiled, those ending `.s`, `.S` or `.asm` are
assembled, and anything else (`.o` objects, `.a` libraries) goes to the
linker, in the order given, along with the **-l** libraries. Without **-o**,
the program is called **a.out**.

The headers, the library and the tools are found from where **cc** itself
is: **cc** in **/cf0a/bin** uses **/cf0a/include**, **/cf0a/lib** and
**/cf0a/bin**, whatever the tools disk is mounted as.

Intermediate files go in the current directory, as **cc0.s**, **cc1.o** and
so on, and are removed afterwards.

## Options

| Option | |
|---|---|
| `-c` | compile (or assemble) to an object file, `x.o`, and don't link |
| `-S` | compile to assembler, `x.s` |
| `-E` | preprocess only, to the screen (or to **-o**'s file) |
| `-o` *file* | the output's name |
| `-O0` | no optimisation (vbcc's `-O=0`) |
| `-O`, `-O1` | optimise (`-O=991`) |
| `-O2`, `-O3` | optimise more (`-O=1023`) |
| `-Os` | optimise for size (`-O=991 -size`) |
| `-O=`*n* | pass vbcc's `-O=`*n* straight on |
| `-I`*dir* `-D`*name*[`=`*value*] | for the preprocessor |
| `-L`*dir* `-l`*name* | for the linker: `-lm`, `-lcurses` |
| `-s` | strip the program |
| `-nostdlib` | don't link crt0.o, libmega or libgcc |
| `-std=c89`, `-ansi` | C89; otherwise it's C99 |
| `-w` | no warnings |
| `-Werror` | warnings are errors |
| `-funsigned-char` | plain `char` is unsigned |
| `-Wl,`*a*`,`*b* | pass *a* and *b* to vlink (and `-Wa,` to vasm, `-Wc,` to vbcc) |
| `-B` *dir* | the tools disk is *dir*, not where **cc** is |
| `-k` | keep the intermediate files |
| `-v` | show each command before running it |

Without any **-O**, vbcc's light default (`-O=1`) is used, which compiles
quickest. `-g`, `-pipe`, `-pedantic`, `-U` and other `-W`, `-f` and `-m`
options are accepted, for Makefiles written for gcc, but do nothing.

## Examples

```
cc hello.c                       a.out, from hello.c
cc -O -o hello hello.c util.c    compile both, and link them as hello
cc -c util.c                     util.o
cc -o prog main.c -L. -lmine     link with libmine.a, from here
cc -v -o hi hi.c                 show what it runs
```

## Notes

At `-O2` and above, vbcc can lose the `unsigned` when converting a 64-bit
integer to floating point: lower levels get it right.

## See also

**make**, **ar**, **curses**.
