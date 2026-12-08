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


#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <machine.h>

#include "micromon.h"
#include "elf.h"

// Most program headers we'll cope with
#define MAX_PHDRS       16

/*
 * Programs are loaded from _PROGRAM_BASE (memory.ld) up: the user program
 * link scripts put CODE_START there too.
 */
extern char _PROGRAM_BASE[];
#define LOAD_MIN        ((uint32_t)_PROGRAM_BASE)

/*
 * The stack size the loaded program asked for, from its PT_GNU_STACK
 * header (link with -z stack-size=<bytes>), or 0 for the default
 */
uint32_t program_stack_size;

// CACR bits
#define CACR_EI         (1<<0)      // instruction cache enabled
#define CACR_CI         (1<<3)      // clear instruction cache

//Invalidate the instruction cache, but only if it's turned on
static void flush_icache(void) {
    uint32_t cacr = get_cacr();

    if (cacr & CACR_EI) {
        set_cacr(cacr | CACR_CI);
    }
}

static int read_fully(int fd, void *dest, uint32_t num_bytes) {
    char *p = (char *)dest;

    while (num_bytes > 0) {
        int got = read(fd, p, num_bytes);

        if (got <= 0) {
            if (got == 0) {
                errno = EIO;                // file shorter than the headers say
            }

            return NOT_OK;
        }

        p += got;
        num_bytes -= got;
    }

    return OK;
}

static int read_at(int fd, uint32_t offset, void *dest, uint32_t num_bytes) {
    if (lseek(fd, offset, SEEK_SET) != (off_t)offset) {
        errno = EIO;
        return NOT_OK;
    }

    return read_fully(fd, dest, num_bytes);
}

static int check_header(const elf32_ehdr_t *eh) {
    if ((eh->e_ident[EI_MAG0] != 0x7f) || (eh->e_ident[EI_MAG0+1] != 'E') ||
        (eh->e_ident[EI_MAG0+2] != 'L') || (eh->e_ident[EI_MAG0+3] != 'F')) {
        printk("Not an ELF file\n");
        return NOT_OK;
    }

    if (eh->e_ident[EI_CLASS] != ELFCLASS32) {
        printk("Not a 32-bit ELF file\n");
        return NOT_OK;
    }

    if (eh->e_ident[EI_DATA] != ELFDATA2MSB) {
        printk("Not a big-endian ELF file\n");
        return NOT_OK;
    }

    if ((eh->e_ident[EI_VERSION] != EV_CURRENT) || (eh->e_version != EV_CURRENT)) {
        printk("Unsupported ELF version\n");
        return NOT_OK;
    }

    if (eh->e_machine != EM_68K) {
        printk("Not an m68k program (machine type %d)\n", eh->e_machine);
        return NOT_OK;
    }

    if (eh->e_type != ET_EXEC) {
        printk("Not an executable (ELF type %d)\n", eh->e_type);
        return NOT_OK;
    }

    if ((eh->e_phentsize != sizeof(elf32_phdr_t)) || (eh->e_phnum == 0) || (eh->e_phnum > MAX_PHDRS)) {
        printk("Unsupported program headers (%d of %d bytes)\n", eh->e_phnum, eh->e_phentsize);
        return NOT_OK;
    }

    return OK;
}

/*
 * Check a loadable segment fits in the file
 */
static int check_segment(int index, const elf32_phdr_t *ph, uint32_t file_size) {
    if (ph->p_filesz > ph->p_memsz) {
        printk("Segment %d: file size is bigger than memory size\n", index);
        return NOT_OK;
    }

    if ((ph->p_offset > file_size) || (ph->p_filesz > (file_size - ph->p_offset))) {
        printk("Segment %d: extends past the end of the file\n", index);
        return NOT_OK;
    }

    if (ph->p_vaddr + ph->p_memsz - 1 < ph->p_vaddr) {
        printk("Segment %d: wraps around the end of memory\n", index);
        return NOT_OK;
    }

    return OK;
}

/*
 * Can the program go at [start, end]: in user memory, and nothing of the
 * monitor's there?
 */
static int check_range(uint32_t start, uint32_t end) {
    if ((start < LOAD_MIN) || (end > ram_end)) {
        printk("$%08x-$%08x is outside user memory ($%08x-$%08x)\n",
            start, end, LOAD_MIN, ram_end);
        return NOT_OK;
    }

    if (heap_range_in_use(start, end)) {
        printk("$%08x-$%08x overlaps memory the monitor is using\n", start, end);
        return NOT_OK;
    }

    return OK;
}

/* 
 * Does a file look like it's a big-endian m68k ELF file
 */

int is_elf(int fd) {
    elf32_ehdr_t eh;
    off_t file_size;

    file_size = lseek(fd, 0, SEEK_END);
    if (file_size == NOT_OK) {
        return NO;
    }

    if ((file_size < (off_t)sizeof(eh)) || (read_at(fd, 0, &eh, sizeof(eh)) == NOT_OK)) {
        return NO;
    }

    if (check_header(&eh) == NOT_OK) {
        return NO;
    }

    lseek(fd, 0, SEEK_SET);

    return YES;
}


/* ------------------------------------------------------------------ */
/* Relocation                                                          */
/* ------------------------------------------------------------------ */

/*
 * Programs are linked at _PROGRAM_BASE, but can be loaded somewhere else if
 * the linker kept their relocations (ld -q / --emit-relocs, vlink -q): the
 * .rela sections for the loaded sections list every place that holds an
 * absolute address. Moving the program by delta means adding delta to each
 * of those (R_68K_32), unless the address is of an absolute symbol, which
 * doesn't move. PC-relative references within the program need nothing;
 * a 32-bit one to an absolute symbol needs delta taking off. Anything else
 * (16- and 8-bit absolute addresses, GOT and PLT references) can't be
 * moved, and the program is refused.
 */

#define RELA_CHUNK      64          // relocations read at a time

typedef struct {
    int fd;
    uint32_t file_size;
    elf32_shdr_t *sh;               // the section headers
    int num_sections;
    uint16_t *sym_section;          // each symbol's section index
    uint32_t num_syms;
    int symtab;                     // its section, or -1 if not read yet
    uint32_t num_relocs;
    uint32_t align;                 // the most any loaded section needs
} relocs_t;

/* Free what read_relocs() allocated */
static void free_relocs(relocs_t *r) {
    if (r->sh != NULL) {
        bios_free(r->sh, MONITOR_PID);
        r->sh = NULL;
    }
    if (r->sym_section != NULL) {
        bios_free(r->sym_section, MONITOR_PID);
        r->sym_section = NULL;
    }
}

/* Is section i a relocation section for one that's loaded? */
static bool_t loaded_rela(const relocs_t *r, int i) {
    const elf32_shdr_t *s = &r->sh[i];

    return (s->sh_type == SHT_RELA) && (s->sh_info < (uint32_t)r->num_sections) &&
           ((r->sh[s->sh_info].sh_flags & SHF_ALLOC) != 0);
}

/*
 * Read the section headers, and see whether the program has relocations
 * for its loaded sections. Returns YES if so (r is then ready for
 * check_relocs() and apply_relocs(); free_relocs() it after).
 */
static bool_t read_relocs(int fd, const elf32_ehdr_t *eh, uint32_t file_size, relocs_t *r) {
    uint32_t sh_bytes;

    memset(r, 0, sizeof(*r));
    r->fd = fd;
    r->file_size = file_size;
    r->symtab = -1;

    if ((eh->e_shoff == 0) || (eh->e_shnum == 0) || (eh->e_shentsize != sizeof(elf32_shdr_t))) {
        return NO;
    }

    sh_bytes = eh->e_shnum * sizeof(elf32_shdr_t);
    if ((eh->e_shoff > file_size) || (sh_bytes > file_size - eh->e_shoff)) {
        return NO;
    }

    r->sh = bios_malloc(sh_bytes, MONITOR_PID);
    if ((r->sh == NULL) || (read_at(fd, eh->e_shoff, r->sh, sh_bytes) == NOT_OK)) {
        free_relocs(r);
        return NO;
    }
    r->num_sections = eh->e_shnum;

    r->align = 4;
    for (int i=0; i<r->num_sections; i++) {
        if (loaded_rela(r, i)) {
            r->num_relocs += r->sh[i].sh_size / sizeof(elf32_rela_t);
        }
        if ((r->sh[i].sh_flags & SHF_ALLOC) && (r->sh[i].sh_addralign > r->align) &&
            (r->sh[i].sh_addralign <= 0x10000)) {
            r->align = r->sh[i].sh_addralign;
        }
    }

    if (r->num_relocs == 0) {
        free_relocs(r);
        return NO;
    }

    return YES;
}

/* Read the section index of each symbol in a symbol table */
static int read_symbols(relocs_t *r, int symtab) {
    const elf32_shdr_t *s;
    elf32_sym_t syms[RELA_CHUNK];

    if (r->symtab == symtab) {
        return OK;
    }

    if ((symtab < 0) || (symtab >= r->num_sections) || (r->sh[symtab].sh_type != SHT_SYMTAB)) {
        printk("Relocations without a symbol table\n");
        return NOT_OK;
    }

    s = &r->sh[symtab];
    if ((s->sh_offset > r->file_size) || (s->sh_size > r->file_size - s->sh_offset) ||
        (s->sh_entsize != sizeof(elf32_sym_t))) {
        printk("Bad symbol table\n");
        return NOT_OK;
    }

    if (r->sym_section != NULL) {
        bios_free(r->sym_section, MONITOR_PID);
    }
    r->num_syms = s->sh_size / sizeof(elf32_sym_t);
    r->sym_section = bios_malloc((r->num_syms + 1) * sizeof(uint16_t), MONITOR_PID);
    if (r->sym_section == NULL) {
        printk("No memory for the symbol table\n");
        return NOT_OK;
    }

    for (uint32_t done = 0; done < r->num_syms; ) {
        uint32_t n = r->num_syms - done;

        if (n > RELA_CHUNK) {
            n = RELA_CHUNK;
        }
        if (read_at(r->fd, s->sh_offset + done * sizeof(elf32_sym_t), syms,
                    n * sizeof(elf32_sym_t)) == NOT_OK) {
            return NOT_OK;
        }
        for (uint32_t i = 0; i < n; i++) {
            r->sym_section[done + i] = syms[i].st_shndx;
        }
        done += n;
    }

    r->symtab = symtab;
    return OK;
}

/*
 * Go through the relocations: with apply = NO, check every one can be
 * done (nothing is written); with apply = YES, move the program, already
 * loaded at [low + delta, high + delta], by delta.
 */
static int do_relocs(relocs_t *r, uint32_t low, uint32_t high, uint32_t delta, bool_t apply) {
    elf32_rela_t rel[RELA_CHUNK];

    for (int i=0; i<r->num_sections; i++) {
        const elf32_shdr_t *s = &r->sh[i];
        uint32_t count;

        if (!loaded_rela(r, i)) {
            continue;
        }

        if ((s->sh_offset > r->file_size) || (s->sh_size > r->file_size - s->sh_offset) ||
            (s->sh_entsize != sizeof(elf32_rela_t))) {
            printk("Bad relocation section %d\n", i);
            return NOT_OK;
        }

        if (read_symbols(r, s->sh_link) == NOT_OK) {
            return NOT_OK;
        }

        count = s->sh_size / sizeof(elf32_rela_t);
        for (uint32_t done = 0; done < count; ) {
            uint32_t n = count - done;

            if (n > RELA_CHUNK) {
                n = RELA_CHUNK;
            }
            if (read_at(r->fd, s->sh_offset + done * sizeof(elf32_rela_t), rel,
                        n * sizeof(elf32_rela_t)) == NOT_OK) {
                printk("Couldn't read the relocations\n");
                return NOT_OK;
            }

            for (uint32_t j = 0; j < n; j++) {
                uint32_t type = ELF32_R_TYPE(rel[j].r_info);
                uint32_t sym = ELF32_R_SYM(rel[j].r_info);
                uint32_t where = rel[j].r_offset;
                uint16_t shndx;
                bool_t moves;           // does the symbol move with the program?

                if (type == R_68K_NONE) {
                    continue;
                }

                if (sym >= r->num_syms) {
                    printk("Relocation at $%08x: bad symbol\n", where);
                    return NOT_OK;
                }
                shndx = r->sym_section[sym];
                moves = (shndx != SHN_UNDEF) && (shndx < SHN_LORESERVE);

                if ((where < low) || (where > high) || (high - where < 3)) {
                    printk("Relocation at $%08x is outside the program\n", where);
                    return NOT_OK;
                }

                switch (type) {
                    case R_68K_32:
                    case R_68K_PC32:
                        if (moves == (type == R_68K_32)) {
                            // Absolute address of something that moves: add delta.
                            // PC-relative to something that doesn't: take it off.
                            if (apply) {
                                uint8_t *p = (uint8_t *)(where + delta);
                                uint32_t v = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                                             ((uint32_t)p[2] << 8) | p[3];

                                v = (type == R_68K_32) ? v + delta : v - delta;
                                p[0] = v >> 24;
                                p[1] = v >> 16;
                                p[2] = v >> 8;
                                p[3] = v;
                            }
                        }
                        break;

                    case R_68K_16:
                    case R_68K_8:
                        if (moves) {
                            printk("Relocation at $%08x: a %d-bit absolute address can't be moved\n",
                                where, (type == R_68K_16) ? 16 : 8);
                            return NOT_OK;
                        }
                        break;

                    case R_68K_PC16:
                    case R_68K_PC8:
                        if (!moves) {
                            printk("Relocation at $%08x: a %d-bit PC-relative address can't be moved\n",
                                where, (type == R_68K_PC16) ? 16 : 8);
                            return NOT_OK;
                        }
                        break;

                    default:
                        printk("Relocation at $%08x: type %u isn't supported\n", where, type);
                        return NOT_OK;
                }
            }
            done += n;
        }
    }

    return OK;
}

/* ------------------------------------------------------------------ */
/* Loading                                                             */
/* ------------------------------------------------------------------ */

/*
 * Load a big-endian m68k ELF executable from an open file.
 *
 * where is LOAD_DEFAULT (the address it was linked at, or anywhere there's
 * room if that isn't free and it can be moved), LOAD_ANYWHERE, or an
 * address for the program's lowest segment. Its memory is owned by owner
 * (LOADED_PROGRAM_OWNER for one run from the prompt); whatever owner had
 * before is freed first.
 *
 * Everything is checked before anything is written to memory, so a bad
 * file leaves memory untouched. On success, *entry is the start address.
 */
int load_elf_at(int fd, uint32_t *entry, uint32_t where, pid_t owner) {
    elf32_ehdr_t eh;
    elf32_phdr_t ph[MAX_PHDRS];
    off_t file_size;
    uint32_t total = 0;
    int num_loaded = 0;
    bool_t entry_ok = NO;
    uint32_t low = 0xffffffffU;
    uint32_t high = 0;
    uint32_t align = 4;
    uint32_t delta = 0;
    bool_t movable;
    bool_t claimed = NO;
    relocs_t relocs = { 0 };
    int res = NOT_OK;

    file_size = lseek(fd, 0, SEEK_END);
    if (file_size == NOT_OK) {
        return NOT_OK;
    }

    if ((file_size < (off_t)sizeof(eh)) || (read_at(fd, 0, &eh, sizeof(eh)) == NOT_OK)) {
        printk("Couldn't read the ELF header\n");
        return NOT_OK;
    }

    if (check_header(&eh) == NOT_OK) {
        errno = ENOEXEC;
        return NOT_OK;
    }

    if ((eh.e_phoff > (uint32_t)file_size) ||
        ((eh.e_phnum * sizeof(elf32_phdr_t)) > ((uint32_t)file_size - eh.e_phoff)) ||
        (read_at(fd, eh.e_phoff, ph, eh.e_phnum * sizeof(elf32_phdr_t)) == NOT_OK)) {
        printk("Couldn't read the program headers\n");
        errno = ENOEXEC;
        return NOT_OK;
    }

    /*
     * The program that was loaded before is about to be replaced: give
     * its memory back, so the new one can go there
     */
    clean_heap(owner);
    program_stack_size = 0;

    // Pass 1: check everything before touching memory
    for (int i=0; i<eh.e_phnum; i++) {
        if (ph[i].p_type == PT_GNU_STACK) {
            program_stack_size = ph[i].p_memsz;
            continue;
        }

        if ((ph[i].p_type != PT_LOAD) || (ph[i].p_memsz == 0)) {
            continue;
        }

        if (check_segment(i, &ph[i], file_size) == NOT_OK) {
            errno = ENOEXEC;
            return NOT_OK;
        }

        if ((eh.e_entry >= ph[i].p_vaddr) && (eh.e_entry - ph[i].p_vaddr < ph[i].p_memsz)) {
            entry_ok = YES;
        }

        if (ph[i].p_vaddr < low) {
            low = ph[i].p_vaddr;
        }

        if (ph[i].p_vaddr + ph[i].p_memsz - 1 > high) {
            high = ph[i].p_vaddr + ph[i].p_memsz - 1;
        }

    }

    if (entry_ok == NO) {
        printk("Entry point $%08x isn't in a loaded segment\n", eh.e_entry);
        errno = ENOEXEC;
        return NOT_OK;
    }

    movable = read_relocs(fd, &eh, file_size, &relocs);
    if (movable) {
        // Moving it must keep each of its sections as aligned as it needs
        align = relocs.align;
    }

    // Where does it go?
    if (where == LOAD_DEFAULT) {
        // Where it was linked, if that's free
        if ((low >= LOAD_MIN) && (high <= ram_end) && !heap_range_in_use(low, high) &&
            (heap_claim_range(low, high, owner) == OK)) {
            claimed = YES;
        }
        else if (movable) {
            where = LOAD_ANYWHERE;
        }
        else if (check_range(low, high) == NOT_OK) {
            errno = ENOMEM;
            goto done;
        }
        else {
            printk("$%08x-$%08x isn't free for the program\n", low, high);
            errno = ENOMEM;
            goto done;
        }
    }

    if (!claimed) {
        uint32_t new_low;

        if ((where != LOAD_ANYWHERE) && (where != low) && !movable) {
            printk("This program can only be loaded at $%08x (link it with -q to move it)\n", low);
            errno = ENOEXEC;
            goto done;
        }

        if (where == LOAD_ANYWHERE) {
            // A block from the heap, with room to align it
            uint8_t *mem = bios_malloc(high - low + 1 + align, owner);

            if (mem == NULL) {
                printk("No room for the program (%u bytes)\n", high - low + 1);
                errno = ENOMEM;
                goto done;
            }
            new_low = ((uint32_t)mem + align - 1) & ~(align - 1);
        }
        else {
            new_low = where;

            if (new_low & (align - 1)) {
                printk("$%08x isn't aligned to %u bytes, as the program needs\n", new_low, align);
                errno = EINVAL;
                goto done;
            }
            if (new_low + (high - low) < new_low) {
                errno = EINVAL;
                goto done;
            }
            if ((check_range(new_low, new_low + (high - low)) == NOT_OK) ||
                (heap_claim_range(new_low, new_low + (high - low), owner) == NOT_OK)) {
                printk("$%08x-$%08x isn't free for the program\n", new_low, new_low + (high - low));
                errno = ENOMEM;
                goto done;
            }
        }

        delta = new_low - low;

        // Check every relocation can be done before loading anything
        if ((delta != 0) && (do_relocs(&relocs, low, high, delta, NO) == NOT_OK)) {
            printk("This program can only be loaded at $%08x\n", low);
            clean_heap(owner);
            errno = ENOEXEC;
            goto done;
        }
    }

    // Pass 2: load each segment and zero the rest of it (bss)
    for (int i=0; i<eh.e_phnum; i++) {
        uint8_t *dest = (uint8_t *)(ph[i].p_vaddr + delta);

        if ((ph[i].p_type != PT_LOAD) || (ph[i].p_memsz == 0)) {
            continue;
        }

        if (ph[i].p_filesz > 0) {
            if (read_at(fd, ph[i].p_offset, dest, ph[i].p_filesz) == NOT_OK) {
                printk("Segment %d: read failed\n", i);
                goto done;
            }
        }

        memset(dest + ph[i].p_filesz, 0, ph[i].p_memsz - ph[i].p_filesz);

        total += ph[i].p_memsz;
        num_loaded++;
    }

    // Pass 3: move it, if it isn't where it was linked
    if (delta != 0) {
        if (do_relocs(&relocs, low, high, delta, YES) == NOT_OK) {
            goto done;
        }
        if (owner == LOADED_PROGRAM_OWNER) {
            printk("Loaded at $%08x (linked at $%08x: add $%08x to its map's addresses)\n",
                low + delta, low, delta);
        }
    }

    /*
     * We've just written code with data writes: make sure the
     * instruction cache can't hold stale copies. (The 68030's data
     * cache is write-through, so memory itself is up to date.)
     */
    flush_icache();

    *entry = eh.e_entry + delta;
    res = OK;

done:
    free_relocs(&relocs);
    (void)total;
    (void)num_loaded;

    return res;
}

int load_elf(int fd, uint32_t *entry) {
    return load_elf_at(fd, entry, LOAD_DEFAULT, LOADED_PROGRAM_OWNER);
}
