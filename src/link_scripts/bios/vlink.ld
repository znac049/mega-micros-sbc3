/*
 * Link script for programs linked on the board by vlink, which can't read
 * program.ld: it doesn't know STARTUP, OUTPUT_FORMAT, INCLUDE, REGION_ALIAS,
 * MEMORY regions or DEFINED(). The layout is the same - the program at
 * _PROGRAM_BASE (keep it the same as memory.ld's), then its read-only
 * data, then its data (starting with the constructor and destructor
 * arrays) and bss - so
 * crt0 and libmega find what they expect.
 *
 *   vlink -b elf32m68k -T/<disk>/lib/program.ld -L/<disk>/lib -o prog \
 *         /<disk>/lib/crt0.o prog.o ... -lmega -lgcc
 *
 * crt0.o must come first. The sections vasm makes are called CODE, DATA
 * and BSS, unless the source names them.
 */

ENTRY(_start)

_PROGRAM_BASE = 0x00040000;

SECTIONS
{
  .text _PROGRAM_BASE :
  {
    _code_start = .;
    *(CODE)
    *(.text*)
    _code_end = .;
  }

  .rodata ALIGN(4) :
  {
    _rodata_start = .;
    *(.rodata*)
    _rodata_end = .;
  }

  .data ALIGN(4) :
  {
    _data_start = .;

    /*
     * What crt0 calls before main(), and exit() calls last, in reverse.
     * Here, not in .rodata: the compiler marks the arrays writable, and
     * vlink would warn about .rodata becoming writable in every link.
     */
    . = ALIGN(4);
    __init_array_start = .;
    KEEP(*(.preinit_array))
    KEEP(*(SORT(.init_array.*)))
    KEEP(*(.init_array))
    __init_array_end = .;

    . = ALIGN(4);
    __fini_array_start = .;
    KEEP(*(SORT(.fini_array.*)))
    KEEP(*(.fini_array))
    __fini_array_end = .;

    *(DATA)
    *(.data*)
    . = ALIGN(4);
    _data_end = .;
  }

  .bss ALIGN(4) :
  {
    _bss_start = .;
    *(BSS)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _bss_end = .;
  }

  _end = .;

  /* Not loaded: every input section must go somewhere, or vlink stops */
  .comment (NOLOAD) : { *(.comment) *(.note*) *(.debug*) *(.eh_frame) *(.gnu*) }
}
