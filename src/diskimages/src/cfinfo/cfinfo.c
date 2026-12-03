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
 * cfinfo - ask each CompactFlash card on the CF board to identify itself,
 * and print what it says: who made it, its size and geometry, which
 * transfer modes and features it claims, and whether a sector can be read.
 * Some cards work on the Mega-680x0 and some don't; the summary line at the
 * end is meant for keeping a list of which are which.
 *
 *     cfinfo          both drive positions (master, then slave)
 *     cfinfo 0        just the master (1: just the slave)
 *     cfinfo -x       also dump the raw IDENTIFY data
 *
 * It talks to the card directly, the same way Mega-DOS's driver does, and
 * leaves it as it found it: 16-bit transfers, the master selected. It only
 * reads: nothing is written to the card.
 *
 * The CF board's data bus is wired so that each 16-bit word arrives byte
 * swapped: the ATA word is the bus word with its bytes swapped (which is
 * why sector data comes out in disk order a byte at a time).
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#define CF_BASE         0xAE0000
#define CF_REG8(off)    (*(volatile uint8_t *)(CF_BASE + (off)))
#define CF_DATA         (*(volatile uint16_t *)CF_BASE)
#define CF_ERROR        CF_REG8(2)
#define CF_FEATURE      CF_REG8(2)
#define CF_COUNT        CF_REG8(4)
#define CF_LBA0         CF_REG8(6)
#define CF_LBA1         CF_REG8(8)
#define CF_LBA2         CF_REG8(10)
#define CF_HEAD         CF_REG8(12)     // drive/head: LBA3 and drive select
#define CF_STATUS       CF_REG8(14)
#define CF_COMMAND      CF_REG8(14)

#define ST_ERR          0x01
#define ST_DRQ          0x08
#define ST_DWF          0x20
#define ST_RDY          0x40
#define ST_BSY          0x80

#define CMD_READ        0x20
#define CMD_IDENTIFY    0xEC

#define TIMEOUT         2000000L        // status polls

static uint16_t id[256];                // the IDENTIFY data, as ATA words
static uint8_t sector[512];

/* At least 400ns: each status read is a full bus cycle */
static void delay_400ns(void) {
    for (int i = 0; i < 5; i++) {
        (void)CF_STATUS;
    }
}

/* Wait for BSY to clear. Returns the status, or -1 on a timeout. */
static int wait_not_busy(void) {
    for (long i = 0; i < TIMEOUT; i++) {
        uint8_t st = CF_STATUS;
        if (!(st & ST_BSY)) {
            return st;
        }
    }
    return -1;
}

/* Wait for the data. Returns the status, or -1 on a timeout or an error. */
static int wait_drq(void) {
    for (long i = 0; i < TIMEOUT; i++) {
        uint8_t st = CF_STATUS;
        if (st & (ST_ERR | ST_DWF)) {
            return -1;
        }
        if ((st & (ST_BSY | ST_DRQ)) == ST_DRQ) {
            return st;
        }
    }
    return -1;
}

static void select_drive(int drive) {
    CF_HEAD = 0xE0 | (drive ? 0x10 : 0);
    delay_400ns();
}

/*
 * Issue a command that returns one sector of data and read it, as ATA
 * words (id[]) and as bytes in disk order (sector[]). Returns 0, or a
 * message saying what went wrong.
 */
static const char *data_in(int drive, uint8_t cmd, uint32_t lba) {
    int st;

    select_drive(drive);
    if (wait_not_busy() < 0) {
        return "busy (no answer)";
    }
    CF_COUNT = 1;
    CF_LBA0 = (uint8_t)lba;
    CF_LBA1 = (uint8_t)(lba >> 8);
    CF_LBA2 = (uint8_t)(lba >> 16);
    CF_HEAD = 0xE0 | (drive ? 0x10 : 0) | ((lba >> 24) & 0x0F);
    CF_COMMAND = cmd;
    delay_400ns();

    if (wait_drq() < 0) {
        st = CF_STATUS;
        static char msg[48];
        snprintf(msg, sizeof msg, "failed (status $%02x, error $%02x)",
                 st, CF_ERROR);
        return msg;
    }

    for (int i = 0; i < 256; i++) {
        uint16_t w = CF_DATA;
        sector[2 * i] = (uint8_t)(w >> 8);
        sector[2 * i + 1] = (uint8_t)w;
        id[i] = (uint16_t)((w >> 8) | (w << 8));
    }
    (void)wait_not_busy();
    return 0;
}

/* An ATA string: two characters a word, the first in the high byte */
static void ata_string(char *out, int first, int words) {
    int n = 0;

    for (int i = first; i < first + words; i++) {
        out[n++] = (char)(id[i] >> 8);
        out[n++] = (char)id[i];
    }
    out[n] = 0;
    for (int i = 0; i < n; i++) {
        if (!isprint((unsigned char)out[i])) {
            out[i] = '?';
        }
    }
    while (n > 0 && out[n - 1] == ' ') {
        out[--n] = 0;
    }
    char *p = out;
    while (*p == ' ') {
        p++;
    }
    memmove(out, p, strlen(p) + 1);
}

static uint32_t words32(int first) {
    return (uint32_t)id[first] | ((uint32_t)id[first + 1] << 16);
}

/* A word that's 0 or $FFFF means "not reported" */
static int valid(uint16_t w) {
    return w != 0 && w != 0xFFFF;
}

static const char *yes_no(int b) {
    return b ? "yes" : "no";
}

/* Size in MB, or GB with one decimal place when it's big enough */
static void print_size(uint32_t sectors) {
    uint32_t mb = sectors / 2048;

    if (mb >= 10240) {
        printf("%lu.%lu GB", (unsigned long)(mb / 1024),
               (unsigned long)((mb % 1024) * 10 / 1024));
    }
    else {
        printf("%lu MB", (unsigned long)mb);
    }
}

static const char *ata_versions(char *buf, size_t len) {
    uint16_t w = id[80];
    size_t n = 0;

    buf[0] = 0;
    if (!valid(w)) {
        return "not reported";
    }
    for (int v = 1; v <= 14; v++) {
        if (w & (1u << v)) {
            n += snprintf(buf + n, len - n, "%sATA-%d", n ? ", " : "", v);
            if (n >= len) {
                break;
            }
        }
    }
    return buf;
}

static void dump(void) {
    printf("\n  Raw IDENTIFY data (word: value):\n");
    for (int i = 0; i < 256; i += 8) {
        printf("  %3d:", i);
        for (int j = 0; j < 8; j++) {
            printf(" %04x", id[i + j]);
        }
        printf("\n");
    }
}

static int report(int drive, int raw) {
    const char *err;
    char model[41], serial[21], firmware[9], versions[80];

    printf("\n=== CF drive %d (%s) ===\n", drive, drive ? "slave" : "master");

    select_drive(drive);
    uint8_t st = CF_STATUS;
    if (st == 0xFF || st == 0x7F) {
        printf("  No card (status $%02x: nothing driving the bus)\n", st);
        return 0;
    }

    err = data_in(drive, CMD_IDENTIFY, 0);
    if (err) {
        printf("  IDENTIFY DEVICE %s: no card, or it isn't answering\n", err);
        return 0;
    }

    ata_string(model, 27, 20);
    ata_string(serial, 10, 10);
    ata_string(firmware, 23, 4);

    uint16_t w0 = id[0];
    uint16_t cap = id[49];
    uint32_t lba_sectors = words32(60);
    uint32_t chs_sectors = (uint32_t)id[1] * id[3] * id[6];
    uint32_t sectors = (cap & 0x0200) && lba_sectors ? lba_sectors
                     : words32(7) ? words32(7) : chs_sectors;

    printf("  Model:            %s\n", model);
    printf("  Serial number:    %s\n", serial);
    printf("  Firmware:         %s\n", firmware);

    printf("  Device type:      $%04x", w0);
    if (w0 == 0x848A) {
        printf(" (CompactFlash signature)");
    }
    else if (w0 & 0x8000) {
        printf(" (not an ATA device!)");
    }
    else {
        printf(" (ATA%s%s)", (w0 & 0x0080) ? ", removable" : "",
               (w0 & 0x0040) ? ", fixed" : "");
    }
    printf("\n");

    printf("  Capacity:         %lu sectors, ", (unsigned long)sectors);
    print_size(sectors);
    printf("\n");
    printf("  Default CHS:      %u/%u/%u\n", id[1], id[3], id[6]);
    if (id[53] & 0x0001) {
        printf("  Current CHS:      %u/%u/%u (%lu sectors)\n",
               id[54], id[55], id[56], (unsigned long)words32(57));
    }
    if (valid(id[7]) || valid(id[8])) {
        printf("  CF sectors/card:  %lu\n", (unsigned long)words32(7));
    }

    printf("  LBA:              %s", yes_no(cap & 0x0200));
    if (cap & 0x0200) {
        printf(" (%lu sectors)", (unsigned long)lba_sectors);
    }
    printf("\n");
    printf("  DMA:              %s\n", yes_no(cap & 0x0100));
    printf("  IORDY:            %s%s\n", yes_no(cap & 0x0800),
           (cap & 0x0400) ? " (can be disabled)" : "");

    /* PIO: word 51 is the old mode number; word 64 the advanced modes */
    int pio = (id[51] >> 8) & 0xFF;
    if (id[53] & 0x0002) {
        if (id[64] & 0x01) pio = 3;
        if (id[64] & 0x02) pio = 4;
    }
    printf("  PIO modes:        0-%d", pio);
    if ((id[53] & 0x0002) && valid(id[67])) {
        printf(" (min cycle %uns, %uns with IORDY)", id[67], id[68]);
    }
    printf("\n");
    if ((id[53] & 0x0002) && (id[63] & 0x0007)) {
        printf("  Multiword DMA:    modes 0-%d\n",
               (id[63] & 4) ? 2 : (id[63] & 2) ? 1 : 0);
    }
    if ((id[53] & 0x0004) && (id[88] & 0x007F)) {
        int u = 0;
        for (int b = 0; b < 7; b++) {
            if (id[88] & (1u << b)) u = b;
        }
        printf("  Ultra DMA:        modes 0-%d\n", u);
    }

    /* CF's own words: advanced True IDE (163) and PCMCIA (164) timing */
    if (valid(id[163])) {
        printf("  CF True IDE adv.: $%04x (PIO 5/6: %s, DMA 3/4: %s)\n",
               id[163], yes_no(id[163] & 0x0007), yes_no(id[163] & 0x0038));
    }
    if (valid(id[160]) && (id[160] & 0x8000)) {
        printf("  CF power:         max %umA%s\n", id[160] & 0x0FFF,
               (id[160] & 0x2000) ? ", power level 1 needed for some commands"
                                  : "");
    }

    printf("  Max multiple:     %u sectors a block", id[47] & 0xFF);
    if (id[59] & 0x0100) {
        printf(" (set to %u)", id[59] & 0xFF);
    }
    printf("\n");

    printf("  ATA versions:     %s\n", ata_versions(versions, sizeof versions));
    if (valid(id[82]) || valid(id[83])) {
        printf("  Features:         ");
        printf("%s%s%s%s%s%s%s\n",
               (id[82] & 0x0001) ? "SMART " : "",
               (id[82] & 0x0002) ? "security " : "",
               (id[82] & 0x0008) ? "power-management " : "",
               (id[82] & 0x0020) ? "write-cache " : "",
               (id[83] & 0x0004) ? "CFA " : "",
               (id[83] & 0x0400) ? "48-bit-LBA " : "",
               (id[83] & 0x0008) ? "APM " : "");
    }
    if ((id[255] & 0xFF) == 0xA5) {
        uint8_t sum = 0;
        for (int i = 0; i < 256; i++) {
            sum += (uint8_t)id[i] + (uint8_t)(id[i] >> 8);
        }
        printf("  IDENTIFY checksum: %s\n", sum == 0 ? "good" : "BAD");
    }

    /* Can it actually be read? Sector 0, and look for an MBR signature */
    err = data_in(drive, CMD_READ, 0);
    const char *read_result;
    if (err) {
        printf("  Read sector 0:    %s\n", err);
        read_result = "read FAILED";
    }
    else {
        int mbr = sector[510] == 0x55 && sector[511] == 0xAA;
        printf("  Read sector 0:    ok%s\n",
               mbr ? ", has a boot signature ($55AA)" : ", no boot signature");
        read_result = mbr ? "reads ok (MBR)" : "reads ok";
    }

    if (raw) {
        // The raw data is IDENTIFY's: read it again (the sector read overwrote it)
        if (!data_in(drive, CMD_IDENTIFY, 0)) {
            dump();
        }
    }

    /* One line to paste into a list of cards */
    printf("\n  Summary: %s | fw %s | ", model, firmware);
    print_size(sectors);
    printf(" | PIO %d | $%04x | %s\n", pio, w0, read_result);
    return 1;
}

int main(int argc, char *argv[]) {
    int raw = 0, first = 0, last = 1, found = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-x") == 0) {
            raw = 1;
        }
        else if (strcmp(argv[i], "0") == 0 || strcmp(argv[i], "1") == 0) {
            first = last = argv[i][0] - '0';
        }
        else {
            printf("usage: cfinfo [-x] [0|1]\n");
            printf("  0 or 1  only that drive (master or slave)\n");
            printf("  -x      also dump the raw IDENTIFY data\n");
            return 1;
        }
    }

    for (int d = first; d <= last; d++) {
        found += report(d, raw);
    }

    select_drive(0);                    // Mega-DOS expects the master
    return found ? 0 : 1;
}
