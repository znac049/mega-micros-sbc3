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
#include <blockdev.h>
// #include <filesystems.h>

#define MAX_fat_FS   4

// defined in filesystems.h
typedef struct vmp vmp_t;

typedef enum { FS_NOT_FAT, FS_FAT12, FS_FAT16, FS_FAT32 } fat_type_t;

/*
 * A mounted FAT filesystem. Sector numbers are relative to the start of
 * the partition, in the filesystem's own sector size.
 */
struct fat_fs {
    fat_type_t ft;
    bool_t writable;

    uint16_t bytes_per_sec;         // 512, 1024 or 2048
    uint8_t secs_per_clus;
    uint8_t num_fats;
    uint32_t cluster_size;          // bytes
    uint32_t fat_start;             // first sector of the first FAT
    uint32_t fat_secs;              // sectors in each FAT
    uint32_t root_start;            // FAT12/16: the fixed root directory
    uint32_t root_secs;
    uint32_t root_cluster;          // FAT32: the root directory's first cluster
    uint32_t data_start;            // first sector of cluster 2
    uint32_t num_clusters;          // data clusters: 2 .. num_clusters + 1
    uint32_t total_secs;

    uint32_t free_clusters;         // FAT_UNKNOWN until counted
    uint32_t next_free;             // where to start looking for a free cluster
    uint16_t fsinfo_sec;            // FAT32: the FSInfo sector, or 0
    bool_t fsinfo_dirty;
};

typedef struct fat_fs fat_fs_t;

#define FAT_UNKNOWN     0xffffffffU

/*
 * An open FAT file or directory. A directory entry is identified by where
 * it is on disk (its "key", also used as st_ino); the root directory,
 * which has no entry, has key FAT_ROOT_KEY.
 */
struct fat_file {
    uint32_t first_cluster;         // 0: no clusters yet (or the FAT12/16 root)
    bool_t is_root;
    uint32_t key;

    uint32_t ent_sec;               // the directory entry: sector, byte offset
    uint16_t ent_off;
    bool_t ent_dirty;               // size, cluster or time to be written

    uint32_t next_chunk;            // the 2K chunk read() gives next

    uint32_t last_ci;               // the last cluster looked up: index in
    uint32_t last_cluster;          // the chain, and cluster number (0: none)

    // getdents(): a long name being put together
    uint8_t lfn_seq;
    uint8_t lfn_sum;
    uint16_t lfn_len;
    char lfn[256];
};

typedef struct fat_file fat_file_t;

#define FAT_ROOT_KEY    1

/*
 * fat related code. See the doc:
 *
 * https://......
 * 
 * for the gory details of the fat filesystem
 */


