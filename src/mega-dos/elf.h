/* 
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/


#pragma once

#include <ctype.h>

#define EI_NIDENT       16

#define EI_MAG0         0
#define EI_CLASS        4
#define EI_DATA         5
#define EI_VERSION      6

#define ELFCLASS32      1
#define ELFDATA2MSB     2           // big-endian
#define EV_CURRENT      1

#define ET_EXEC         2
#define EM_68K          4

#define SHT_SYMTAB      2
#define SHT_RELA        4
#define SHF_ALLOC       0x2
#define SHN_UNDEF       0
#define SHN_ABS         0xfff1
#define SHN_LORESERVE   0xff00

// m68k relocation types
#define R_68K_NONE      0
#define R_68K_32        1
#define R_68K_16        2
#define R_68K_8         3
#define R_68K_PC32      4
#define R_68K_PC16      5
#define R_68K_PC8       6

#define ELF32_R_SYM(i)  ((i) >> 8)
#define ELF32_R_TYPE(i) ((i) & 0xff)

#define PT_LOAD         1
#define PT_GNU_STACK    0x6474e551      // its p_memsz: the stack the program wants (ld -z stack-size=)

#define PF_X            0x1
#define PF_W            0x2
#define PF_R            0x4

struct elf32_ehdr {
    uint8_t     e_ident[EI_NIDENT];
    uint16_t    e_type;
    uint16_t    e_machine;
    uint32_t    e_version;
    uint32_t    e_entry;
    uint32_t    e_phoff;
    uint32_t    e_shoff;
    uint32_t    e_flags;
    uint16_t    e_ehsize;
    uint16_t    e_phentsize;
    uint16_t    e_phnum;
    uint16_t    e_shentsize;
    uint16_t    e_shnum;
    uint16_t    e_shstrndx;
};

typedef struct elf32_ehdr elf32_ehdr_t;

struct elf32_phdr {
    uint32_t    p_type;
    uint32_t    p_offset;
    uint32_t    p_vaddr;
    uint32_t    p_paddr;
    uint32_t    p_filesz;
    uint32_t    p_memsz;
    uint32_t    p_flags;
    uint32_t    p_align;
};

typedef struct elf32_phdr elf32_phdr_t;

struct elf32_shdr {
    uint32_t    sh_name;
    uint32_t    sh_type;
    uint32_t    sh_flags;
    uint32_t    sh_addr;
    uint32_t    sh_offset;
    uint32_t    sh_size;
    uint32_t    sh_link;
    uint32_t    sh_info;
    uint32_t    sh_addralign;
    uint32_t    sh_entsize;
};

typedef struct elf32_shdr elf32_shdr_t;

struct elf32_sym {
    uint32_t    st_name;
    uint32_t    st_value;
    uint32_t    st_size;
    uint8_t     st_info;
    uint8_t     st_other;
    uint16_t    st_shndx;
};

typedef struct elf32_sym elf32_sym_t;

struct elf32_rela {
    uint32_t    r_offset;
    uint32_t    r_info;
    int32_t     r_addend;
};

typedef struct elf32_rela elf32_rela_t;

// The structs must match the on-disk layout exactly
_Static_assert(sizeof(elf32_ehdr_t) == 52, "elf32_ehdr_t must be 52 bytes");
_Static_assert(sizeof(elf32_phdr_t) == 32, "elf32_phdr_t must be 32 bytes");
_Static_assert(sizeof(elf32_shdr_t) == 40, "elf32_shdr_t must be 40 bytes");
_Static_assert(sizeof(elf32_sym_t) == 16, "elf32_sym_t must be 16 bytes");
_Static_assert(sizeof(elf32_rela_t) == 12, "elf32_rela_t must be 12 bytes");
