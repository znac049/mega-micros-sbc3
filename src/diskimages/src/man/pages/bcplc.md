# bcplc - compile and link BCPL programs to machine code

## Synopsis

```
bcplc [-c | -S] [-o file] [-Idir] [-Ldir] [-lname] [-s] [-v] [-k]
      [-comments] [-Wb,opts] [-Ws,opts] [-Wa,opts] [-Wl,opts] file ...
```

## Description

**bcplc** compiles BCPL programs to 68030 machine code and links them, as
**cc** does for C. It runs the same tools as the **nbc** script:
**bcpl2sial** (the BCPL compiler, making Sial), **sial-68k** (Sial to
assembler), **vasm** and **vlink**, with the BCPL run-time library,
**libbcpl.a**. The program runs on its own, without **cintsys**.

Files ending `.b` are compiled, `.sial` translated, `.asm` and `.s`
assembled, and anything else (`.o` objects, `.a` libraries) goes to the
linker, in the order given, along with the **-l** libraries. Without
**-o**, the program is called **a.out**.

A program can have only one BCPL file, though that can have several
sections (`GET` other files into it). Separately compiled BCPL files would
each need their global initialisation routine called, which the run time
doesn't do yet. Objects from C or assembler can be linked with it.

Headers (`GET "libhdr"`) are looked for in the current directory, then in
the **-I** directories, then in **BCPLHDRS** (or **bcpl/g** on the tools
disk). The compiler, the library and the tools are found from where
**bcplc** itself is: **bcplc** in **/cf0a/bin** uses **/cf0a/bin**,
**/cf0a/lib** and **/cf0a/bcpl/g**, whatever the tools disk is mounted as.

Intermediate files go in the current directory, as **bc0.sial**,
**bc1.asm**, **bc2.o** and so on, and are removed afterwards.

## Options

| Option | |
|---|---|
| `-c` | compile (or assemble) to an object file, `x.o`, and don't link |
| `-S` | compile to assembler, `x.asm` |
| `-o` *file* | the output's name |
| `-I`*dir* | look for headers in *dir* too |
| `-L`*dir* `-l`*name* | for the linker |
| `-s` | strip the program |
| `-comments` | put each Sial instruction in the assembler, as a comment |
| `-Wb,`*a*`,`*b* | pass *a* and *b* to **bcpl2sial**, as its keywords: `-Wb,eqcases`, `-Wb,xref` |
| `-Ws,`*a*`,`*b* | pass *a* and *b* to **sial-68k** |
| `-Wa,`*a*`,`*b* `-Wl,`*a*`,`*b* | pass *a* and *b* to **vasm** or **vlink** |
| `-B` *dir* | the tools disk is *dir*, not where **bcplc** is |
| `-k` | keep the intermediate files |
| `-v` | show each command before running it |

`-g`, `-pipe`, `-O` and other `-W`, `-f` and `-m` options are accepted, for
Makefiles, but do nothing.

## Examples

```
bcplc hello.b                    a.out, from hello.b
bcplc -o hello hello.b           the program hello
bcplc -S -comments hello.b       hello.asm, with the Sial in it
bcplc -o prog prog.b cstuff.o    with a C object
bcplc -v -o hi hi.b              show what it runs
```

## Notes

A program's stack is 50,000 words (200KB); the environment variable
**BCPLSTACK** sets another size, in words. The BCPL library has `writef`,
streams and files, `rdargs`, coroutines, floating point and `stop`, but no
loader (`loadseg`) and no CLI.

## See also

**cc**, **nbc**, **cintsys**; bcpl/README.md and bcpl/native/README.md in
the source.
