# BCPL for Mega-DOS

Martin Richards' BCPL Cintcode system (cintsys), with the BCPL compiler,
running under Mega-DOS. BCPL programs are compiled to Cintcode, a compact
byte code, which cintsys interprets. The compiler is itself a Cintcode
program, so everything runs on the board.

From https://www.cl.cam.ac.uk/~mr10/BCPL.html: the 3 January 2019
distribution (as archived in https://github.com/sam-falvo/Cintpos, under
ATTIC/BCPL). See cintcode/README.distribution for its terms: it is
"free of charge to individuals for private use and to academic
institutions", and Martin Richards asks to be sent an e-mail if you
install it.

## Using it

The tools disk has `bin/cintsys` and the BCPL system in `bcpl/`. Start it
with `cintsys`; `logout` (or `quit`) comes back to Mega-DOS.

    > cintsys
    BCPL 32-bit Cintcode System (3 Jan 2019)
    0.000> bcpl hello.b to hello
    ...
    0.092> hello
    Hello from BCPL on the 68030!

- **Files** are Mega-DOS's, relative to the current directory when
  cintsys was started.
- **Commands** are found in `bcpl/cin`, **headers** (`GET "libhdr"`) in
  `bcpl/g` and **scripts** (for `c`) in `bcpl/s`. These come from the
  environment variables BCPLROOT, BCPLPATH, BCPLHDRS and BCPLSCRIPTS,
  which default to the `bcpl` directory beside the `bin` directory cintsys
  was run from.
- **Memory**: cintsys takes 300,000 words (1.2MB) for BCPL, or less if
  there isn't that much free; `cintsys -m <words>` sets it. The compiler
  sizes its workspace to fit unless given `size <words>`.
- **Rebuilding**: from the `bcpl` directory, `c bc <command>` recompiles
  `com/<command>.b` into `cin/`, and `c bs <file>` recompiles a system file
  (`boot`, `blib`, `cli`, `dlib`) into `cin/syscin/`. The compiler rebuilds
  itself with `c bc bcpl`, giving an identical `cin/bcpl`.
- **Not available**: shell commands (`sys(Sys_shellcom, ...)`), sound,
  graphics (SDL/OpenGL), joysticks.

The manual is bcplman.pdf on Martin Richards' page.

## Native code

BCPL programs can also be compiled to 68030 machine code, which runs
about ten times as fast as Cintcode and needs no cintsys. On the tools
disk, mounted as `/cf0`:

    > nbc hello
    > hello
    Hello from BCPL on the 68030!

`nbc` (a script, like `vcl` for C) compiles `hello.b` to Sial, the BCPL
compiler's intermediate code (`bcpl2sial`), translates that to assembler
(`sial-68k`), assembles it with vasm and links it with vlink against
`lib/libbcpl.a`, the run-time library. See native/README.md.

`bcplc` does the same, with `cc`'s options (`-o`, `-c`, `-S`, `-I`,
`-l`, `-v`, ...), and works whatever the tools disk is mounted as:

    > bcplc -o hello hello.b

See `man bcplc`.

## What's here

| | |
|---|---|
| `cintsys.c`, `cintsys.h`, `cinterp.c`, `kblib.c`, `nrastlib.c` | the distribution's C (sysc/), with `forMegaDOS` sections |
| `fasterp.c` | the fast interpreter: cinterp.c with FASTyes |
| `INT.h` | the distribution's generated types header, for the 68030 |
| `megados.c` | what Mega-DOS doesn't provide: clock(), system(), the BCPL environment variable defaults, and stubs for SDL/OpenGL/joystick/extensions |
| `libm/` | the single-precision maths functions BCPL's floating point uses (sinf, powf, ...), from musl 1.2.6 (MIT licence, libm/COPYRIGHT) |
| `native/` | native code: the run-time library, the native `bcpl2sial` and `sial-68k`, and `nbc` (native/README.md) |
| `cintcode/` | the BCPL system, which goes on the disk as `bcpl/`: `cin` (compiled, big-endian Cintcode), `g` (headers), `s` (scripts), and the sources of the system (`sysb`) and commands (`com`) |

The C is under the LGPL (COPYING), as in the distribution.

## Changes to the distribution

- **The compiler on a big-endian machine.** The code generator copied
  each static value (`TABLE` items) into a word "in little-ender order",
  which only works on a little-endian host: compiled on the 68030, every
  table came out byte-swapped. Martin Richards makes his big-endian files
  on a little-endian machine, so it doesn't show there. Fixed in
  com/bcplcgcin.b (and the fbcpl, sbcpl and safebcpl variants).
- **The compiler's workspace** shrinks to fit the memory there is when no
  `size` is given (com/bcplfe.b). The default, 300,000 words, needs more
  than the whole of cintsys's default memory here.
- The compilers `GET "com/..."` instead of `GET "../cintcode/com/..."`, so
  they can be rebuilt from the `bcpl` directory.
- `com/sial-68k.b` is new: the translator from Sial to 68030 assembler,
  for native code. `cin/bcpl2sial` and `cin/bcplint` are rebuilt with the
  fixed compiler.
- cintsys: Mega-DOS settings (memory, keyboard, delays, the time of day),
  and the single-precision maths functions used consistently for 32-bit
  BCPL's floating point.

The Cintcode in `cintcode/cin` was compiled from these sources: the
system and commands by cross-compiling (`oender`) on a little-endian
machine, then the compiler again with itself, on this cintsys.

## Known differences

`cmpltest` reports 2 failures out of 489, in its GB2312 string test: in
GB2312 mode the compiler stores a two-byte character in the machine's
byte order, and the test expects little-endian order.
