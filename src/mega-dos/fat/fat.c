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

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <machine.h>
#include <errno.h>
#include <string.h>
#include <extras.h>

#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>


#include "micromon.h"
#include "ds1307.h"



// sector = first sector of the partition (512 bytes)
fat_type_t fat_probe(const uint8_t *sector) {
    uint16_t bytes_per_sec = le16(&sector[11]);
    uint8_t  sec_per_clus  = sector[13];
    uint16_t reserved      = le16(&sector[14]);
    uint8_t  num_fats      = sector[16];
    uint16_t root_entries  = le16(&sector[17]);
    uint16_t tot16         = le16(&sector[19]);
    uint8_t  media         = sector[21];
    uint16_t fatsz16       = le16(&sector[22]);
    uint32_t tot32         = le32(&sector[32]);
    uint32_t fatsz32       = le32(&sector[36]);

    // Is this a FAT boot sector at all?
    if ((sector[510] != 0x55) || (sector[511] != 0xaa)) {
        return FS_NOT_FAT;
    }

    if ((sector[0] != 0xeb) && (sector[0] != 0xe9)) {
        return FS_NOT_FAT;
    }

    if ((bytes_per_sec != 512) && (bytes_per_sec != 1024) &&
        (bytes_per_sec != 2048) && (bytes_per_sec != 4096)) {
        return FS_NOT_FAT;
    }

    if ((sec_per_clus == 0) || (sec_per_clus & (sec_per_clus - 1))) {
        return FS_NOT_FAT;                      // not a power of 2
    }

    if ((reserved == 0) || (num_fats == 0) || (num_fats > 2)) {
        return FS_NOT_FAT;
    }

    if ((media != 0xf0) && (media < 0xf8)) {
        return FS_NOT_FAT;
    }

    // Count the data clusters - this alone decides the type
    uint32_t root_dir_secs = ((uint32_t)root_entries * 32 + bytes_per_sec - 1) / bytes_per_sec;
    uint32_t fat_size      = (fatsz16 != 0) ? fatsz16 : fatsz32;
    uint32_t total_secs    = (tot16 != 0) ? tot16 : tot32;
    uint32_t meta_secs     = reserved + num_fats * fat_size + root_dir_secs;

    if ((fat_size == 0) || (total_secs <= meta_secs)) {
        return FS_NOT_FAT;
    }

    uint32_t clusters = (total_secs - meta_secs) / sec_per_clus;

    if (clusters < 4085) {
        return FS_FAT12;
    }

    if (clusters < 65525) {
        return FS_FAT16;
    }

    // FAT32 must have no fixed root directory and no 16-bit FAT size
    if ((root_entries != 0) || (fatsz16 != 0)) {
        return FS_NOT_FAT;
    }

    return FS_FAT32;
}


/*
 * FAT12, FAT16 and FAT32, with long file names (VFAT): reading, writing,
 * creating, deleting and directories, as for ext2.
 *
 * Everything goes through the mount's block buffer, which holds one 2K
 * device block: up to four FAT sectors. Changes are written straight
 * back (write-through), FAT changes to every copy of the FAT.
 *
 * File data is handed to the VFS in 2K chunks, as ext2 does with its
 * blocks. A chunk is made of sectors, which can be in more than one
 * cluster when clusters are smaller than 2K.
 */

#define FS(mp)      (&(mp)->private.data.fat_fs_inf)
#define FF(file)    (&(file)->private.data.fat_file_inf)

#define CHUNK       BLOCK_DEVICE_BLOCK_SIZE

#define ATTR_RO     0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_VOLUME 0x08
#define ATTR_DIR    0x10
#define ATTR_ARCH   0x20
#define ATTR_LFN    0x0f

#define ENT_SIZE    32
#define DELETED     0xe5

#define LFN_CHARS   13
#define MAX_NAME    255

// Where each long name entry keeps its 13 characters (UCS-2, little-endian)
static const uint8_t lfn_offsets[LFN_CHARS] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };


static void put_le16(uint8_t *p, uint16_t val) {
    p[0] = (uint8_t)val;
    p[1] = (uint8_t)(val >> 8);
}

static void put_le32(uint8_t *p, uint32_t val) {
    put_le16(p, (uint16_t)val);
    put_le16(&p[2], (uint16_t)(val >> 16));
}

/* ============================== Sectors ============================== */

// A sector, read into the mount's block buffer if it isn't there already
static uint8_t *sector_ptr(vmp_t *mp, uint32_t sec) {
    fat_fs_t *fs = FS(mp);
    uint32_t per_block = CHUNK / fs->bytes_per_sec;
    uint32_t block = sec / per_block;

    if ((mp->block_in_buffer_valid != YES) || (mp->block_num_in_buffer != block)) {
        if (bd_read(mp->dev_driver, block, mp->block_buffer) != OK) {
            mp->block_in_buffer_valid = NO;
            errno = EIO;
            return NULL;
        }

        mp->block_num_in_buffer = block;
        mp->block_in_buffer_valid = YES;
    }

    return &mp->block_buffer[(sec % per_block) * fs->bytes_per_sec];
}

// Write back the block buffer after changing a sector in it
static int sector_written(vmp_t *mp) {
    if (bd_write(mp->dev_driver, mp->block_num_in_buffer, mp->block_buffer) != OK) {
        errno = EIO;
        return NOT_OK;
    }

    return OK;
}

// A byte of a region (a FAT), by its offset from the region's first sector
static uint8_t *region_byte(vmp_t *mp, uint32_t start, uint32_t off) {
    fat_fs_t *fs = FS(mp);
    uint8_t *p = sector_ptr(mp, start + (off / fs->bytes_per_sec));

    return (p == NULL)?NULL:&p[off % fs->bytes_per_sec];
}

static uint32_t cluster_sector(fat_fs_t *fs, uint32_t cluster) {
    return fs->data_start + ((cluster - 2) * fs->secs_per_clus);
}


/* =============================== The FAT ============================== */

static uint32_t eoc_value(fat_fs_t *fs) {
    return (fs->ft == FS_FAT12)?0xfff:(fs->ft == FS_FAT16)?0xffff:0x0fffffff;
}

// Is it the end of a chain (or anything that can't be a next cluster)?
static bool_t chain_ends(fat_fs_t *fs, uint32_t v) {
    return ((v < 2) || (v > fs->num_clusters + 1))?YES:NO;
}

static int get_fat(vmp_t *mp, uint32_t n, uint32_t *val) {
    fat_fs_t *fs = FS(mp);
    uint8_t *p;

    switch (fs->ft) {
    case FS_FAT12: {
        uint32_t off = n + (n / 2);
        uint32_t v;

        if ((p = region_byte(mp, fs->fat_start, off)) == NULL) {
            return NOT_OK;
        }
        v = *p;

        if ((p = region_byte(mp, fs->fat_start, off + 1)) == NULL) {
            return NOT_OK;
        }
        v |= (uint32_t)*p << 8;

        *val = (n & 1)?(v >> 4):(v & 0xfff);
        return OK;
    }

    case FS_FAT16:
        if ((p = region_byte(mp, fs->fat_start, n * 2)) == NULL) {
            return NOT_OK;
        }
        *val = le16(p);
        return OK;

    default:
        if ((p = region_byte(mp, fs->fat_start, n * 4)) == NULL) {
            return NOT_OK;
        }
        *val = le32(p) & 0x0fffffff;
        return OK;
    }
}

static int put_byte(vmp_t *mp, uint32_t start, uint32_t off, uint8_t mask, uint8_t bits) {
    uint8_t *p = region_byte(mp, start, off);

    if (p == NULL) {
        return NOT_OK;
    }

    *p = (*p & ~mask) | (bits & mask);
    return sector_written(mp);
}

// Set entry n in every copy of the FAT
static int set_fat(vmp_t *mp, uint32_t n, uint32_t val) {
    fat_fs_t *fs = FS(mp);

    for (int copy=0; copy<fs->num_fats; copy++) {
        uint32_t start = fs->fat_start + (copy * fs->fat_secs);
        int res;

        switch (fs->ft) {
        case FS_FAT12: {
            uint32_t off = n + (n / 2);

            if (n & 1) {
                res = put_byte(mp, start, off, 0xf0, (uint8_t)(val << 4));
                if (res == OK) {
                    res = put_byte(mp, start, off + 1, 0xff, (uint8_t)(val >> 4));
                }
            }
            else {
                res = put_byte(mp, start, off, 0xff, (uint8_t)val);
                if (res == OK) {
                    res = put_byte(mp, start, off + 1, 0x0f, (uint8_t)(val >> 8));
                }
            }
            break;
        }

        case FS_FAT16:
            res = put_byte(mp, start, n * 2, 0xff, (uint8_t)val);
            if (res == OK) {
                res = put_byte(mp, start, (n * 2) + 1, 0xff, (uint8_t)(val >> 8));
            }
            break;

        default: {
            // The top 4 bits of a FAT32 entry are reserved: keep them
            uint8_t *p = region_byte(mp, start, n * 4);

            if (p == NULL) {
                return NOT_OK;
            }

            put_le32(p, (le32(p) & 0xf0000000) | (val & 0x0fffffff));
            res = sector_written(mp);
            break;
        }
        }

        if (res != OK) {
            return NOT_OK;
        }
    }

    return OK;
}

static int count_free(vmp_t *mp) {
    fat_fs_t *fs = FS(mp);
    uint32_t n = 0;

    for (uint32_t c=2; c<fs->num_clusters+2; c++) {
        uint32_t v;

        if (get_fat(mp, c, &v) != OK) {
            return NOT_OK;
        }

        if (v == 0) {
            n++;
        }
    }

    fs->free_clusters = n;
    return OK;
}

/*
 * Take a free cluster, ending a chain; link it after prev, unless that's
 * 0. zero clears it (for a directory).
 */
static int alloc_cluster(vmp_t *mp, uint32_t prev, bool_t zero, uint32_t *out) {
    fat_fs_t *fs = FS(mp);
    uint32_t c = fs->next_free;

    if (fs->free_clusters == 0) {
        errno = ENOSPC;
        return NOT_OK;
    }

    for (uint32_t tried=0; tried<fs->num_clusters; tried++, c++) {
        uint32_t v;

        if ((c < 2) || (c > fs->num_clusters + 1)) {
            c = 2;
        }

        if (get_fat(mp, c, &v) != OK) {
            return NOT_OK;
        }

        if (v != 0) {
            continue;
        }

        if (set_fat(mp, c, eoc_value(fs)) != OK) {
            return NOT_OK;
        }

        if ((prev != 0) && (set_fat(mp, prev, c) != OK)) {
            return NOT_OK;
        }

        if (fs->free_clusters != FAT_UNKNOWN) {
            fs->free_clusters--;
        }

        fs->next_free = c + 1;
        fs->fsinfo_dirty = YES;

        if (zero == YES) {
            for (uint32_t i=0; i<fs->secs_per_clus; i++) {
                uint8_t *p = sector_ptr(mp, cluster_sector(fs, c) + i);

                if (p == NULL) {
                    return NOT_OK;
                }

                memset(p, 0, fs->bytes_per_sec);
                if (sector_written(mp) != OK) {
                    return NOT_OK;
                }
            }
        }

        *out = c;
        return OK;
    }

    fs->free_clusters = 0;
    errno = ENOSPC;
    return NOT_OK;
}

static int free_chain(vmp_t *mp, uint32_t c) {
    fat_fs_t *fs = FS(mp);

    while (chain_ends(fs, c) == NO) {
        uint32_t next;

        if ((get_fat(mp, c, &next) != OK) || (set_fat(mp, c, 0) != OK)) {
            return NOT_OK;
        }

        if (fs->free_clusters != FAT_UNKNOWN) {
            fs->free_clusters++;
        }

        if (c < fs->next_free) {
            fs->next_free = c;
        }

        fs->fsinfo_dirty = YES;
        c = next;
    }

    return OK;
}

// FAT32: keep the FSInfo sector's free count and hint up to date
static int fat_sync(vmp_t *mp) {
    fat_fs_t *fs = FS(mp);
    uint8_t *p;

    if ((fs->fsinfo_dirty != YES) || (fs->fsinfo_sec == 0) || (fs->writable != YES)) {
        return OK;
    }

    fs->fsinfo_dirty = NO;

    p = sector_ptr(mp, fs->fsinfo_sec);
    if (p == NULL) {
        return NOT_OK;
    }

    if ((le32(&p[0]) != 0x41615252) || (le32(&p[484]) != 0x61417272)) {
        return OK;                      // not a valid FSInfo sector: leave it
    }

    put_le32(&p[488], fs->free_clusters);
    put_le32(&p[492], fs->next_free);

    return sector_written(mp);
}


/* ================================ Time ================================ */

// Now, as a FAT date and time; 1 Jan 1980 without a clock
static void fat_now(uint16_t *date, uint16_t *time) {
    ds1307_time_t t;

    if ((rtc_present == YES) && (ds1307_read_time(&t) >= 0) &&
        (t.month >= 1) && (t.month <= 12) && (t.date >= 1) && (t.date <= 31) &&
        (t.hours <= 23) && (t.minutes <= 59) && (t.seconds <= 59)) {
        *date = (uint16_t)(((t.year + 20) << 9) | (t.month << 5) | t.date);
        *time = (uint16_t)((t.hours << 11) | (t.minutes << 5) | (t.seconds / 2));
        return;
    }

    *date = (1 << 5) | 1;
    *time = 0;
}

// A FAT date and time as seconds since 1970
static time_t fat_to_unix(uint16_t date, uint16_t time) {
    int32_t y = 1980 + (date >> 9);
    uint32_t m = (date >> 5) & 0x0f;
    uint32_t d = date & 0x1f;
    int32_t era;
    uint32_t yoe, doy, doe;

    if ((m < 1) || (m > 12) || (d < 1)) {
        return 0;
    }

    y -= (m <= 2)?1:0;
    era = y / 400;
    yoe = (uint32_t)(y - era * 400);
    doy = (153 * (m + ((m > 2)?-3:9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return (time_t)((era * 146097 + (int32_t)doe - 719468) * 86400 +
                    ((time >> 11) * 3600) + (((time >> 5) & 0x3f) * 60) + ((time & 0x1f) * 2));
}


/* ================================ Names =============================== */

static char upper(char c) {
    return ((c >= 'a') && (c <= 'z'))?(char)(c - 'a' + 'A'):c;
}

static bool_t same_name(const char *a, const char *b) {
    while ((*a != EOS) && (upper(*a) == upper(*b))) {
        a++;
        b++;
    }

    return (*a == *b)?YES:NO;
}

// Can it be in a long name?
static bool_t long_char_ok(unsigned char c) {
    return ((c >= ' ') && (c != 0x7f) && (strchr("\\/:*?\"<>|", c) == NULL))?YES:NO;
}

// Can it be in a short (8.3) name, once in upper case?
static bool_t short_char_ok(unsigned char c) {
    return (((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c >= 0x80) ||
            ((c != EOS) && (strchr("!#$%&'()-@^_`{}~", c) != NULL)))?YES:NO;
}

// The 11-byte short name as text: "README.TXT", or "readme.txt" if marked so
static void short_to_name(const uint8_t *e, char *out) {
    int n = 0;
    int len;

    for (len=8; (len > 0) && (e[len - 1] == ' '); len--) {
    }

    for (int i=0; i<len; i++) {
        char c = (char)(((i == 0) && (e[0] == 0x05))?DELETED:e[i]);

        out[n++] = ((e[12] & 0x08) && (c >= 'A') && (c <= 'Z'))?(char)(c - 'A' + 'a'):c;
    }

    for (len=3; (len > 0) && (e[8 + len - 1] == ' '); len--) {
    }

    if (len > 0) {
        out[n++] = '.';
        for (int i=0; i<len; i++) {
            char c = (char)e[8 + i];

            out[n++] = ((e[12] & 0x10) && (c >= 'A') && (c <= 'Z'))?(char)(c - 'A' + 'a'):c;
        }
    }

    out[n] = EOS;
}

static uint8_t lfn_checksum(const uint8_t *sn) {
    uint8_t sum = 0;

    for (int i=0; i<11; i++) {
        sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + sn[i]);
    }

    return sum;
}

/*
 * Does the name fit 8.3 as it is, so needs no long name? Each part must
 * be all one case; lower case is kept with the NT flags in *case_flags.
 */
static bool_t fits_8_3(const char *name, uint8_t *sn, uint8_t *case_flags) {
    const char *dot = strchr(name, '.');
    size_t base = (dot == NULL)?strlen(name):(size_t)(dot - name);
    size_t ext = (dot == NULL)?0:strlen(dot + 1);
    int lower[2] = { 0, 0 }, upper_seen[2] = { 0, 0 };

    if ((base == 0) || (base > 8) || (ext > 3) || ((dot != NULL) && ((ext == 0) || (strchr(dot + 1, '.') != NULL)))) {
        return NO;
    }

    memset(sn, ' ', 11);

    for (size_t i=0; name[i] != EOS; i++) {
        int part = ((dot != NULL) && (&name[i] > dot))?1:0;
        unsigned char c = (unsigned char)name[i];

        if (&name[i] == dot) {
            continue;
        }

        if ((c >= 'a') && (c <= 'z')) {
            lower[part] = 1;
        }
        else if ((c >= 'A') && (c <= 'Z')) {
            upper_seen[part] = 1;
        }

        c = (unsigned char)upper((char)c);
        if (short_char_ok(c) == NO) {
            return NO;
        }

        if (part == 0) {
            sn[i] = c;
        }
        else {
            sn[8 + (&name[i] - dot - 1)] = c;
        }
    }

    if ((lower[0] && upper_seen[0]) || (lower[1] && upper_seen[1])) {
        return NO;                      // mixed case needs a long name
    }

    if (sn[0] == DELETED) {
        sn[0] = 0x05;
    }

    *case_flags = (uint8_t)((lower[0]?0x08:0) | (lower[1]?0x10:0));
    return YES;
}

/*
 * The start of a short name for a long one: upper case, characters that
 * can't be in a short name made '_', spaces and leading dots dropped, up
 * to 8 + 3 characters from before and after the last dot.
 */
static void short_basis(const char *name, uint8_t *sn) {
    const char *last_dot = strrchr(name, '.');
    int n = 0;

    memset(sn, ' ', 11);

    while (*name == '.') {
        name++;
    }

    if (last_dot < name) {
        last_dot = NULL;                // the only dots were leading ones
    }

    for (const char *p=name; (*p != EOS) && (p != last_dot) && (n < 8); p++) {
        unsigned char c = (unsigned char)upper(*p);

        if ((c == ' ') || (c == '.')) {
            continue;
        }

        sn[n++] = (short_char_ok(c) == YES)?c:'_';
    }

    if (n == 0) {
        sn[n++] = '_';
    }

    n = 0;
    if (last_dot != NULL) {
        for (const char *p=last_dot + 1; (*p != EOS) && (n < 3); p++) {
            unsigned char c = (unsigned char)upper(*p);

            if (c == ' ') {
                continue;
            }

            sn[8 + n++] = (short_char_ok(c) == YES)?c:'_';
        }
    }

    if (sn[0] == DELETED) {
        sn[0] = 0x05;
    }
}


/* ============================= Directories ============================ */

/*
 * A place in a directory: a directory is the FAT12/16 root (first cluster
 * 0) or a chain of clusters (the FAT32 root is a chain).
 */
typedef struct {
    bool_t fixed;           // the FAT12/16 root
    uint32_t cluster;
    uint32_t sec;           // the sector, and the entry's offset in it
    uint32_t sec_in;        // which sector of the cluster (or root)
    uint16_t off;
    bool_t at_end;
} dir_pos_t;

static uint32_t root_first(fat_fs_t *fs) {
    return (fs->ft == FS_FAT32)?fs->root_cluster:0;
}

static void dir_start(vmp_t *mp, uint32_t first, dir_pos_t *pos) {
    fat_fs_t *fs = FS(mp);

    memset(pos, 0, sizeof(*pos));

    if ((first == 0) && (fs->ft == FS_FAT32)) {
        first = fs->root_cluster;       // ".." to the root says 0
    }

    if (first == 0) {
        pos->fixed = YES;
        pos->sec = fs->root_start;
        pos->at_end = (fs->root_secs == 0)?YES:NO;
    }
    else {
        pos->cluster = first;
        pos->sec = cluster_sector(fs, first);
        pos->at_end = chain_ends(fs, first);
    }
}

// The entry at pos (in the block buffer: use it before any other access)
static uint8_t *dir_entry(vmp_t *mp, dir_pos_t *pos) {
    uint8_t *p;

    if (pos->at_end == YES) {
        return NULL;
    }

    p = sector_ptr(mp, pos->sec);
    return (p == NULL)?NULL:&p[pos->off];
}

static int dir_advance(vmp_t *mp, dir_pos_t *pos) {
    fat_fs_t *fs = FS(mp);

    pos->off += ENT_SIZE;
    if (pos->off < fs->bytes_per_sec) {
        return OK;
    }

    pos->off = 0;
    pos->sec++;
    pos->sec_in++;

    if (pos->fixed == YES) {
        if (pos->sec_in >= fs->root_secs) {
            pos->at_end = YES;
        }
        return OK;
    }

    if (pos->sec_in >= fs->secs_per_clus) {
        uint32_t next;

        if (get_fat(mp, pos->cluster, &next) != OK) {
            return NOT_OK;
        }

        if (chain_ends(fs, next) == YES) {
            pos->at_end = YES;
            return OK;
        }

        pos->cluster = next;
        pos->sec = cluster_sector(fs, next);
        pos->sec_in = 0;
    }

    return OK;
}

// A number for a directory entry, unique while it exists (st_ino)
static uint32_t entry_key(vmp_t *mp, uint32_t sec, uint16_t off) {
    return (sec * (FS(mp)->bytes_per_sec / ENT_SIZE)) + (off / ENT_SIZE) + 2;
}

static uint32_t entry_cluster(fat_fs_t *fs, const uint8_t *e) {
    uint32_t c = le16(&e[26]);

    if (fs->ft == FS_FAT32) {
        c |= (uint32_t)le16(&e[20]) << 16;
    }

    return c;
}

static void set_entry_cluster(uint8_t *e, uint32_t c) {
    put_le16(&e[26], (uint16_t)c);
    put_le16(&e[20], (uint16_t)(c >> 16));
}

// Putting together a long name from its entries, which come last part first
typedef struct {
    uint8_t seq;            // the part expected next (0: none)
    uint8_t sum;
    uint16_t len;
    char name[MAX_NAME + 1];
} lfn_state_t;

static void lfn_take(lfn_state_t *l, const uint8_t *e) {
    uint8_t ord = e[0] & 0x3f;

    if (e[0] & 0x40) {
        // The last part, which comes first
        l->seq = ord;
        l->sum = e[13];
        l->len = (uint16_t)(ord * LFN_CHARS);
        if (l->len > MAX_NAME) {
            l->seq = 0;
            return;
        }
        memset(l->name, 0, sizeof(l->name));
    }
    else if ((l->seq == 0) || (ord != l->seq) || (e[13] != l->sum)) {
        l->seq = 0;
        return;
    }

    if ((ord == 0) || ((ord - 1) * LFN_CHARS >= MAX_NAME)) {
        l->seq = 0;
        return;
    }

    for (int i=0; i<LFN_CHARS; i++) {
        uint16_t ch = le16(&e[lfn_offsets[i]]);
        int at = ((ord - 1) * LFN_CHARS) + i;

        if ((ch == 0) || (ch == 0xffff) || (at >= MAX_NAME)) {
            break;
        }

        // Anything beyond Latin-1 can't be shown here
        l->name[at] = (char)((ch < 0x100)?ch:'?');
    }

    l->seq = ord - 1;       // 0 when the part with ord 1 has been taken
    if (l->seq == 0) {
        l->seq = 0xff;      // complete: waiting for its short entry
    }
}

// The name of the short entry e: the long name before it, if it belongs to it
static void entry_name(lfn_state_t *l, const uint8_t *e, char *out) {
    if ((l->seq == 0xff) && (l->sum == lfn_checksum(e)) && (l->name[0] != EOS)) {
        strcpy(out, l->name);
    }
    else {
        short_to_name(e, out);
    }

    l->seq = 0;
}

/*
 * What a search of a directory found: the entry, where it is, and where
 * its long name entries (if any) start, so all of them can be deleted.
 */
typedef struct {
    uint8_t ent[ENT_SIZE];
    char name[MAX_NAME + 1];
    uint32_t sec;
    uint16_t off;
    dir_pos_t run;
    int run_len;
} found_t;

typedef bool_t (*dir_visitor_t)(found_t *f, void *arg);

// Visit each entry (not long name parts or the volume label) in a directory
static int dir_scan(vmp_t *mp, uint32_t first, dir_visitor_t visit, void *arg, found_t *f) {
    dir_pos_t pos, run;
    lfn_state_t lfn;
    int run_len = 0;

    lfn.seq = 0;
    dir_start(mp, first, &pos);

    while (pos.at_end == NO) {
        uint8_t *e = dir_entry(mp, &pos);

        if (e == NULL) {
            return (errno == EIO)?NOT_OK:OK;
        }

        if (e[0] == 0) {
            break;                      // no more entries
        }

        if (e[0] == DELETED) {
            lfn.seq = 0;
        }
        else if ((e[11] & 0x3f) == ATTR_LFN) {
            if (e[0] & 0x40) {
                run = pos;
                run_len = 0;
            }
            lfn_take(&lfn, e);
            run_len++;
        }
        else if ((e[11] & (ATTR_VOLUME | ATTR_DIR)) == ATTR_VOLUME) {
            lfn.seq = 0;                // the volume label
        }
        else {
            bool_t has_lfn = ((lfn.seq == 0xff) && (lfn.sum == lfn_checksum(e)))?YES:NO;

            memcpy(f->ent, e, ENT_SIZE);
            entry_name(&lfn, e, f->name);
            f->sec = pos.sec;
            f->off = pos.off;
            f->run = (has_lfn == YES)?run:pos;
            f->run_len = (has_lfn == YES)?(run_len + 1):1;

            if (visit(f, arg) == YES) {
                return YES;
            }
        }

        if (dir_advance(mp, &pos) != OK) {
            return NOT_OK;
        }
    }

    return OK;
}

static bool_t match_visitor(found_t *f, void *arg) {
    return same_name(f->name, (const char *)arg);
}

// Find name in a directory: YES (and *f), NO, or NOT_OK
static int dir_find(vmp_t *mp, uint32_t first, const char *name, found_t *f) {
    return dir_scan(mp, first, match_visitor, (void *)name, f);
}

static bool_t short_name_visitor(found_t *f, void *arg) {
    return (memcmp(f->ent, arg, 11) == 0)?YES:NO;
}

/*
 * Find n free entries in a row in a directory, adding a cluster to it if
 * need be (the FAT12/16 root can't grow). *at is the first of them.
 */
static int dir_find_free(vmp_t *mp, uint32_t first, int n, dir_pos_t *at) {
    fat_fs_t *fs = FS(mp);

    for (int attempt=0; attempt<2; attempt++) {
        dir_pos_t pos, start;
        int run = 0;
        uint32_t last_cluster = 0;

        dir_start(mp, first, &pos);

        while (pos.at_end == NO) {
            uint8_t *e = dir_entry(mp, &pos);

            if (e == NULL) {
                return NOT_OK;
            }

            if ((e[0] == 0) || (e[0] == DELETED)) {
                if (run == 0) {
                    start = pos;
                }

                if (++run == n) {
                    *at = start;
                    return OK;
                }
            }
            else {
                run = 0;
            }

            last_cluster = pos.cluster;
            if (dir_advance(mp, &pos) != OK) {
                return NOT_OK;
            }
        }

        // Out of room: a directory in clusters gets another (zeroed) one
        if ((pos.fixed == YES) || (attempt == 1)) {
            errno = ENOSPC;
            return NOT_OK;
        }

        if (fs->writable != YES) {
            errno = EROFS;
            return NOT_OK;
        }

        {
            uint32_t c;

            if (alloc_cluster(mp, last_cluster, YES, &c) != OK) {
                return NOT_OK;
            }
        }
    }

    errno = ENOSPC;
    return NOT_OK;
}

/*
 * Make a directory entry for name in the directory starting at cluster
 * parent: long name entries if it needs them, then the entry itself.
 * *sec and *off say where that is.
 */
static int dir_add(vmp_t *mp, uint32_t parent, const char *name, uint8_t attr, uint32_t cluster,
                   uint32_t *sec, uint16_t *off) {
    fat_fs_t *fs = FS(mp);
    uint8_t sn[11], case_flags = 0;
    size_t len = strlen(name);
    int lfn_ents = 0;
    dir_pos_t pos;
    uint16_t date, time;
    found_t f;

    if ((len == 0) || (len > MAX_NAME)) {
        errno = (len == 0)?ENOENT:ENAMETOOLONG;
        return NOT_OK;
    }

    for (size_t i=0; i<len; i++) {
        if (long_char_ok((unsigned char)name[i]) == NO) {
            errno = EINVAL;
            return NOT_OK;
        }
    }

    if (fits_8_3(name, sn, &case_flags) == NO) {
        // A long name, and a short one made up for it: BASIS~N.EXT
        uint8_t basis[11];

        short_basis(name, basis);
        lfn_ents = (int)((len + LFN_CHARS - 1) / LFN_CHARS);
        case_flags = 0;

        for (uint32_t n=1; ; n++) {
            char tail[12];
            int tail_len = snprintf(tail, sizeof(tail), "~%u", (unsigned)n);
            int keep = 8 - tail_len;
            int base_len;

            if (n > 999999) {
                errno = EEXIST;
                return NOT_OK;
            }

            memcpy(sn, basis, 11);
            for (base_len=0; (base_len < 8) && (basis[base_len] != ' '); base_len++) {
            }

            if (keep > base_len) {
                keep = base_len;
            }

            memset(sn, ' ', 8);
            memcpy(sn, basis, keep);
            memcpy(&sn[keep], tail, tail_len);

            int res = dir_scan(mp, parent, short_name_visitor, sn, &f);
            if (res == NOT_OK) {
                return NOT_OK;
            }

            if (res == OK) {
                break;                  // nobody has that one
            }
        }
    }
    else {
        // It fits 8.3, but might be there as a long name's short name
        int res = dir_scan(mp, parent, short_name_visitor, sn, &f);

        if (res == NOT_OK) {
            return NOT_OK;
        }

        if (res == YES) {
            errno = EEXIST;
            return NOT_OK;
        }
    }

    if (dir_find_free(mp, parent, lfn_ents + 1, &pos) != OK) {
        return NOT_OK;
    }

    // The long name, last part first
    for (int part=lfn_ents; part>=1; part--) {
        uint8_t *e = dir_entry(mp, &pos);

        if (e == NULL) {
            return NOT_OK;
        }

        memset(e, 0, ENT_SIZE);
        e[0] = (uint8_t)(part | ((part == lfn_ents)?0x40:0));
        e[11] = ATTR_LFN;
        e[13] = lfn_checksum(sn);

        for (int i=0; i<LFN_CHARS; i++) {
            size_t at = ((size_t)(part - 1) * LFN_CHARS) + i;
            uint16_t ch = (at < len)?(uint8_t)name[at]:(at == len)?0x0000:0xffff;

            put_le16(&e[lfn_offsets[i]], ch);
        }

        if ((sector_written(mp) != OK) || (dir_advance(mp, &pos) != OK)) {
            return NOT_OK;
        }
    }

    {
        uint8_t *e = dir_entry(mp, &pos);

        if (e == NULL) {
            return NOT_OK;
        }

        fat_now(&date, &time);

        memset(e, 0, ENT_SIZE);
        memcpy(e, sn, 11);
        e[11] = attr;
        e[12] = case_flags;
        put_le16(&e[14], time);
        put_le16(&e[16], date);
        put_le16(&e[18], date);
        put_le16(&e[22], time);
        put_le16(&e[24], date);
        set_entry_cluster(e, cluster);

        *sec = pos.sec;
        *off = pos.off;

        if (sector_written(mp) != OK) {
            return NOT_OK;
        }
    }

    (void)fs;
    return OK;
}

// Mark an entry, and its long name, deleted
static int dir_remove(vmp_t *mp, found_t *f) {
    dir_pos_t pos = f->run;

    for (int i=0; i<f->run_len; i++) {
        uint8_t *e = dir_entry(mp, &pos);

        if (e == NULL) {
            return NOT_OK;
        }

        e[0] = DELETED;
        if ((sector_written(mp) != OK) || (dir_advance(mp, &pos) != OK)) {
            return NOT_OK;
        }
    }

    return OK;
}

// How many bytes a directory's clusters (or the fixed root) hold
static uint32_t dir_size(vmp_t *mp, uint32_t first) {
    fat_fs_t *fs = FS(mp);
    uint32_t n = 0;

    if ((first == 0) && (fs->ft != FS_FAT32)) {
        return fs->root_secs * fs->bytes_per_sec;
    }

    if (first == 0) {
        first = fs->root_cluster;
    }

    while ((chain_ends(fs, first) == NO) && (n < fs->num_clusters)) {
        n++;
        if (get_fat(mp, first, &first) != OK) {
            break;
        }
    }

    return n * fs->cluster_size;
}

/*
 * Walk a path (relative to the mount's root) to its last part: *parent is
 * the directory it's in, and *leaf its name. found is YES (with *f) if it
 * exists. NOT_OK if a directory on the way is missing.
 */
static int walk(vmp_t *mp, const char *name, uint32_t *parent, const char **leaf, found_t *f, bool_t *found) {
    fat_fs_t *fs = FS(mp);
    static char path[PATH_MAX];
    char *parts[PATH_MAX / 2];
    int n;

    if (strlen(name) >= sizeof(path)) {
        errno = ENAMETOOLONG;
        return NOT_OK;
    }

    strcpy(path, name);
    n = split_str(path, '/', parts, PATH_MAX / 2);
    *parent = root_first(fs);

    for (int i=0; i<n; i++) {
        int res = dir_find(mp, *parent, parts[i], f);

        if (res == NOT_OK) {
            return NOT_OK;
        }

        if (i == n - 1) {
            *leaf = parts[i];
            *found = (res == YES)?YES:NO;
            return OK;
        }

        if (res != YES) {
            errno = ENOENT;
            return NOT_OK;
        }

        if ((f->ent[11] & ATTR_DIR) == 0) {
            errno = ENOTDIR;
            return NOT_OK;
        }

        *parent = entry_cluster(fs, f->ent);
        if (*parent == 0) {
            *parent = root_first(fs);
        }
    }

    errno = ENOENT;
    return NOT_OK;
}

// Is the entry open, or the current directory?
static bool_t in_use(vmp_t *mp, uint32_t key) {
    int pos = 0;
    vfile_t *file;

    while ((file = vfs_next_open_file(&pos)) != NULL) {
        if ((file->mp == mp) && (file->fs == mp->fs_driver) && (FF(file)->key == key)) {
            return YES;
        }
    }

    return NO;
}

static int check_writable(vmp_t *mp) {
    if (FS(mp)->writable != YES) {
        errno = EROFS;
        return NOT_OK;
    }

    return OK;
}


/* ================================ Files =============================== */

static mode_t entry_mode(const uint8_t *e) {
    mode_t mode = (e[11] & ATTR_DIR)?(S_IFDIR | 0755):(S_IFREG | 0644);

    if (e[11] & ATTR_RO) {
        mode &= ~0222;
    }

    return mode;
}

/*
 * The sector holding sector fsi of a file (counting from 0). With create,
 * clusters are added to reach it. *sec is 0 past the end.
 */
static int file_sector(vfile_t *file, uint32_t fsi, bool_t create, uint32_t *sec) {
    vmp_t *mp = file->mp;
    fat_fs_t *fs = FS(mp);
    fat_file_t *ff = FF(file);
    uint32_t ci, c, i;

    *sec = 0;

    if ((ff->first_cluster == 0) && (ff->is_root == YES)) {
        // The FAT12/16 root directory
        if (fsi < fs->root_secs) {
            *sec = fs->root_start + fsi;
        }
        return OK;
    }

    ci = fsi / fs->secs_per_clus;

    if (ff->first_cluster == 0) {
        if (create == NO) {
            return OK;
        }

        if (alloc_cluster(mp, 0, NO, &ff->first_cluster) != OK) {
            return NOT_OK;
        }

        ff->ent_dirty = YES;
        ff->last_cluster = 0;
    }

    // Carry on from the last cluster found, if it's not past this one
    if ((ff->last_cluster != 0) && (ff->last_ci <= ci)) {
        c = ff->last_cluster;
        i = ff->last_ci;
    }
    else {
        c = ff->first_cluster;
        i = 0;
    }

    while (i < ci) {
        uint32_t next;

        if (get_fat(mp, c, &next) != OK) {
            return NOT_OK;
        }

        if (chain_ends(fs, next) == YES) {
            if (create == NO) {
                return OK;
            }

            if (alloc_cluster(mp, c, NO, &next) != OK) {
                return NOT_OK;
            }
        }

        c = next;
        i++;
    }

    ff->last_ci = ci;
    ff->last_cluster = c;
    *sec = cluster_sector(fs, c) + (fsi % fs->secs_per_clus);

    return OK;
}

// Read 2K chunk n of a file into buf (zeros where there's nothing)
static int read_chunk(vfile_t *file, uint32_t n, char *buf) {
    fat_fs_t *fs = FS(file->mp);
    uint32_t per_chunk = CHUNK / fs->bytes_per_sec;

    for (uint32_t i=0; i<per_chunk; i++) {
        uint32_t sec;
        uint8_t *p;

        if (file_sector(file, (n * per_chunk) + i, NO, &sec) != OK) {
            errno = EIO;
            return NOT_OK;
        }

        if (sec == 0) {
            memset(&buf[i * fs->bytes_per_sec], 0, (per_chunk - i) * fs->bytes_per_sec);
            break;
        }

        if ((p = sector_ptr(file->mp, sec)) == NULL) {
            return NOT_OK;
        }

        memcpy(&buf[i * fs->bytes_per_sec], p, fs->bytes_per_sec);
    }

    return OK;
}

// Write the file's size, first cluster and time into its directory entry
static int flush_entry(vfile_t *file) {
    fat_file_t *ff = FF(file);
    uint8_t *p;
    uint16_t date, time;

    if ((ff->ent_dirty != YES) || (ff->is_root == YES)) {
        return OK;
    }

    p = sector_ptr(file->mp, ff->ent_sec);
    if (p == NULL) {
        return NOT_OK;
    }

    p += ff->ent_off;
    fat_now(&date, &time);

    set_entry_cluster(p, ff->first_cluster);
    if ((p[11] & ATTR_DIR) == 0) {
        put_le32(&p[28], file->size);
    }
    put_le16(&p[22], time);
    put_le16(&p[24], date);
    put_le16(&p[18], date);
    p[11] |= ATTR_ARCH;

    ff->ent_dirty = NO;

    return sector_written(file->mp);
}

/*
 * Open a file or directory on a FAT filesystem.
 *
 * name is relative to the root of the mount and already normalised by
 * the VFS layer: no leading slash, no "." or ".." components, no
 * repeated slashes. "" means the root directory of the mount.
 */
static int fat_open(vfile_t *file, const char *name, int flags, vfile_t *cwd) {
    vmp_t *mp = file->mp;
    fat_fs_t *fs;
    fat_file_t *ff = FF(file);
    bool_t writing = (flags & (O_WRONLY | O_TRUNC | O_APPEND))?YES:NO;
    uint32_t parent;
    const char *leaf;
    bool_t found;
    found_t f;

    (void)cwd;

    if (mp == NULL) {
        errno = EBADF;
        return NOT_OK;
    }

    fs = FS(mp);
    memset(ff, 0, sizeof(*ff));

    if ((writing == YES) && (fs->writable != YES)) {
        errno = EROFS;
        return NOT_OK;
    }

    if (name[0] == EOS) {
        // The root directory
        if (writing == YES) {
            errno = EISDIR;
            return NOT_OK;
        }

        ff->is_root = YES;
        ff->first_cluster = root_first(fs);
        ff->key = FAT_ROOT_KEY;
        file->size = dir_size(mp, 0);
        file->mode = S_IFDIR | 0755;
        file->file_type = VFS_FT_DIR;
        return OK;
    }

    if (walk(mp, name, &parent, &leaf, &f, &found) != OK) {
        return NOT_OK;
    }

    if (found == NO) {
        if ((flags & O_CREAT) == 0) {
            errno = ENOENT;
            return NOT_OK;
        }

        if (fs->writable != YES) {
            errno = EROFS;
            return NOT_OK;
        }

        if (dir_add(mp, parent, leaf, ((file->mode & 0222) == 0)?(ATTR_RO | ATTR_ARCH):ATTR_ARCH, 0,
                    &f.sec, &f.off) != OK) {
            return NOT_OK;
        }

        fat_sync(mp);

        // Read it back, as though it had been found
        {
            uint8_t *p = sector_ptr(mp, f.sec);

            if (p == NULL) {
                return NOT_OK;
            }
            memcpy(f.ent, &p[f.off], ENT_SIZE);
        }
    }
    else if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
        errno = EEXIST;
        return NOT_OK;
    }

    ff->first_cluster = entry_cluster(fs, f.ent);
    ff->ent_sec = f.sec;
    ff->ent_off = f.off;
    ff->key = entry_key(mp, f.sec, f.off);
    file->mode = entry_mode(f.ent);

    if (f.ent[11] & ATTR_DIR) {
        file->file_type = VFS_FT_DIR;
        file->size = dir_size(mp, ff->first_cluster);

        if (ff->first_cluster == 0) {
            ff->first_cluster = root_first(fs);         // a ".." to the root
            ff->is_root = (fs->ft != FS_FAT32)?YES:NO;
        }
    }
    else {
        file->file_type = VFS_FT_REG;
        file->size = le32(&f.ent[28]);
    }

    if ((flags & O_DIRECTORY) && (file->file_type != VFS_FT_DIR)) {
        errno = ENOTDIR;
        return NOT_OK;
    }

    if (writing == YES) {
        if (file->file_type == VFS_FT_DIR) {
            errno = EISDIR;
            return NOT_OK;
        }

        if (f.ent[11] & ATTR_RO) {
            errno = EACCES;
            return NOT_OK;
        }
    }

    // O_TRUNC empties it
    if ((flags & O_TRUNC) && (flags & O_WRONLY) && (file->file_type == VFS_FT_REG) &&
        ((file->size > 0) || (ff->first_cluster != 0))) {
        if (free_chain(mp, ff->first_cluster) != OK) {
            return NOT_OK;
        }

        ff->first_cluster = 0;
        file->size = 0;
        ff->ent_dirty = YES;

        if ((flush_entry(file) != OK) || (fat_sync(mp) != OK)) {
            return NOT_OK;
        }
    }

    return OK;
}

/*
 * Read from the next chunk on: as many whole chunks as fit in count and
 * follow each other on the disk, but at least one. Returns how many bytes
 * that was.
 */
static int fat_read(vfile_t *file, char *buff, size_t count) {
    fat_fs_t *fs = FS(file->mp);
    fat_file_t *ff = FF(file);
    uint32_t per_chunk = CHUNK / fs->bytes_per_sec;
    uint32_t num_chunks = count / CHUNK;

    if (count < CHUNK) {
        errno = EINVAL;
        return NOT_OK;
    }

    if ((num_chunks > 1) && (bd_reads_sectors(file->mp->dev_driver) == YES)) {
        uint32_t fsi = ff->next_chunk * per_chunk;
        uint32_t want = num_chunks * per_chunk;
        uint32_t first, sec, n;

        if (file_sector(file, fsi, NO, &first) != OK) {
            errno = EIO;
            return NOT_OK;
        }

        // How many sectors are together? Only the start of each cluster can be elsewhere
        n = (first == 0)?0:fs->secs_per_clus - (fsi % fs->secs_per_clus);
        while ((n > 0) && (n < want)) {
            if (file_sector(file, fsi + n, NO, &sec) != OK) {
                errno = EIO;
                return NOT_OK;
            }
            if (sec != first + n) {
                break;
            }
            n += fs->secs_per_clus;
        }
        if (n > want) {
            n = want;
        }

        num_chunks = n / per_chunk;
        if (num_chunks > 1) {
            uint32_t per_sec = fs->bytes_per_sec / CF_SECTOR_SIZE;

            if (bd_read_sectors(file->mp->dev_driver, first * per_sec,
                                num_chunks * per_chunk * per_sec, (uint8_t *)buff) != OK) {
                errno = EIO;
                return NOT_OK;
            }

            ff->next_chunk += num_chunks;
            return num_chunks * CHUNK;
        }
    }

    if (read_chunk(file, ff->next_chunk, buff) != OK) {
        return NOT_OK;
    }

    ff->next_chunk++;
    return CHUNK;
}

static int fat_write(vfile_t *file, const char *buff, size_t count) {
    vmp_t *mp = file->mp;
    fat_fs_t *fs = FS(mp);
    fat_file_t *ff = FF(file);
    size_t done = 0;

    if (fs->writable != YES) {
        errno = EROFS;
        return NOT_OK;
    }

    while (done < count) {
        uint32_t pos = (uint32_t)file->position;
        uint32_t n = pos / CHUNK;
        uint32_t off = pos % CHUNK;
        uint32_t piece = CHUNK - off;
        bool_t have;
        uint32_t first_sec, last_sec;
        int failed = NO;

        if (piece > count - done) {
            piece = count - done;
        }

        // Does the buffer already hold this chunk?
        have = ((file->count > 0) && ((uint32_t)(file->position - file->index) == n * CHUNK))?YES:NO;

        if (have == NO) {
            if (piece == CHUNK) {
                memset(file->buffer, 0, CHUNK);
            }
            else if (read_chunk(file, n, file->buffer) != OK) {
                break;
            }
        }

        memcpy(&file->buffer[off], &buff[done], piece);

        // Write the sectors that changed, adding clusters as needed
        first_sec = off / fs->bytes_per_sec;
        last_sec = (off + piece - 1) / fs->bytes_per_sec;

        for (uint32_t s=first_sec; s<=last_sec; s++) {
            uint32_t sec;
            uint8_t *p;

            if ((file_sector(file, (n * (CHUNK / fs->bytes_per_sec)) + s, YES, &sec) != OK) || (sec == 0) ||
                ((p = sector_ptr(mp, sec)) == NULL)) {
                failed = YES;
                break;
            }

            memcpy(p, &file->buffer[s * fs->bytes_per_sec], fs->bytes_per_sec);
            if (sector_written(mp) != OK) {
                failed = YES;
                break;
            }
        }

        if (failed == YES) {
            break;
        }

        file->index = off + piece;
        file->count = CHUNK;
        file->position = pos + piece;
        ff->next_chunk = n + 1;

        if ((uint32_t)file->position > file->size) {
            file->size = file->position;
        }

        done += piece;
    }

    if (done > 0) {
        ff->ent_dirty = YES;
        file->ateof = NO;
    }

    // Keep the directory entry up to date, as ext2 does its inode
    if ((flush_entry(file) != OK) || (fat_sync(mp) != OK)) {
        return NOT_OK;
    }

    return (done > 0)?(int)done:NOT_OK;
}

static int fat_close(vfile_t *file) {
    int res = OK;

    if (flush_entry(file) != OK) {
        res = NOT_OK;
    }

    if (fat_sync(file->mp) != OK) {
        res = NOT_OK;
    }

    return res;
}

static int fat_seek(vfile_t *file, off_t offset, int whence) {
    fat_file_t *ff = FF(file);
    off_t where;

    switch (whence) {
    case SEEK_SET:
        where = offset;
        break;

    case SEEK_CUR:
        where = file->position + offset;
        break;

    case SEEK_END:
        where = (off_t)file->size + offset;
        break;

    default:
        errno = EINVAL;
        return NOT_OK;
    }

    if (where < 0) {
        errno = EINVAL;
        return NOT_OK;
    }

    // As for ext2: no further than the end
    if (where > (off_t)file->size) {
        where = file->size;
    }

    if (where != file->position) {
        off_t start = file->position - file->index;

        if ((file->count > 0) && (where >= start) && (where < start + file->count)) {
            file->index += where - file->position;
            file->position = where;
        }
        else {
            uint32_t n = (uint32_t)where / CHUNK;

            if (read_chunk(file, n, file->buffer) != OK) {
                file->index = file->count = 0;
                return NOT_OK;
            }

            file->index = where % CHUNK;
            file->count = CHUNK;
            file->position = where;
            ff->next_chunk = n + 1;
        }
    }

    // A directory's long name state starts again
    ff->lfn_seq = 0;

    return file->position;
}

/*
 * Read up to max_ents directory entries from an open directory into out[].
 *
 * Directory chunks are read into the vfile's own buffer, using the same
 * index/count/position bookkeeping as bios_read(), so seeking
 * (rewinddir/seekdir) works the same way. A long name being put together
 * is kept in the vfile between chunks.
 *
 * Returns the number of entries stored (0 at end of directory), or
 * NOT_OK with errno set.
 */
static int fat_getdents(vfile_t *dir, struct dirent *out, int max_ents) {
    fat_file_t *ff = FF(dir);
    fat_fs_t *fs = FS(dir->mp);
    lfn_state_t lfn;
    int n = 0;

    lfn.seq = ff->lfn_seq;
    lfn.sum = ff->lfn_sum;
    lfn.len = ff->lfn_len;
    memcpy(lfn.name, ff->lfn, sizeof(lfn.name));

    while (n < max_ents) {
        uint8_t *e;
        uint32_t at = (uint32_t)dir->position;

        if (dir->position >= (off_t)dir->size) {
            break;
        }

        if (dir->index >= dir->count) {
            if (fat_read(dir, dir->buffer, CHUNK) == NOT_OK) {
                return NOT_OK;
            }

            dir->index = 0;
            dir->count = CHUNK;
        }

        e = (uint8_t *)&dir->buffer[dir->index];

        if (e[0] == 0) {
            dir->position = dir->size;      // no more entries
            break;
        }

        dir->index += ENT_SIZE;
        dir->position += ENT_SIZE;

        if (e[0] == DELETED) {
            lfn.seq = 0;
        }
        else if ((e[11] & 0x3f) == ATTR_LFN) {
            lfn_take(&lfn, e);
        }
        else if ((e[11] & (ATTR_VOLUME | ATTR_DIR)) == ATTR_VOLUME) {
            lfn.seq = 0;
        }
        else {
            uint32_t sec;

            entry_name(&lfn, e, out->d_name);

            if ((file_sector(dir, at / fs->bytes_per_sec, NO, &sec) != OK) || (sec == 0)) {
                return NOT_OK;
            }

            out->d_ino = entry_key(dir->mp, sec, (uint16_t)(at % fs->bytes_per_sec));
            out->d_off = dir->position;
            out->d_reclen = sizeof(struct dirent);
            out->d_type = (e[11] & ATTR_DIR)?DT_DIR:DT_REG;

            out++;
            n++;
        }
    }

    ff->lfn_seq = lfn.seq;
    ff->lfn_sum = lfn.sum;
    ff->lfn_len = lfn.len;
    memcpy(ff->lfn, lfn.name, sizeof(ff->lfn));

    return n;
}

// The details the VFS can't work out for itself
static int fat_stat(vfile_t *file, struct stat *st) {
    fat_file_t *ff = FF(file);
    uint8_t *e;

    st->st_ino = ff->key;
    st->st_nlink = (file->file_type == VFS_FT_DIR)?2:1;

    if (ff->is_root == YES) {
        return OK;
    }

    e = sector_ptr(file->mp, ff->ent_sec);
    if (e == NULL) {
        return OK;
    }

    e += ff->ent_off;
    st->st_mtime = fat_to_unix(le16(&e[24]), le16(&e[22]));
    st->st_ctime = st->st_mtime;
    st->st_atime = fat_to_unix(le16(&e[18]), 0);

    return OK;
}


/* ===================== Deleting, directories, chmod =================== */

static int fat_unlink(vmp_t *mp, const char *name) {
    uint32_t parent;
    const char *leaf;
    bool_t found;
    found_t f;

    if (check_writable(mp) != OK) {
        return NOT_OK;
    }

    if (name[0] == EOS) {
        errno = EISDIR;
        return NOT_OK;
    }

    if (walk(mp, name, &parent, &leaf, &f, &found) != OK) {
        return NOT_OK;
    }

    if (found == NO) {
        errno = ENOENT;
        return NOT_OK;
    }

    if (f.ent[11] & ATTR_DIR) {
        errno = EISDIR;
        return NOT_OK;
    }

    if (in_use(mp, entry_key(mp, f.sec, f.off)) == YES) {
        errno = EBUSY;
        return NOT_OK;
    }

    // The entry goes first: if that's all that happens, fsck finds lost clusters
    if ((dir_remove(mp, &f) != OK) || (free_chain(mp, entry_cluster(FS(mp), f.ent)) != OK)) {
        return NOT_OK;
    }

    return fat_sync(mp);
}

static bool_t not_empty_visitor(found_t *f, void *arg) {
    (void)arg;
    return ((strcmp(f->name, ".") != 0) && (strcmp(f->name, "..") != 0))?YES:NO;
}

static int fat_rmdir(vmp_t *mp, const char *name) {
    uint32_t parent, cluster;
    const char *leaf;
    bool_t found;
    found_t f, g;
    int res;

    if (check_writable(mp) != OK) {
        return NOT_OK;
    }

    if (name[0] == EOS) {
        errno = EBUSY;                  // the root directory
        return NOT_OK;
    }

    if (walk(mp, name, &parent, &leaf, &f, &found) != OK) {
        return NOT_OK;
    }

    if (found == NO) {
        errno = ENOENT;
        return NOT_OK;
    }

    if ((f.ent[11] & ATTR_DIR) == 0) {
        errno = ENOTDIR;
        return NOT_OK;
    }

    if (in_use(mp, entry_key(mp, f.sec, f.off)) == YES) {
        errno = EBUSY;
        return NOT_OK;
    }

    cluster = entry_cluster(FS(mp), f.ent);
    if (cluster != 0) {
        res = dir_scan(mp, cluster, not_empty_visitor, NULL, &g);
        if (res == NOT_OK) {
            return NOT_OK;
        }

        if (res == YES) {
            errno = ENOTEMPTY;
            return NOT_OK;
        }
    }

    if ((dir_remove(mp, &f) != OK) || (free_chain(mp, cluster) != OK)) {
        return NOT_OK;
    }

    return fat_sync(mp);
}

static int fat_mkdir(vmp_t *mp, const char *name, mode_t mode) {
    fat_fs_t *fs = FS(mp);
    uint32_t parent, cluster, sec;
    uint16_t off, date, time;
    const char *leaf;
    bool_t found;
    found_t f;
    uint8_t *p;

    if (check_writable(mp) != OK) {
        return NOT_OK;
    }

    if (name[0] == EOS) {
        errno = EEXIST;
        return NOT_OK;
    }

    if (walk(mp, name, &parent, &leaf, &f, &found) != OK) {
        return NOT_OK;
    }

    if (found == YES) {
        errno = EEXIST;
        return NOT_OK;
    }

    if (alloc_cluster(mp, 0, YES, &cluster) != OK) {
        return NOT_OK;
    }

    // "." and ".." (0 for the root, even on FAT32)
    fat_now(&date, &time);
    p = sector_ptr(mp, cluster_sector(fs, cluster));
    if (p == NULL) {
        free_chain(mp, cluster);
        return NOT_OK;
    }

    for (int i=0; i<2; i++) {
        uint8_t *e = &p[i * ENT_SIZE];

        memset(e, ' ', 11);
        e[0] = '.';
        if (i == 1) {
            e[1] = '.';
        }
        e[11] = ATTR_DIR;
        put_le16(&e[14], time);
        put_le16(&e[16], date);
        put_le16(&e[18], date);
        put_le16(&e[22], time);
        put_le16(&e[24], date);
        set_entry_cluster(e, (i == 0)?cluster:((parent == root_first(fs))?0:parent));
    }

    if ((sector_written(mp) != OK) ||
        (dir_add(mp, parent, leaf, ((mode & 0222) == 0)?(ATTR_DIR | ATTR_RO):ATTR_DIR, cluster, &sec, &off) != OK)) {
        int err = errno;

        free_chain(mp, cluster);
        fat_sync(mp);
        errno = err;
        return NOT_OK;
    }

    return fat_sync(mp);
}

// FAT only has "read-only": set when no one may write
static int fat_chmod(vmp_t *mp, const char *name, mode_t mode) {
    uint32_t parent, key;
    const char *leaf;
    bool_t found;
    found_t f;
    uint8_t *p;
    int pos = 0;
    vfile_t *file;

    if (check_writable(mp) != OK) {
        return NOT_OK;
    }

    if (name[0] == EOS) {
        errno = EPERM;                  // the root directory has no entry
        return NOT_OK;
    }

    if (walk(mp, name, &parent, &leaf, &f, &found) != OK) {
        return NOT_OK;
    }

    if (found == NO) {
        errno = ENOENT;
        return NOT_OK;
    }

    p = sector_ptr(mp, f.sec);
    if (p == NULL) {
        return NOT_OK;
    }

    p += f.off;
    if ((mode & 0222) == 0) {
        p[11] |= ATTR_RO;
    }
    else {
        p[11] &= ~ATTR_RO;
    }

    if (sector_written(mp) != OK) {
        return NOT_OK;
    }

    // Open copies show the new mode too
    key = entry_key(mp, f.sec, f.off);
    while ((file = vfs_next_open_file(&pos)) != NULL) {
        if ((file->mp == mp) && (file->fs == mp->fs_driver) && (FF(file)->key == key)) {
            file->mode = entry_mode(p);
        }
    }

    return OK;
}

/*
 * Is cluster dir (a directory) the directory 'ancestor', or inside it?
 * Follows ".." up to the root.
 */
static int is_inside(vmp_t *mp, uint32_t dir, uint32_t ancestor) {
    fat_fs_t *fs = FS(mp);

    for (uint32_t n=0; n<fs->num_clusters; n++) {
        uint8_t *p;

        if ((dir == 0) || (dir == root_first(fs))) {
            return NO;
        }

        if (dir == ancestor) {
            return YES;
        }

        p = sector_ptr(mp, cluster_sector(fs, dir));
        if (p == NULL) {
            return NOT_OK;
        }

        p += ENT_SIZE;
        if ((p[0] != '.') || (p[1] != '.')) {
            return NO;              // no ".." to follow
        }

        dir = entry_cluster(fs, p);
    }

    return NO;
}

/*
 * Rename 'from' to 'to'. Whatever is at 'to' is replaced, if it's the
 * same kind of thing (and an empty directory, for a directory). A change
 * of case alone ("readme.txt" to "ReadMe.txt") is a rename too.
 */
static int fat_rename(vmp_t *mp, const char *from, const char *to) {
    fat_fs_t *fs = FS(mp);
    uint32_t from_parent, to_parent, cluster, sec, old_key, new_key;
    uint16_t off;
    const char *leaf;
    bool_t found, same, is_dir;
    uint8_t saved[ENT_SIZE];
    uint8_t first_bytes[(MAX_NAME / LFN_CHARS) + 2];
    found_t f, t;
    uint8_t *p;
    int pos = 0;
    vfile_t *file;

    if (check_writable(mp) != OK) {
        return NOT_OK;
    }

    if (walk(mp, from, &from_parent, &leaf, &f, &found) != OK) {
        return NOT_OK;
    }

    if (found == NO) {
        errno = ENOENT;
        return NOT_OK;
    }

    // (walk() keeps the leaf in a static buffer: this one is used from now on)
    if (walk(mp, to, &to_parent, &leaf, &t, &found) != OK) {
        return NOT_OK;
    }

    memcpy(saved, f.ent, ENT_SIZE);
    is_dir = (saved[11] & ATTR_DIR)?YES:NO;
    cluster = entry_cluster(fs, saved);
    same = ((found == YES) && (t.sec == f.sec) && (t.off == f.off))?YES:NO;

    if ((same == YES) && (strcmp(f.name, leaf) == 0)) {
        return OK;                  // nothing to do
    }

    // A directory can't go inside itself
    if ((is_dir == YES) && (cluster != 0)) {
        int inside = is_inside(mp, to_parent, cluster);

        if (inside == NOT_OK) {
            return NOT_OK;
        }

        if (inside == YES) {
            errno = EINVAL;
            return NOT_OK;
        }
    }

    // Something else already called 'to'?
    if ((found == YES) && (same == NO)) {
        bool_t old_dir = (t.ent[11] & ATTR_DIR)?YES:NO;
        uint32_t old_cluster = entry_cluster(fs, t.ent);

        if ((is_dir == YES) && (old_dir == NO)) {
            errno = ENOTDIR;
            return NOT_OK;
        }

        if ((is_dir == NO) && (old_dir == YES)) {
            errno = EISDIR;
            return NOT_OK;
        }

        if (in_use(mp, entry_key(mp, t.sec, t.off)) == YES) {
            errno = EBUSY;
            return NOT_OK;
        }

        if ((old_dir == YES) && (old_cluster != 0)) {
            found_t g;
            int res = dir_scan(mp, old_cluster, not_empty_visitor, NULL, &g);

            if (res == NOT_OK) {
                return NOT_OK;
            }

            if (res == YES) {
                errno = ENOTEMPTY;
                return NOT_OK;
            }
        }

        if ((dir_remove(mp, &t) != OK) || (free_chain(mp, old_cluster) != OK)) {
            fat_sync(mp);
            return NOT_OK;
        }
    }

    /*
     * Usually the new entry is made before the old one goes. A change of
     * case alone has to free the old name first (its short name may be
     * the one the new name wants), and puts it back if that fails.
     */
    if (same == YES) {
        dir_pos_t run = f.run;

        for (int i=0; i<f.run_len; i++) {
            if ((p = dir_entry(mp, &run)) == NULL) {
                return NOT_OK;
            }

            first_bytes[i] = p[0];
            if (dir_advance(mp, &run) != OK) {
                return NOT_OK;
            }
        }

        if (dir_remove(mp, &f) != OK) {
            return NOT_OK;
        }
    }

    if (dir_add(mp, to_parent, leaf, saved[11], cluster, &sec, &off) != OK) {
        int err = errno;

        if (same == YES) {
            dir_pos_t run = f.run;

            for (int i=0; i<f.run_len; i++) {
                if ((p = dir_entry(mp, &run)) != NULL) {
                    p[0] = first_bytes[i];
                    sector_written(mp);
                }
                dir_advance(mp, &run);
            }
        }

        fat_sync(mp);
        errno = err;
        return NOT_OK;
    }

    // The new entry gets the old one's size and times
    if ((p = sector_ptr(mp, sec)) == NULL) {
        return NOT_OK;
    }

    p += off;
    memcpy(&p[13], &saved[13], ENT_SIZE - 13);
    if (sector_written(mp) != OK) {
        return NOT_OK;
    }

    if ((same == NO) && (dir_remove(mp, &f) != OK)) {
        fat_sync(mp);
        return NOT_OK;
    }

    // Open copies (and the current directory) now have their entry here
    old_key = entry_key(mp, f.sec, f.off);
    new_key = entry_key(mp, sec, off);
    while ((file = vfs_next_open_file(&pos)) != NULL) {
        fat_file_t *ff = FF(file);

        if ((file->mp == mp) && (file->fs == mp->fs_driver) && (ff->key == old_key)) {
            ff->ent_sec = sec;
            ff->ent_off = off;
            ff->key = new_key;
        }
    }

    // A directory that changed parents: its ".." (0 for the root)
    if ((is_dir == YES) && (cluster != 0) && (from_parent != to_parent)) {
        if ((p = sector_ptr(mp, cluster_sector(fs, cluster))) == NULL) {
            return NOT_OK;
        }

        p += ENT_SIZE;
        if ((p[0] == '.') && (p[1] == '.')) {
            set_entry_cluster(p, (to_parent == root_first(fs))?0:to_parent);
            if (sector_written(mp) != OK) {
                return NOT_OK;
            }
        }
    }

    return fat_sync(mp);
}

// How big the filesystem is, and how much is free (for showmount)
static int fat_statfs(vmp_t *mp, struct vfs_statfs *st) {
    fat_fs_t *fs = FS(mp);

    if ((fs->free_clusters == FAT_UNKNOWN) && (count_free(mp) != OK)) {
        return NOT_OK;
    }

    // showmount wants blocks of at least 1K
    if (fs->cluster_size >= 1024) {
        st->block_size = fs->cluster_size;
        st->total_blocks = fs->num_clusters;
        st->free_blocks = fs->free_clusters;
    }
    else {
        st->block_size = 1024;
        st->total_blocks = (fs->num_clusters * fs->cluster_size) / 1024;
        st->free_blocks = (fs->free_clusters * fs->cluster_size) / 1024;
    }

    st->reserved_blocks = 0;
    st->total_inodes = 0;
    st->free_inodes = 0;
    st->read_only_reason = (fs->writable == YES)?NULL:"the device is read-only";

    return OK;
}


/* =============================== Mounting ============================= */

static vmp_t *fat_mount(vmp_t *mp) {
    fat_fs_t *fs = FS(mp);
    uint8_t *b = mp->block_buffer;
    fat_type_t ft;
    uint32_t root_entries;

    if (bd_read(mp->dev_driver, 0, mp->block_buffer) != OK) {
        return NULL;
    }

    mp->block_num_in_buffer = 0;
    mp->block_in_buffer_valid = YES;

    ft = fat_probe(mp->block_buffer);
    if (ft == FS_NOT_FAT) {
        return NULL;
    }

    memset(fs, 0, sizeof(*fs));
    fs->ft = ft;
    fs->bytes_per_sec = le16(&b[11]);
    fs->secs_per_clus = b[13];
    fs->num_fats = b[16];
    root_entries = le16(&b[17]);
    fs->total_secs = (le16(&b[19]) != 0)?le16(&b[19]):le32(&b[32]);
    fs->fat_secs = (le16(&b[22]) != 0)?le16(&b[22]):le32(&b[36]);

    // A sector bigger than a device block can't be handled
    if (fs->bytes_per_sec > CHUNK) {
        kprintf("%s: FAT sectors of %d bytes aren't supported\n", mp->dev_driver->name, fs->bytes_per_sec);
        return NULL;
    }

    fs->cluster_size = (uint32_t)fs->bytes_per_sec * fs->secs_per_clus;
    fs->fat_start = le16(&b[14]);
    fs->root_start = fs->fat_start + (fs->num_fats * fs->fat_secs);
    fs->root_secs = ((root_entries * ENT_SIZE) + fs->bytes_per_sec - 1) / fs->bytes_per_sec;
    fs->data_start = fs->root_start + fs->root_secs;
    fs->num_clusters = (fs->total_secs - fs->data_start) / fs->secs_per_clus;
    fs->free_clusters = FAT_UNKNOWN;
    fs->next_free = 2;

    if (ft == FS_FAT32) {
        fs->root_cluster = le32(&b[44]);
        fs->fsinfo_sec = le16(&b[48]);

        if ((fs->fsinfo_sec != 0) && (fs->fsinfo_sec < le16(&b[14]))) {
            uint8_t *p = sector_ptr(mp, fs->fsinfo_sec);

            if ((p != NULL) && (le32(&p[0]) == 0x41615252) && (le32(&p[484]) == 0x61417272)) {
                if (le32(&p[488]) <= fs->num_clusters) {
                    fs->free_clusters = le32(&p[488]);
                }

                if ((le32(&p[492]) >= 2) && (le32(&p[492]) <= fs->num_clusters + 1)) {
                    fs->next_free = le32(&p[492]);
                }
            }
            else {
                fs->fsinfo_sec = 0;
            }
        }
        else {
            fs->fsinfo_sec = 0;
        }
    }
    else if (count_free(mp) != OK) {
        return NULL;
    }

    fs->writable = (mp->dev_driver->write_block != NULL)?YES:NO;
    mp->read_only = (fs->writable == YES)?0:1;
    mp->mounted = YES;

    return mp;
}


static int fat_umount(vmp_t *mp) {
    return fat_sync(mp);
}

static int handles_path(const char *pathname) {
    if (pathname[0] == EOS) {
        return YES;
    }

    return NO;
}

int setup_vfs_fat_handler(vfs_fs_t *vfs) {
    if (vfs == NULL) {
        return NOT_OK;
    }

    vfs->type = VFS_TYPE_FS;
    vfs->handles_path = handles_path;
    vfs->name = "fat";

    vfs->api.fs.mount = fat_mount;
    vfs->api.fs.unmount = fat_umount;

    vfs->api.fs.open = fat_open;
    vfs->api.fs.read = fat_read;
    vfs->api.fs.write = fat_write;
    vfs->api.fs.close = fat_close;
    vfs->api.fs.seek = fat_seek;
    vfs->api.fs.getdents = fat_getdents;
    vfs->api.fs.stat = fat_stat;
    vfs->api.fs.unlink = fat_unlink;
    vfs->api.fs.rmdir = fat_rmdir;
    vfs->api.fs.mkdir = fat_mkdir;
    vfs->api.fs.chmod = fat_chmod;
    vfs->api.fs.rename = fat_rename;
    vfs->api.fs.statfs = fat_statfs;

    return OK;
}
