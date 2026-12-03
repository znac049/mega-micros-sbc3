# vbcc on the Mega-Micros SBC-3

This builds `vbccm68k`, vbcc's C compiler for the 68k, to run on the board.
It goes on the tools disk.

## What's here

- `Makefile` replaces vbcc's own, which builds for the host; that one is
  kept as `Makefile.unix`.
- `mega/dt.h` and `mega/dt.c` say which of the board's C types hold each of
  vbcc's target types. vbcc's own build makes them with `dtgen`, which
  asks a series of questions. These are its answers for the board: `dtgen`
  was built for m68k Linux with `-std=c99`, run under `qemu-m68k`, answering
  `y` to "Are you building a cross-compiler?" (so that it checks each type)
  and taking the default for the rest. The types all match the board's own,
  so `long double` is held in a `double` (both are 64-bit IEEE on the 68k
  target) and no conversion code is needed. They only need making again for
  a vbcc whose `datatypes/` or `machines/m68k/machine.dt` has changed.
- `compat/stddef.h` hides the library's BELL, BS, CR and LF macros, as for
  vasm.

## What isn't

`vc`, vbcc's frontend, isn't built: it runs the compiler, assembler and
linker as separate programs, and the monitor runs one program at a time.
Run them in turn instead.

## Using it

The tools disk has what's needed to build a program on the board: the
library's headers in `/include`, and in `/lib` the library itself
(`libmega.a`, with vbcc's run-time support), `crt0.o`, `libgcc.a` and
`program.ld`, the link script for vlink. With the tools disk mounted as
`/cf0` (use its real name):

    vbccm68k -quiet -elf -cpu=68030 -O=1023 -I/cf0/include hello.c -o=hello.s
    vasm -quiet -Felf -elfregs -nolocpfx -nowarn=62 -m68030 -o hello.o hello.s
    vlink -b elf32m68k -T/cf0/lib/program.ld -L/cf0/lib -o hello /cf0/lib/crt0.o hello.o -lmega -lgcc

`-elf` makes code for ELF, with C names as they are (no leading `_`) and
`%` before register names; vasm needs `-elfregs` and `-nolocpfx` to read
it, and `-nowarn=62` stops it warning about `__va_start`, which vbcc
handles itself. The object then links with the C library like code from
gcc. `crt0.o` must come first.

`-O=` takes a bit mask of optimisations, not a level: vc turns `-O` into
`-O=991` and `-O2` into `-O=1023`.

`-cpu=68030` matters: for the 68000, vbcc calls helpers for 32-bit
division that take their arguments in registers, which the library
doesn't have.

The run-time support vbcc calls (64-bit multiply, divide and shifts, and
floating point without an FPU) is in the library (`src/lib/vbcc`), built by
gcc on top of its own 64-bit code and softfp. Things to know:

- vbcc converts decimal constants itself, and some come out a little off
  in their last few bits (`3.4e38` by one bit, the largest double by six).
  `-0.0` comes out as `0.0`. vbcc built for the PC does the same.
- With every optimisation on (`-O=1023`), vbcc can lose an `unsigned`
  when converting a 64-bit integer to floating point, treating a value of
  2^63 or more as negative. Lower optimisation gets it right.
- vbcc compares floating point by calling a helper that returns less,
  equal or greater, so a comparison with a NaN can't always be right:
  `<`, `<=` and `==` are false and `!=` true, as they should be, but `>`
  and `>=` are true.

## Memory

vbcc builds whole functions, and much of the file, in memory. A 60-75KB
source file (after preprocessing) needs about 2MB, and 110KB about 3MB, so
bank 1 helps with big files. If memory runs out, vbcc reports error 12
("out of memory"), then may crash while tidying up. Its stack use stays
under 16KB, well inside the 64KB a program gets.
