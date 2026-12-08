# Native BCPL for Mega-DOS

BCPL compiled to 68030 machine code. A program goes through:

1. `bcpl2sial`: the BCPL compiler's front end, with a code generator
   that makes Sial, the intermediate code Martin Richards designed for
   translating to machine code (`../cintcode/g/sial.h`).
2. `sial-68k`: translates Sial to 68030 assembler, for vasm
   (`../cintcode/com/sial-68k.b`, new, modelled on the distribution's
   `sial-arm.b`).
3. vasm, then vlink with `libbcpl.a`, the run-time library.

`bcpl2sial` and `sial-68k` are themselves native BCPL programs, so all of
it runs on the board, about ten times faster than the same programs as
Cintcode.

## On the board

The tools disk has `bin/bcpl2sial`, `bin/sial-68k`, `bin/nbc` and
`lib/libbcpl.a`, beside vasm, vlink and the C library. With it mounted
as `/cf0`:

    > nbc hello

compiles `hello.b` into the program `hello`, leaving `hello.sial`,
`hello.asm` and `hello.o` beside it. `nbc` is a script, and does:

    bcpl2sial hello.b to hello.sial
    sial-68k hello.sial to hello.asm
    vasm -quiet -Felf -m68030 -o hello.o hello.asm
    vlink -b elf32m68k -q -T/cf0/lib/program.ld -L/cf0/lib -o hello /cf0/lib/crt0.o hello.o -lbcpl -lmega -lgcc

Its paths assume the tools disk is `/cf0`, as `vcl`'s do.

- `bcpl2sial` takes the compiler's options (`bcpl2sial hello.b to
  hello.sial` is the minimum) and finds headers as the compiler does,
  in BCPLHDRS, which defaults to `bcpl/g` beside the `bin` directory
  it's in.
- `sial-68k from to init comments`: `init` names the program's global
  initialisation routine (default `bcplinit`; the libraries use their
  own), and `comments` puts each Sial instruction in the assembler as a
  comment.
- A program's stack is 50,000 words (200KB), from the heap; the
  environment variable BCPLSTACK sets another size, in words. Nothing
  checks for the stack overflowing.
- The program gets the BCPL library (BLIB and DLIB, as under cintsys):
  `writef`, streams and files, `rdargs` for its arguments, coroutines,
  `getvec`, floating point, `sys(Sys_...)`, and `stop`. There is no
  loader (`loadseg`, `globin`, `callseg`), and no CLI: a program is a
  Mega-DOS program.
- A program is one file, though it may have several sections. Separately
  compiled files would need their global initialisation routines named
  and called, which `nbc` and the run time don't do yet.

## How native code works

Pointers are BCPL's word addresses (the machine address / 4), as in
Cintcode, so BCPL programs behave the same. The 68030's scaled index
addressing turns one back into a byte address as it uses it: `p!k` is
`move.l (4k,dn.l*4)`.

The Sial machine's registers are kept in registers: A in d1, B in d2,
C in d3, and the stack frame P and global vector G, as byte addresses,
in a4 and a5. d0, d4, a0, a1 and a2 are scratch; a6 and a7 are left to
C. A call puts the new frame in a0, the function in a1 and the return
address in a2, and the function stores them in its frame, which is laid
out as Cintcode's (P!0 the caller's P, P!1 the return address, P!2 the
function), so `level`, `longjump` and coroutines work as they do there.

Floating point (32-bit, as in Cintcode) and `SLCT` assignments call C
in the run time (`bcpl_fop` and `bcpl_selst` in clib.c), which uses the
same code as cintsys: software floating point for now. The next board's
68882 would be a change to sial-68k's code for those ops.

Each module of a program has a routine that puts its functions in the
global vector; `sial-68k` makes one more, `bcplinit`, which calls them
all, and the run time calls BLIB's, DLIB's and then the program's
before starting it.

## TRIPOS objects

`sial-68k from to tripos` makes a TRIPOS object file instead of a
Mega-DOS module, for the TRIPOS port: `vasm -Fbin -m68030` turns the
assembler straight into a file TRIPOS's `loadseg` reads. The layout is
the one TRIPOS's own 1985 68000 code generator made (one `T.HUNK` per
section, the section's size in word 0, its name after 12345, a global
table at the end for `globin`, `T.END`), and the code is position
independent, so nothing needs relocating. The comment at the top of
`sial-68k.b` has the details. Without `tripos`, the output is as before.

## What's here

| | |
|---|---|
| `clib.c`, `bcpl.h` | the C run time from the distribution's natbcpl (natbcpl/sysc), with `forMegaDOS` sections: `main`, `dosys` (`sys()`), floating point, files |
| `support.c` | the console, clock(), and the BCPL environment variables' defaults (as ../kblib.c and ../megados.c do for cintsys) |
| `mlib68k.asm` | starts BCPL (`callstart`), and `sys` and `changeco`, which BCPL calls (natbcpl's i386/mlib.s, for the 68030) |
| `blib.b` | the Cintcode system's BLIB, but for `clihook`, which sets up the root coroutine and the console streams, and runs `start` in a coroutine, as the CLI would. DLIB is the system's own (`../cintcode/sysb/dlib.b`) |
| `blib.asm`, `dlib.asm`, `bcpl2sial.asm`, `sial-68k.asm` | made from the BCPL sources by `regen.sh` |
| `regen.sh` | remakes the `.asm` files, with a BCPL system on the host |
| `nbc` | the script for the board |
| `nattest.b` | tests of floating point, coroutines, `SLCT`, `longjump`, files and arguments |

The build uses the `.asm` files as they are, so it needs no BCPL system;
after changing `blib.b`, `sysb/dlib.b`, `com/bcpl2sial.b` (or what it GETs)
or `com/sial-68k.b`, run `regen.sh` (see its comments).

## Testing

`cmpltest` (`../cintcode/com/cmpltest.b`) compiled with `nbc` passes as
under cintsys: 489 tests, with the same 2 GB2312 failures, which come
from compiling on a big-endian machine (../README.md). Compiled on a
little-endian machine, it has none. `nattest` reports 60 tests and no
failures. The native compiler (`com/bcpl.b` compiled with `nbc`) makes
byte-for-byte the same Cintcode as the Cintcode compiler, compiling
itself or `cmpltest`, in a tenth of the time.
