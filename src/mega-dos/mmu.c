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
 * The data cache, and the MMU it needs.
 *
 * The data cache mustn't hold the I/O devices' registers ($800000 to
 * $BFFFFF: the ACRTC, DUART, CF, PI/T, ...), or a status read would see an
 * old value. The glue logic doesn't drive the 68030's CIIN pin, and its
 * transparent translation registers only work in 16MB blocks, which can't
 * separate the I/O from the RAM and ROM around it. So the MMU is turned on
 * with page tables that map every address to itself (nothing moves), and
 * mark what mustn't be cached as cache-inhibited:
 *
 *   level A, A31-A24: 256 blocks of 16MB
 *     $00xxxxxx  -> level B, A23-A15: 512 pages of 32KB
 *                     $000000-$7FFFFF  RAM         cached (where fitted)
 *                     $800000-$BFFFFF  I/O         not cached
 *                     $C00000-$FFFFFF  ROM         cached
 *     $10xxxxxx  -> level B: RAM bank 1            cached where fitted
 *                  (with the CPLD's MEM_MAP 1 that block starts with bank
 *                  0 seen again, which isn't cached: a write through one
 *                  address would leave a stale copy cached at the other)
 *     the rest   one descriptor for the 16MB       not cached
 *
 * The memory the board has is mapped a page at a time, as an OS does.
 * (A first version mapped the 4MB areas, and bank 1's 16MB, with single
 * descriptors that end the table walk early: on the board, reads from
 * parts of bank 1 came back wrong with those, while NetBSD's page-at-a-
 * time tables work.) The MMU is only on while the data cache is: dcache off turns
 * both off.
 *
 * While the data cache is being tried out, what's cached can be limited
 * (dcache on ram, dcache on rom), and the MMU turned on by itself (mmu on),
 * to find which part goes wrong.
 */

#include <stddef.h>
#include <stdint.h>
#include <extras.h>

#include "micromon.h"
#include "memory.h"
#include "mmu.h"

// Translation control: on, 32KB pages (PS=15), IS=0, TIA=8, TIB=9
#define TC_ENABLE       0x80000000
#define TC_VALUE        (TC_ENABLE | (15 << 20) | (0 << 16) | (8 << 12) | (9 << 8) | (0 << 4) | 0)
#define PAGE_SHIFT      15
#define PAGES_PER_16MB  512

// Short descriptors
#define DT_PAGE         1           // a page descriptor (early termination)
#define DT_TABLE4       2           // a table of 4-byte descriptors
#define DESC_U          (1 << 3)    // used: set already, so the CPU needn't write it
#define DESC_M          (1 << 4)    // modified (page descriptors)
#define DESC_CI         (1 << 6)    // cache inhibit (page descriptors)
#define CRP_LOWER_LIMIT 0x80000000  // root pointer: L/U, the limit is a lower one

#define CACR_ED         0x0100      // data cache on
#define CACR_CD         0x0800      // empty it

#define RAM_HIGH_BLOCK  (RAM_HIGH_BASE >> 24)

static uint32_t table_a[256] __attribute__((aligned(16)));
static uint32_t table_b[PAGES_PER_16MB] __attribute__((aligned(16)));    // $00xxxxxx
static uint32_t table_b1[PAGES_PER_16MB] __attribute__((aligned(16)));   // $10xxxxxx
static uint32_t crp[2] __attribute__((aligned(8)));

static inline uint16_t mask_irqs(void) {
    uint16_t sr;

    __asm__ volatile ("move.w %%sr,%0\n\tor.w #0x0700,%%sr" : "=d" (sr) : : "memory", "cc");

    return sr;
}

static inline void restore_sr(uint16_t sr) {
    __asm__ volatile ("move.w %0,%%sr" : : "d" (sr) : "memory", "cc");
}

static uint32_t page(uint32_t addr, bool_t cached) {
    return addr | DESC_M | DESC_U | DT_PAGE | (cached ? 0 : DESC_CI);
}

static int cached_areas = CACHE_ALL;

static void build_tables(int areas) {
    const bool_t ram = (areas & CACHE_RAM) ? YES : NO;
    const bool_t rom = (areas & CACHE_ROM) ? YES : NO;
    const uint32_t bank1_from = ram_high_base - RAM_HIGH_BASE;     // (0 unless MEM_MAP 1)

    // Everything but $00xxxxxx and $10xxxxxx: one descriptor each, not cached
    for (uint32_t i = 0; i < 256; i++) {
        table_a[i] = page(i << 24, NO);
    }

    for (uint32_t i = 0; i < PAGES_PER_16MB; i++) {
        const uint32_t addr = i << PAGE_SHIFT;
        bool_t cached;

        if (addr < 0x800000) {
            cached = ((addr < ram_low_size) && ram) ? YES : NO;
        }
        else if (addr < 0xc00000) {
            cached = NO;                // I/O
        }
        else {
            cached = rom;
        }
        table_b[i] = page(addr, cached);
        table_b1[i] = page(RAM_HIGH_BASE + addr,
                           ((addr >= bank1_from) && (addr < bank1_from + ram_high_size) && ram) ? YES : NO);
    }

    table_a[0] = (uint32_t)table_b | DESC_U | DT_TABLE4;
    table_a[RAM_HIGH_BLOCK] = (uint32_t)table_b1 | DESC_U | DT_TABLE4;

    /*
     * L/U = 1: the limit field (0) is a lower limit, so any index is
     * allowed. (L/U = 0 would make it an upper limit: with 0, only table
     * A's entry 0, the bottom 16MB, is mapped, and bank 1 isn't.)
     */
    crp[0] = CRP_LOWER_LIMIT | DT_TABLE4;
    crp[1] = (uint32_t)table_a;
}

bool_t mmu_on(void) {
    return (mmu_get_tc() & TC_ENABLE) ? YES : NO;
}

bool_t dcache_on(void) {
    return (get_cacr() & CACR_ED) ? YES : NO;
}

/*
 * mmu check: read RAM and ROM a 32KB page at a time with the MMU off, and
 * then on (with its tables), and say where they differ: where the tables,
 * or the way the 68030 uses them, don't map an address to itself. The I/O
 * area isn't read (reading some registers changes them). Interrupts are
 * off while it runs.
 */
#define CHECK_PAGE      0x8000
#define CHECK_SHOW      12

static uint32_t sum_page(uint32_t base) {
    const volatile uint32_t *p = (const volatile uint32_t *)base;
    uint32_t sum = 0;

    for (uint32_t i = 0; i < CHECK_PAGE / 4; i++) {
        sum = (sum << 1 | sum >> 31) ^ p[i];
    }
    return sum;
}

static uint32_t read_long(uint32_t addr, bool_t translated) {
    uint32_t v;

    if (translated) {
        mmu_set_tc(TC_VALUE);
    }
    v = *(const volatile uint32_t *)addr;
    if (translated) {
        mmu_set_tc(0);
    }
    return v;
}

// With the MMU on: addr read twice (the second time its translation is in
// the ATC, so there's no table walk just before it)
static void read_twice(uint32_t addr, uint32_t *first, uint32_t *second) {
    mmu_set_tc(TC_VALUE);
    *first = *(const volatile uint32_t *)addr;
    *second = *(const volatile uint32_t *)addr;
    mmu_set_tc(0);
}

void mmu_check(void) {
    const struct { const char *name; uint32_t base; } areas[] = {
        {"RAM", 0x000000}, {"ROM", 0xc00000}, {"RAM bank 1", ram_high_base},
    };
    uint32_t sizes[3];
    int bad = 0;
    uint16_t sr;
    const bool_t was_on = mmu_on();
    // The page this function's own stack is in changes as it runs: skip it
    const uint32_t stack_page = (uint32_t)__builtin_frame_address(0) & ~(uint32_t)(CHECK_PAGE - 1);

    if (dcache_on()) {
        printk("dcache off first\n");
        return;
    }

    sizes[0] = ram_low_size;
    sizes[1] = 0x400000;
    sizes[2] = ram_high_size;

    build_tables(cached_areas);
    printk("CRP=$%08x $%08x, TC=$%08x\n", crp[0], crp[1], TC_VALUE);
    printk("table A at $%08x: [0]=$%08x [1]=$%08x [$10]=$%08x [$ff]=$%08x\n",
           (uint32_t)table_a, table_a[0], table_a[1], table_a[0x10], table_a[0xff]);
    printk("table B ($00) at $%08x: [0]=$%08x [$100]=$%08x [$180]=$%08x\n",
           (uint32_t)table_b, table_b[0], table_b[0x100], table_b[0x180]);
    printk("table B ($10) at $%08x: [0]=$%08x [$20]=$%08x\n",
           (uint32_t)table_b1, table_b1[0], table_b1[0x20]);

    sr = mask_irqs();
    mmu_clear_tt();
    mmu_set_crp(crp);
    mmu_set_tc(0);

    for (int a = 0; a < 3; a++) {
        for (uint32_t off = 0; off < sizes[a]; off += CHECK_PAGE) {
            const uint32_t page_base = areas[a].base + off;
            uint32_t plain, mapped;

            if (page_base == stack_page) {
                continue;
            }

            plain = sum_page(page_base);
            mmu_set_tc(TC_VALUE);
            mapped = sum_page(page_base);
            mmu_set_tc(0);

            if (plain != mapped) {
                if (bad < CHECK_SHOW) {
                    // The first longword that differs
                    uint32_t addr = page_base;
                    uint32_t v_plain = 0, v_mapped = 0;

                    for (; addr < page_base + CHECK_PAGE; addr += 4) {
                        v_plain = read_long(addr, NO);
                        v_mapped = read_long(addr, YES);
                        if (v_plain != v_mapped) {
                            break;
                        }
                    }
                    {
                        // What else it could have read: the same address again
                        // (no table walk before it), and bank 0 at the same offset
                        const uint32_t alias = addr & 0x00ffffff;
                        uint32_t again1, again2, alias_plain, alias_mapped;

                        read_twice(addr, &again1, &again2);
                        alias_plain = read_long(alias, NO);
                        alias_mapped = read_long(alias, YES);

                        uint32_t mmusr = 0, desc = 0, via_tt = 0, wrote = 0, back_mmu = 0, back_plain = 0;

                        if (bad == 0) {
                            const uint32_t pattern = 0x5aa5c33c;

                            // What the MMU makes of it
                            mmu_set_tc(TC_VALUE);
                            mmusr = mmu_ptest(addr, &desc);

                            // Read through TT1 (A31-A24 = addr's, every function
                            // code, reads and writes): the page tables not used
                            mmu_set_tt1((addr & 0xff000000) | 0x8000 | 0x0100 | 0x0007);
                            via_tt = *(const volatile uint32_t *)addr;
                            mmu_clear_tt();

                            // Write and read back with the MMU on, then put it back
                            *(volatile uint32_t *)addr = pattern;
                            back_mmu = *(const volatile uint32_t *)addr;
                            mmu_set_tc(0);
                            back_plain = *(const volatile uint32_t *)addr;
                            *(volatile uint32_t *)addr = v_plain;
                            wrote = pattern;
                        }

                        restore_sr(sr);
                        printk("%s page $%08x differs: at $%08x $%08x, with the MMU $%08x\n",
                               areas[a].name, page_base, addr, v_plain, v_mapped);
                        printk("    MMU on, read twice: $%08x $%08x; $%08x holds $%08x ($%08x with the MMU)\n",
                               again1, again2, alias, alias_plain, alias_mapped);
                        if (bad == 0) {
                            printk("    PTEST: MMUSR=$%04x, descriptor at $%08x ($%08x)\n",
                                   mmusr, desc, *(const uint32_t *)desc);
                            printk("    through TT1, MMU on: $%08x\n", via_tt);
                            printk("    wrote $%08x with the MMU on: read back $%08x with it, $%08x without\n",
                                   wrote, back_mmu, back_plain);
                        }
                        sr = mask_irqs();
                    }
                }
                bad++;
            }
        }
    }

    if (was_on) {
        mmu_set_tc(TC_VALUE);
    }
    restore_sr(sr);

    printk("%d page%s differ%s\n", bad, (bad == 1) ? "" : "s", (bad == 1) ? "s" : "");
}

int dcache_areas(void) {
    return cached_areas;
}

// The MMU on (with tables caching areas) or off, the data cache as it is
void mmu_enable(bool_t on, int areas) {
    uint16_t sr = mask_irqs();

    if (on == YES) {
        cached_areas = areas;
        build_tables(areas);        // (if it's on, the new tables take over at once)
        mmu_clear_tt();
        mmu_set_crp(crp);
        mmu_set_tc(TC_VALUE);
    }
    else if (mmu_on()) {
        mmu_set_tc(0);
    }

    restore_sr(sr);
}

// The data cache (and so the MMU) on, caching areas, or off
void dcache_enable(bool_t on, int areas) {
    uint16_t sr = mask_irqs();
    uint32_t cacr = get_cacr();

    if (on == YES) {
        mmu_enable(YES, areas);
        set_cacr(cacr | CACR_ED | CACR_CD);
    }
    else {
        set_cacr((cacr & ~CACR_ED) | CACR_CD);
        if (mmu_on()) {
            mmu_set_tc(0);
        }
    }

    restore_sr(sr);
}
