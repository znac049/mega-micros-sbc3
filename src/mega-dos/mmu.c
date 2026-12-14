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
 *     $00xxxxxx  -> level B, A23-A22: 4 blocks of 4MB
 *                     $000000-$3FFFFF  RAM         cached
 *                     $400000-$7FFFFF  RAM         cached if fitted (above 4MB)
 *                     $800000-$BFFFFF  I/O         not cached
 *                     $C00000-$FFFFFF  ROM         cached
 *     $10xxxxxx  RAM bank 1                        cached if fitted
 *     the rest                                     not cached
 *
 * Every entry is a page descriptor that ends the table walk early, so the
 * 22 entries in the MMU's cache (ATC) cover everything, and table walks
 * are rare. The MMU is only on while the data cache is: dcache off turns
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

// Translation control: on, 32KB pages (PS=15), IS=0, TIA=8, TIB=2, TIC=7
#define TC_ENABLE       0x80000000
#define TC_VALUE        (TC_ENABLE | (15 << 20) | (0 << 16) | (8 << 12) | (2 << 8) | (7 << 4) | 0)

// Short descriptors
#define DT_PAGE         1           // a page descriptor (early termination)
#define DT_TABLE4       2           // a table of 4-byte descriptors
#define DESC_U          (1 << 3)    // used: set already, so the CPU needn't write it
#define DESC_M          (1 << 4)    // modified (page descriptors)
#define DESC_CI         (1 << 6)    // cache inhibit (page descriptors)

#define CACR_ED         0x0100      // data cache on
#define CACR_CD         0x0800      // empty it

#define IO_BLOCK        2           // level B's $800000-$BFFFFF
#define RAM_HIGH_BLOCK  (RAM_HIGH_BASE >> 24)

static uint32_t table_a[256] __attribute__((aligned(16)));
static uint32_t table_b[4] __attribute__((aligned(16)));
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

    for (uint32_t i = 0; i < 256; i++) {
        bool_t cached = ((i == RAM_HIGH_BLOCK) && (ram_high_size > 0) && ram) ? YES : NO;

        table_a[i] = page(i << 24, cached);
    }

    table_b[0] = page(0x000000, ram);
    table_b[1] = page(0x400000, ((ram_low_size > FOUR_MEG) && ram) ? YES : NO);
    table_b[IO_BLOCK] = page(0x800000, NO);
    table_b[3] = page(0xc00000, rom);

    table_a[0] = (uint32_t)table_b | DESC_U | DT_TABLE4;

    crp[0] = DT_TABLE4;             // no limit
    crp[1] = (uint32_t)table_a;
}

bool_t mmu_on(void) {
    return (mmu_get_tc() & TC_ENABLE) ? YES : NO;
}

bool_t dcache_on(void) {
    return (get_cacr() & CACR_ED) ? YES : NO;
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
