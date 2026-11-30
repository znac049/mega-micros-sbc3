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

    vbccm68k -quiet -elf -cpu=68030 -O=1023 -I<include dir> hello.c -o=hello.s
    vasm -quiet -Felf -elfregs -nolocpfx -m68030 -o hello.o hello.s

`-elf` makes code for ELF, with C names as they are (no leading `_`) and
`%` before register names; vasm needs `-elfregs` and `-nolocpfx` to read
it. The object then links with the C library like code from gcc.

`-O=` takes a bit mask of optimisations, not a level: vc turns `-O` into
`-O=991` and `-O2` into `-O=1023`.

vbcc's own target files (its headers and `vclib`) aren't here. Code that
needs vbcc's run-time support, such as 64-bit multiply and divide
(`__mulint64_020` and so on) or floating point, won't link without it.

## Memory

vbcc builds whole functions, and much of the file, in memory. A 60-75KB
source file (after preprocessing) needs about 2MB, and 110KB about 3MB, so
bank 1 helps with big files. If memory runs out, vbcc reports error 12
("out of memory"), then may crash while tidying up. Its stack use stays
under 16KB, well inside the 64KB a program gets.
