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

#include <ctype.h>
#include <string.h>
#include <stddef.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <machine.h>
#include <errno.h>

#include "micromon.h"
#include "mmu.h"

/* Cache Control Registers (CACR) bits */
#define CA_EI       (1<<0)
#define CA_FI       (1<<1)
#define CA_CI       (1<<3)
#define CA_IBE      (1<<4)
#define CA_ED       (1<<8)
#define CA_FD       (1<<9)
#define CA_CD       (1<<11)
#define CA_DBE      (1<<12)
#define CA_WA       (1<<13)

void handle_icache_cmd(int argc, char *argv[]) {
    int target;
    uint32_t cacr = get_cacr();

    if (argc == 1) {
        printk("CACR=$%08x\n", cacr);

        return;
    }

    if (argc != 2) {
        command_failed();
        printk("usage: %s [ <on> | <off> ]\n", argv[0]);
        return;
    }

    target = parse_truth(argv[1]);
    if (target == NOT_OK) {
        command_failed();
        printk("please supply one of 'on', 'off', 'enable' or 'disable'\n");
        return;
    }

    if (target == YES) {
        /* We want to enable the cache, starting with it empty */
        cacr |= CA_EI | CA_CI;
    }
    else {
        /* we want to disable the cache */
        cacr &= ~CA_EI;     /* Disable */
        cacr |= CA_CI;      /* Clear */
    }

    set_cacr(cacr);
}

static void show_caches(uint32_t cacr) {
    const int areas = dcache_areas();

    printk("CACR=$%08x: data cache %s", cacr, dcache_on() ? "on" : "off");
    if (dcache_on()) {
        printk(" (%s)", (areas == CACHE_ALL) ? "RAM and ROM" : (areas == CACHE_RAM) ? "RAM only" : "ROM only");
    }
    printk(", MMU %s (TC=$%08x)\n", mmu_on() ? "on" : "off", mmu_get_tc());
}

/*
 * dcache [on|off]: the data cache, for RAM and ROM; never the I/O devices
 * at $800000-$BFFFFF. It needs the MMU on (mmu.c), with them marked as not
 * to be cached, so the two go on and off together.
 */
void handle_dcache_cmd(int argc, char *argv[]) {
    int target;
    uint32_t cacr = get_cacr();

    if (argc == 1) {
        show_caches(cacr);
        return;
    }

    if ((argc == 3) && (strcmp(argv[1], "on") == 0) &&
        ((strcmp(argv[2], "ram") == 0) || (strcmp(argv[2], "rom") == 0))) {
        // Only RAM, or only the ROM, cached: to find what goes wrong
        dcache_enable(YES, (argv[2][1] == 'a') ? CACHE_RAM : CACHE_ROM);
        return;
    }

    if (argc != 2) {
        command_failed();
        printk("usage: %s [ on [ram | rom] | off ]\n", argv[0]);
        return;
    }

    target = parse_truth(argv[1]);
    if (target == NOT_OK) {
        command_failed();
        printk("please supply one of 'on', 'off', 'enable' or 'disable'\n");
        return;
    }

    dcache_enable((target == YES) ? YES : NO, CACHE_ALL);
}

/*
 * mmu [on|off]: the MMU by itself, with the data cache's tables (which
 * map every address to itself), but the data cache left as it is: to
 * test the tables without the cache
 */
void handle_mmu_cmd(int argc, char *argv[]) {
    int target;

    if (argc == 1) {
        show_caches(get_cacr());
        return;
    }

    if ((argc == 2) && (strcmp(argv[1], "check") == 0)) {
        mmu_check();
        return;
    }

    target = (argc == 2) ? parse_truth(argv[1]) : NOT_OK;
    if (target == NOT_OK) {
        command_failed();
        printk("usage: %s [ on | off | check ]\n", argv[0]);
        return;
    }

    if ((target == NO) && dcache_on()) {
        command_failed();
        printk("%s: the data cache needs it: dcache off first\n", argv[0]);
        return;
    }

    mmu_enable((target == YES) ? YES : NO, CACHE_ALL);
}

