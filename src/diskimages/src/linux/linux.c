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

/*
 * linux [-i <ramdisk>] [-m <base>,<size>]... [-t <machine>] [<kernel> [<argument>...]]
 *
 * Loads a Linux/m68k kernel (the ELF file, vmlinux), and optionally an
 * initial ramdisk, and starts it. It never comes back. It's a relative of
 * the netbsd and emutos commands, and works the same way: everything is
 * staged in one block of the monitor's heap, then a trampoline (boot.asm)
 * copies it into place over the monitor.
 *
 * Linux/m68k doesn't use a device tree here. It wants a list of "bootinfo"
 * records straight after the kernel, at its _end symbol, which say what
 * machine it's on, its CPU, MMU and FPU, where the RAM is, where the ramdisk
 * is, and the kernel's command line (arch/m68k/include/uapi/asm/bootinfo.h).
 * The kernel's link script makes _end the end of its last loadable segment,
 * so the program headers say where that is, and the kernel can be stripped.
 *
 * The staging block is:
 *
 *      image           <- kernel (with its BSS), then the bootinfo
 *      trampoline      <- copy of boot.asm's code
 *      arguments       <- what the trampoline is to do
 *      boot stack      <- trampoline's stack
 *      ramdisk         <- page aligned
 *
 * The kernel goes at the start of the first piece of RAM it's told about,
 * plus its link address ($1000). It's position-independent until it has
 * turned the MMU on, so that RAM needn't be at 0.
 *
 * The ramdisk has to be in that first piece of RAM too, as a kernel built
 * with CONFIG_SINGLE_MEMORY_CHUNK ignores the rest. If the block is there,
 * the ramdisk is left where it was staged. Otherwise (it's in bank 1) the
 * trampoline copies it to the top of the first piece. It never goes just
 * after the bootinfo, because the kernel builds its first page tables there.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stddef.h>
#include <fcntl.h>
#include <unistd.h>

#include <bios.h>
#include <fpu.h>

#define DEFAULT_KERNEL  "/rom0/boot/linux"

#define NUM_BANKS       2
#define MAX_CHUNKS      4               // the most RAM records Linux takes

#define BOOT_STACK      1024            // trampoline's stack

#define PAGE_SIZE       4096UL
#define ALIGN4(x)       (((x) + 3) & ~3UL)
#define PAGE_ALIGN(x)   (((x) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1))
#define PAGE_TRUNC(x)   ((x) & ~(PAGE_SIZE - 1))

// Room to leave after the bootinfo for the kernel's first page tables
#define TABLE_ROOM      (128 * 1024UL)

#define KERNEL_START    0x1000UL        // _stext, in the kernel's link script

#define MAX_PHDRS       16              // more than any kernel needs


/*
 * Bootinfo: a list of records, each a 16-bit tag, a 16-bit size (of the
 * whole record, a multiple of 4) and its data.
 */
#define BI_LAST         0x0000          // the end of the list
#define BI_MACHTYPE     0x0001
#define BI_CPUTYPE      0x0002
#define BI_FPUTYPE      0x0003
#define BI_MMUTYPE      0x0004
#define BI_MEMCHUNK     0x0005          // base and size
#define BI_RAMDISK      0x0006          // base and size
#define BI_COMMAND_LINE 0x0007          // string

/*
 * The SBC-3 has no official number: 14 is the last one Linux has given out,
 * and Mackerel's kernels use 15. This has to match the kernel's MACH_SBC3
 * (or use -t).
 */
#define MACH_SBC3       16

#define CPU_68030       (1 << 1)
#define MMU_68030       (1 << 1)
#define FPU_68881       (1 << 0)
#define FPU_68882       (1 << 1)

#define COMMAND_LINE_MAX 256            // CL_SIZE in the kernel, with the NUL

// Every record there could be, at its biggest
#define BOOTINFO_MAX    (4 * 8 + MAX_CHUNKS * 12 + 12 + 4 + COMMAND_LINE_MAX + 4)

// At the start of every Linux/m68k kernel, after a 2-byte branch
#define BOOTINFOV_MAGIC 0x4249561aUL


/*
 * Just enough ELF. The file is big-endian, like the 68030, so the headers
 * can be read straight into these structs.
 */
#define EI_NIDENT       16
#define ELFCLASS32      1
#define ELFDATA2MSB     2
#define ET_EXEC         2
#define EM_68K          4
#define PT_LOAD         1

typedef struct {
    uint8_t  e_ident[EI_NIDENT];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} elf32_ehdr_t;

typedef struct {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
} elf32_phdr_t;

typedef struct {
    uint32_t base;
    uint32_t size;                      // 0 if missing (or failed its test)
} ram_t;

// What the trampoline is to do. boot.asm loads these in this order.
typedef struct {
    uint32_t kernel_len;
    uint32_t ramdisk_len;               // 0: it's already in place
    uint32_t kernel_from;
    uint32_t kernel_to;
    uint32_t ramdisk_from;
    uint32_t ramdisk_to;
    uint32_t entry;
    uint32_t stack;
} boot_args_t;


#define CF_REG(n)       (*(volatile uint8_t *)(0xAE0000 + 2 * (n)))
#define CF_FEATURE      CF_REG(1)
#define CF_DRIVE_HEAD   CF_REG(6)
#define CF_COMMAND      CF_REG(7)
#define CF_STATUS       CF_REG(7)
#define CF_ST_BUSY      0x80
#define CF_ST_ERROR     0x01
#define CF_CMD_SET_FEATURES     0xEF
#define CF_FEATURE_16BIT        0x81    // disable 8-bit data transfers

// 68230 PI/T timer (odd addresses, from $AF0001)
#define PIT_REG(n)      (*(volatile uint8_t *)(0xAF0001 + 2 * (n)))
#define PIT_TCR         PIT_REG(0x10)   // timer control
#define PIT_TSR         PIT_REG(0x1a)   // timer status: write 1 to clear ZDS
#define TCR_IRQ_OFF     0x80            // stopped; TOUT still the (idle) IRQ line

// 68681 DUART (odd addresses, from $AD0001)
#define DUART_REG(n)    (*(volatile uint8_t *)(0xAD0001 + 2 * (n)))
#define DUART_SRA       DUART_REG(1)    // channel A status
#define DUART_IMR       DUART_REG(5)    // interrupt mask (write)
#define DUART_STOP_CTR  DUART_REG(15)   // read: stop the counter/timer
#define SR_TXEMT        0x08            // everything has been sent


// From boot.asm - treated as bytes to copy, never called in place
extern const uint8_t boot_trampoline[];
extern const uint8_t boot_trampoline_end[];

typedef void (*trampoline_t)(const boot_args_t *args);


static int cf_wait_not_busy(void) {
    for (long i = 0; i < 1000000; i++) {
        if (!(CF_STATUS & CF_ST_BUSY)) {
            return OK;
        }
    }
    return NOT_OK;
}

/*
 * Make sure of 16-bit transfers, which Linux's driver uses. An older Mega-DOS
 * uses the card in 8-bit mode, which it keeps until it's reset.
 */
static void cf_restore_16bit(void) {
    CF_DRIVE_HEAD = 0xE0;               // select the master
    if (cf_wait_not_busy() != OK) {
        printf("CF: card busy, not switching back to 16-bit mode\n");
        return;
    }
    CF_FEATURE = CF_FEATURE_16BIT;
    CF_COMMAND = CF_CMD_SET_FEATURES;
    for (int i = 0; i < 5; i++) {       // BSY can take 400 ns to appear
        (void)CF_STATUS;
    }
    if (cf_wait_not_busy() != OK || (CF_STATUS & CF_ST_ERROR)) {
        printf("CF: couldn't switch the card back to 16-bit mode (status $%02x)\n",
            CF_STATUS);
    }
}

/*
 * Interrupts off, and the devices the monitor uses quiet, so none of them
 * interrupts Linux before it has a driver for it: its timer ticks every
 * millisecond, with a vector Linux knows nothing about.
 *
 * The DUART's baud rates and channels are left alone, as the kernel's first
 * messages (from head.S) rely on them.
 */
static void quiet_devices(void) {
    __asm__ volatile ("move.w #0x2700,%%sr" ::: "memory");

    PIT_TCR = TCR_IRQ_OFF;
    PIT_TSR = 0x01;                     // clear a pending zero-detect

    DUART_IMR = 0x00;
    (void)DUART_STOP_CTR;

    for (long i = 0; i < 1000000 && !(DUART_SRA & SR_TXEMT); i++) {
        // let the last of our own output go
    }
}

/*
 * Turn the MMU and data cache off. The monitor has them on after "dcache on",
 * and its page tables are about to be overwritten. They map every address to
 * itself, so nothing moves when they go.
 */
static void mmu_off(void) {
    static const uint32_t zero = 0;
    const uint32_t cacr = 0x0808;       // both caches off and cleared

    __asm__ volatile ("movec %0,%%cacr" :: "d" (cacr) : "memory");
    __asm__ volatile ("pmove %0,%%tc" :: "m" (zero) : "memory");
    __asm__ volatile ("pmove %0,%%tt0" :: "m" (zero) : "memory");
    __asm__ volatile ("pmove %0,%%tt1" :: "m" (zero) : "memory");
}

/*
 * The instruction cache on (and empty), which Mega-DOS usually leaves off,
 * as loading the kernel is a lot quicker with it. Returns what the cache
 * control register was, for set_cacr() if we don't get to start Linux.
 */
static uint32_t icache_on(void) {
    uint32_t cacr;

    __asm__ volatile ("movec %%cacr,%0" : "=d" (cacr));
    __asm__ volatile ("movec %0,%%cacr" :: "d" (cacr | 0x0009) : "memory");

    return cacr;
}

static void set_cacr(uint32_t cacr) {
    __asm__ volatile ("movec %0,%%cacr" :: "d" (cacr | 0x0008) : "memory");
}

static int read_fully(int fd, uint8_t *dest, uint32_t num_bytes) {
    while (num_bytes > 0) {
        int got = read(fd, dest, num_bytes);

        if (got <= 0) {
            if (got == 0) {
                errno = EIO;            // file shorter than the headers say
            }

            return NOT_OK;
        }

        dest += got;
        num_bytes -= got;
    }

    return OK;
}

static int read_at(int fd, off_t offset, void *dest, uint32_t num_bytes) {
    if (lseek(fd, offset, SEEK_SET) != offset) {
        return NOT_OK;
    }

    return read_fully(fd, (uint8_t *)dest, num_bytes);
}

// Check the ELF header and read the program headers
static int read_elf_headers(int fd, elf32_ehdr_t *eh, elf32_phdr_t *ph) {
    if (read_at(fd, 0, eh, sizeof(*eh)) != OK) {
        printf("Couldn't read the ELF header (errno=%d)\n", errno);
        return NOT_OK;
    }

    if ((memcmp(eh->e_ident, "\177ELF", 4) != 0) ||
        (eh->e_ident[4] != ELFCLASS32) ||
        (eh->e_ident[5] != ELFDATA2MSB)) {
        printf("Not a 32-bit big-endian ELF file (it must be vmlinux, not vmlinux.gz)\n");
        return NOT_OK;
    }

    if ((eh->e_type != ET_EXEC) || (eh->e_machine != EM_68K)) {
        printf("Not an m68k executable (type %u, machine %u)\n", eh->e_type, eh->e_machine);
        return NOT_OK;
    }

    if ((eh->e_phnum == 0) || (eh->e_phnum > MAX_PHDRS) ||
        (eh->e_phentsize != sizeof(elf32_phdr_t))) {
        printf("Unexpected program headers (%u of %u bytes)\n", eh->e_phnum, eh->e_phentsize);
        return NOT_OK;
    }

    if (read_at(fd, eh->e_phoff, ph, eh->e_phnum * sizeof(elf32_phdr_t)) != OK) {
        printf("Couldn't read the program headers (errno=%d)\n", errno);
        return NOT_OK;
    }

    return OK;
}

// Do [a, a + a_len) and [b, b + b_len) overlap?
static int overlaps(uint32_t a, uint32_t a_len, uint32_t b, uint32_t b_len) {
    return ((a < b + b_len) && (b < a + a_len))?YES:NO;
}

// Is [start, start + len) all in this piece of RAM?
static int is_within(uint32_t start, uint32_t len, const ram_t *ram) {
    return ((start >= ram->base) && (len <= ram->size) &&
            (start - ram->base <= ram->size - len))?YES:NO;
}

// A number, with an optional K or M after it
static int parse_number(const char *s, char **end, uint32_t *value) {
    uint32_t v = strtoul(s, end, 0);

    if (*end == s) {
        return NOT_OK;
    }

    if ((**end == 'k') || (**end == 'K')) {
        v *= 1024;
        (*end)++;
    }
    else if ((**end == 'm') || (**end == 'M')) {
        v *= 1024 * 1024;
        (*end)++;
    }

    *value = v;

    return OK;
}

// <base>,<size>
static int parse_ram(const char *s, ram_t *ram) {
    char *end;

    if ((parse_number(s, &end, &ram->base) != OK) || (*end != ',')) {
        return NOT_OK;
    }

    if ((parse_number(end + 1, &end, &ram->size) != OK) || (*end != '\0')) {
        return NOT_OK;
    }

    // Linux needs whole pages, and it mustn't wrap round
    if ((ram->size == 0) || ((ram->base | ram->size) & (PAGE_SIZE - 1)) ||
        (ram->base + ram->size - 1 < ram->base)) {
        return NOT_OK;
    }

    return OK;
}

// Add a bootinfo record, and return where the next one goes
static uint8_t *add_record(uint8_t *p, uint16_t tag, const void *data, uint32_t len) {
    uint32_t size = 4 + ALIGN4(len);

    memset(p, 0, size);
    ((uint16_t *)p)[0] = tag;
    ((uint16_t *)p)[1] = (uint16_t)size;
    memcpy(p + 4, data, len);

    return p + size;
}

static uint8_t *add_long(uint8_t *p, uint16_t tag, uint32_t value) {
    return add_record(p, tag, &value, sizeof(value));
}

// Write the bootinfo, and return its size
static uint32_t make_bootinfo(uint8_t *start, uint32_t machine, const ram_t *ram, int num_ram,
                              const ram_t *ramdisk, const char *command_line) {
    uint8_t *p = start;
    int fpu = fpu_available();

    p = add_long(p, BI_MACHTYPE, machine);
    p = add_long(p, BI_CPUTYPE, CPU_68030);
    p = add_long(p, BI_MMUTYPE, MMU_68030);
    p = add_long(p, BI_FPUTYPE, (fpu == 68882) ? FPU_68882 : (fpu == 68881) ? FPU_68881 : 0);

    for (int i = 0; i < num_ram; i++) {
        p = add_record(p, BI_MEMCHUNK, &ram[i], sizeof(ram[i]));
    }

    if (ramdisk->size != 0) {
        p = add_record(p, BI_RAMDISK, ramdisk, sizeof(*ramdisk));
    }

    // A kernel built with CONFIG_BOOTPARAM ignores this, and uses its own
    if (command_line[0] != '\0') {
        p = add_record(p, BI_COMMAND_LINE, command_line, strlen(command_line) + 1);
    }

    // The last record is only a tag, but keep it a whole record
    memset(p, 0, 4);
    p += 4;

    return p - start;
}

static int usage(void) {
    printf("usage: linux [-i <ramdisk>] [-m <base>,<size>]... [-t <machine type>]\n"
           "             [<kernel ELF file> [<kernel argument>...]]\n");
    return 1;
}

static int load_and_start(int argc, char *argv[]) {
    static elf32_phdr_t ph[MAX_PHDRS];
    static char command_line[COMMAND_LINE_MAX];
    elf32_ehdr_t eh;
    boot_args_t args, *staged_args;
    ram_t ram[MAX_CHUNKS], ramdisk = { 0, 0 };
    uint32_t tramp_size = ALIGN4(boot_trampoline_end - boot_trampoline);
    uint32_t machine = MACH_SBC3;
    uint32_t lo = 0xffffffffUL, hi = 0;
    uint32_t kernel_size, image_size, image, tramp, staged_ramdisk, dest, dest_end;
    uint32_t block, want, bootinfo_size;
    const char *kernel = DEFAULT_KERNEL;
    const char *ramdisk_file = NULL;
    int num_ram = 0;
    int fd, ramdisk_fd = -1;
    int arg = 1;

    // Options, which come before the kernel
    while ((arg < argc) && (argv[arg][0] == '-')) {
        const char *option = argv[arg++];
        const char *value;

        if ((option[1] == '\0') || (option[2] != '\0') || (arg >= argc)) {
            return usage();
        }
        value = argv[arg++];

        if (option[1] == 'i') {
            ramdisk_file = value;
        }
        else if (option[1] == 'm') {
            if ((num_ram == MAX_CHUNKS) || (parse_ram(value, &ram[num_ram]) != OK)) {
                printf("Bad RAM '%s' (or too many): use <base>,<size>, in whole 4K pages\n", value);
                return 1;
            }
            num_ram++;
        }
        else if (option[1] == 't') {
            char *end;

            if ((parse_number(value, &end, &machine) != OK) || (*end != '\0')) {
                return usage();
            }
        }
        else {
            return usage();
        }
    }

    if (arg < argc) {
        kernel = argv[arg++];
    }

    // Everything else is for the kernel
    for (; arg < argc; arg++) {
        size_t used = strlen(command_line);

        if (used + strlen(argv[arg]) + 2 > sizeof(command_line)) {
            printf("The kernel's arguments are too long (the most is %d characters)\n",
                COMMAND_LINE_MAX - 1);
            return 1;
        }

        if (used != 0) {
            strcat(command_line, " ");
        }
        strcat(command_line, argv[arg]);
    }

    // What RAM did the monitor find? (Unless we've been told what to say)
    if (num_ram == 0) {
        for (int b = 0; b < NUM_BANKS; b++) {
            if (syscall(BIOS_RAM_BANK, b, (int)&ram[num_ram].base, (int)&ram[num_ram].size) != OK) {
                printf("The monitor can't report its RAM: is it out of date?\n");
                return 2;
            }

            if (ram[num_ram].size != 0) {
                num_ram++;
            }
        }

        if (num_ram == 0) {
            printf("The monitor says there's no RAM\n");
            return 2;
        }
    }

    // The kernel
    printf("Loading '%s'...\n", kernel);
    fd = open(kernel, O_RDONLY);
    if (fd < 0) {
        printf("Couldn't open '%s' (errno=%d)\n", kernel, errno);
        return 3;
    }

    if (read_elf_headers(fd, &eh, ph) != OK) {
        close(fd);
        return 3;
    }

    // Find the span of memory the loadable segments cover
    for (int i = 0; i < eh.e_phnum; i++) {
        if ((ph[i].p_type != PT_LOAD) || (ph[i].p_memsz == 0)) {
            continue;
        }

        if ((ph[i].p_filesz > ph[i].p_memsz) ||
            (ph[i].p_paddr + ph[i].p_memsz < ph[i].p_paddr)) {
            printf("Segment %d doesn't make sense\n", i);
            close(fd);
            return 3;
        }

        /*
         * The linker starts the kernel's first segment at 0, to take in the
         * file's ELF header, but the kernel itself starts a page later.
         * Leave the header out.
         */
        if ((ph[i].p_paddr == 0) && (ph[i].p_filesz > KERNEL_START)) {
            ph[i].p_paddr += KERNEL_START;
            ph[i].p_offset += KERNEL_START;
            ph[i].p_filesz -= KERNEL_START;
            ph[i].p_memsz -= KERNEL_START;
        }

        if (ph[i].p_paddr < lo) {
            lo = ph[i].p_paddr;
        }

        if (ph[i].p_paddr + ph[i].p_memsz > hi) {
            hi = ph[i].p_paddr + ph[i].p_memsz;
        }
    }

    if (hi == 0) {
        printf("No loadable segments in '%s'\n", kernel);
        close(fd);
        return 3;
    }

    if ((eh.e_entry < lo) || (eh.e_entry >= hi)) {
        printf("Entry point $%08x is outside the kernel ($%08x-$%08x)\n", eh.e_entry, lo, hi);
        close(fd);
        return 3;
    }

    kernel_size = hi - lo;

    // The bootinfo has to be exactly at the end, and needs aligning
    if ((lo | hi) & 3) {
        printf("The kernel ($%08x-$%08x) isn't aligned: is it Linux?\n", lo, hi);
        close(fd);
        return 3;
    }

    // Where it goes: at its link address, from the start of the first RAM
    dest = ram[0].base + lo;
    image_size = kernel_size + BOOTINFO_MAX;
    dest_end = dest + image_size;

    if ((dest < ram[0].base) || (is_within(dest, image_size, &ram[0]) != YES)) {
        printf("The kernel ($%08x-$%08x) doesn't fit in the RAM at $%08x (%u KB)\n",
            dest, dest_end, ram[0].base, (unsigned)(ram[0].size / 1024));
        close(fd);
        return 4;
    }

    // The ramdisk
    if (ramdisk_file != NULL) {
        off_t end;

        ramdisk_fd = open(ramdisk_file, O_RDONLY);
        if (ramdisk_fd < 0) {
            printf("Couldn't open '%s' (errno=%d)\n", ramdisk_file, errno);
            close(fd);
            return 3;
        }

        end = lseek(ramdisk_fd, 0, SEEK_END);
        if ((end <= 0) || (lseek(ramdisk_fd, 0, SEEK_SET) != 0)) {
            printf("'%s' is empty, or its size can't be found\n", ramdisk_file);
            close(ramdisk_fd);
            close(fd);
            return 3;
        }

        ramdisk.size = (uint32_t)end;
    }

    /*
     * One block for everything (see the top of this file). It isn't freed:
     * if we get as far as using it we never come back, and if we don't, the
     * monitor frees it when this program exits.
     */
    want = 4 + image_size + tramp_size + sizeof(boot_args_t) + BOOT_STACK;
    if (ramdisk.size != 0) {
        want += PAGE_SIZE + ALIGN4(ramdisk.size);
    }

    block = (uint32_t)malloc(want);
    if (block == 0) {
        printf("Not enough free memory to stage the kernel (%u bytes needed)\n", want);
        goto no_room;
    }

    image = ALIGN4(block);
    tramp = image + image_size;
    staged_args = (boot_args_t *)(tramp + tramp_size);
    args.stack = (uint32_t)staged_args + sizeof(boot_args_t) + BOOT_STACK;
    staged_ramdisk = PAGE_ALIGN(args.stack);

    /*
     * The copy goes forwards, so the staged kernel may overlap where it's
     * going as long as it starts above it. The trampoline, its arguments and
     * stack mustn't be overwritten at all.
     */
    if ((image < dest) && (overlaps(image, image_size, dest, image_size) == YES)) {
        printf("The staging area ($%08x) runs into the kernel's destination ($%08x)\n", image, dest);
        goto no_room;
    }

    if (overlaps(tramp, args.stack - tramp, dest, image_size) == YES) {
        printf("The trampoline ($%08x) is in the kernel's destination ($%08x-$%08x)\n",
            tramp, dest, dest_end);
        goto no_room;
    }

    // Where the ramdisk ends up
    args.ramdisk_len = 0;
    args.ramdisk_from = args.ramdisk_to = staged_ramdisk;

    if (ramdisk.size != 0) {
        uint32_t len = ALIGN4(ramdisk.size);

        ramdisk.base = staged_ramdisk;

        if ((is_within(staged_ramdisk, len, &ram[0]) != YES) ||
            (staged_ramdisk < dest_end + TABLE_ROOM)) {
            // Not somewhere the kernel can use it: to the top of the first RAM
            if (len > ram[0].size) {
                printf("The ramdisk is bigger than the RAM at $%08x\n", ram[0].base);
                goto no_room;
            }

            ramdisk.base = PAGE_TRUNC(ram[0].base + ram[0].size - len);

            if ((ramdisk.base < dest_end + TABLE_ROOM) ||
                (overlaps(ramdisk.base, len, block, want) == YES)) {
                printf("There isn't room for the ramdisk in the RAM at $%08x\n", ram[0].base);
                goto no_room;
            }

            args.ramdisk_len = len;
            args.ramdisk_to = ramdisk.base;
        }
    }

    // Zero everything first: that covers the BSS and any gaps between segments
    memset((void *)image, 0, image_size);

    for (int i = 0; i < eh.e_phnum; i++) {
        if ((ph[i].p_type != PT_LOAD) || (ph[i].p_filesz == 0)) {
            continue;
        }

        if (read_at(fd, ph[i].p_offset, (void *)(image + (ph[i].p_paddr - lo)), ph[i].p_filesz) != OK) {
            printf("Failed to read segment %d (errno=%d)\n", i, errno);
            goto read_failed;
        }
    }

    if (memcmp((void *)(image + 2), &(const uint32_t){ BOOTINFOV_MAGIC }, 4) != 0) {
        printf("'%s' isn't a Linux/m68k kernel\n", kernel);
        goto read_failed;
    }

    if (ramdisk.size != 0) {
        printf("Loading '%s'...\n", ramdisk_file);
        if (read_fully(ramdisk_fd, (uint8_t *)staged_ramdisk, ramdisk.size) != OK) {
            printf("Failed to read the ramdisk (errno=%d)\n", errno);
            goto read_failed;
        }
        close(ramdisk_fd);
    }

    close(fd);

    bootinfo_size = make_bootinfo((uint8_t *)(image + kernel_size), machine, ram, num_ram,
                                  &ramdisk, command_line);

    printf("Kernel:   $%08x-$%08x, entry $%08x\n", dest, dest + kernel_size, ram[0].base + eh.e_entry);
    printf("Bootinfo: $%08x, %u bytes, machine type %u\n", dest + kernel_size,
        (unsigned)bootinfo_size, (unsigned)machine);
    for (int i = 0; i < num_ram; i++) {
        printf("RAM:      $%08x, %u KB\n", ram[i].base, (unsigned)(ram[i].size / 1024));
    }
    if (ramdisk.size != 0) {
        printf("Ramdisk:  $%08x, %u bytes\n", ramdisk.base, (unsigned)ramdisk.size);
    }
    printf("Command line: %s\n", (command_line[0] != '\0') ? command_line : "(none)");

    args.kernel_len = kernel_size + bootinfo_size;
    args.kernel_from = image;
    args.kernel_to = dest;
    args.entry = ram[0].base + eh.e_entry;

    memcpy((void *)tramp, boot_trampoline, boot_trampoline_end - boot_trampoline);
    *staged_args = args;

    cf_restore_16bit();                 // no more reading files after this

    printf("Starting Linux...\n");

    // Console output is sent under interrupts, which are about to go off:
    // make sure it has all gone first
    fflush(NULL);

    quiet_devices();
    mmu_off();

    // There's no coming back from here
    ((trampoline_t)tramp)(staged_args);

    return 0;                           // not reached

no_room:
    if (ramdisk_fd >= 0) {
        close(ramdisk_fd);
    }
    close(fd);
    return 4;

read_failed:
    if (ramdisk_fd >= 0) {
        close(ramdisk_fd);
    }
    close(fd);
    return 5;
}

int main(int argc, char *argv[]) {
    uint32_t cacr = icache_on();
    int res = load_and_start(argc, argv);       // only comes back if it can't

    set_cacr(cacr);

    return res;
}
