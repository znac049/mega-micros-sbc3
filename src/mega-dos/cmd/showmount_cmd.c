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
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <machine.h>

#include "micromon.h"

/*
 * A size in KiB, as K, M or G with a decimal place: "512K", "1.9M",
 * "29.7G". buf has room for 8 characters.
 */
static const char *human_size(uint32_t kib, char *buf) {
    if (kib < 1024) {
        snprintf(buf, 8, "%uK", (unsigned)kib);
    }
    else if (kib < 1024 * 1024) {
        uint32_t tenths = (kib * 10 + 512) / 1024;          // MiB, to 0.1

        snprintf(buf, 8, "%u.%uM", (unsigned)(tenths / 10), (unsigned)(tenths % 10));
    }
    else {
        uint32_t tenths = (kib / 1024 * 10 + 512) / 1024;   // GiB, to 0.1

        snprintf(buf, 8, "%u.%uG", (unsigned)(tenths / 10), (unsigned)(tenths % 10));
    }

    return buf;
}

// Blocks of block_size bytes, in KiB (block_size is a multiple of 1K)
static uint32_t blocks_to_kib(uint32_t blocks, uint32_t block_size) {
    return blocks * (block_size / 1024);
}

void handle_showmount_command(int argc, char *argv[]) {
    if (argc != 1) {
        command_failed();
        printk("usage: showmount\n");
        return;
    }

    (void)argv[1];

    printk("Path       FS Type  Driver    Mode    Size    Used    Free  Use%%\n");
    printk("------------------------------------------------------------------\n");
    for (int i=0; i<MAX_MOUNTS; i++) {
        vmp_t *mp = vfs_get_mount(i);
        struct vfs_statfs st;

        if ((mp == NULL) || (mp->mounted != YES)) {
            continue;
        }

        printk("/%-9s %-8s %-8s  %-4s", mp->name, mp->fs_driver->name, mp->dev_driver->name,
               (mp->read_only == YES)?"ro":"rw");

        memset(&st, 0, sizeof(st));
        if ((mp->fs_driver->api.fs.statfs != NULL) && (mp->fs_driver->api.fs.statfs(mp, &st) == OK) &&
            (st.block_size >= 1024)) {
            char size[8], used[8], avail[8];
            uint32_t total = blocks_to_kib(st.total_blocks, st.block_size);
            uint32_t used_kib = blocks_to_kib(st.total_blocks - st.free_blocks, st.block_size);
            uint32_t free_kib = blocks_to_kib(st.free_blocks, st.block_size);
            uint32_t percent = (total == 0)?0:(uint32_t)(((uint64_t)used_kib * 100 + total - 1) / total);

            printk(" %7s %7s %7s  %3u%%\n", human_size(total, size), human_size(used_kib, used),
                   human_size(free_kib, avail), (unsigned)percent);
        }
        else {
            printk("       -       -       -     -\n");
        }
    }

    // Say why a filesystem on a writable device is read-only
    for (int i=0; i<MAX_MOUNTS; i++) {
        vmp_t *mp = vfs_get_mount(i);
        struct vfs_statfs st;

        if ((mp == NULL) || (mp->mounted != YES) || (mp->read_only != YES) ||
            (mp->dev_driver->write_block == NULL) || (mp->fs_driver->api.fs.statfs == NULL)) {
            continue;
        }

        memset(&st, 0, sizeof(st));
        if ((mp->fs_driver->api.fs.statfs(mp, &st) == OK) && (st.read_only_reason != NULL)) {
            printk("/%s is read-only because %s\n", mp->name, st.read_only_reason);
        }
    }

    printk("\n");
}
