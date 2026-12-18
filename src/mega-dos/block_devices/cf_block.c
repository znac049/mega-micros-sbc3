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

#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <errno.h>
#include <machine.h>

#include "micromon.h"
#include "cf_block.h"

extern disk_info_t dk_info;

static int cf_dev_init(block_device_t *dev) {
    // this was done earlier

    dev->active = YES;

    return OK;
}

static int cf_dev_finish(void) {
    return -1;
}

static int cf_dev_read_block(block_device_t *dev, uint32_t block_num, uint8_t *buff) {
    uint32_t sector = block_num * SECTORS_PER_BLOCK;

    // printk("CF_dev_read_block() block # = %d\n", block_num);
    // printk("block %d -> sector %d\n", block_num, sector);

    for (int i=0; i<SECTORS_PER_BLOCK; i++) {
        int res = cf_read(dev->private.data.cf.drive_num, 
                            sector + dev->private.data.cf.start_sector, buff);
        if (res != OK) {
            printk("Blargle - %d!\n", res);
            return NOT_OK;
        }

        buff = &buff[CF_SECTOR_SIZE];
        sector++;
    }

    return OK;
}

static int cf_dev_write_block(block_device_t *dev, uint32_t block_num, uint8_t *buff) {
    uint32_t sector = block_num * SECTORS_PER_BLOCK;
    uint32_t num_sectors = dev->private.data.cf.num_sectors;

    /*
     * Never write outside the partition - that would damage whatever
     * is next to it. (0 means a whole, unpartitioned card.)
     */
    if ((num_sectors != 0) &&
        ((block_num >= num_sectors / SECTORS_PER_BLOCK) || (sector + SECTORS_PER_BLOCK > num_sectors))) {
        printk("%s: write to block %d is outside the partition\n", dev->name, block_num);
        errno = EINVAL;
        return NOT_OK;
    }

    for (int i=0; i<SECTORS_PER_BLOCK; i++) {
        if (cf_write(dev->private.data.cf.drive_num,
                     sector + dev->private.data.cf.start_sector, buff) != OK) {
            errno = EIO;
            return NOT_OK;
        }

        buff = &buff[CF_SECTOR_SIZE];
        sector++;
    }

    return OK;
}

static block_device_t *new_dev(int drive_num) {
    block_device_t *dev = find_free_device_slot();

    if (dev == NULL) {
        return NULL;
    }

    dev->init = cf_dev_init;
    dev->finish = cf_dev_finish;

    dev->read_block = cf_dev_read_block;
    dev->write_block = cf_dev_write_block;

    strcpy(dev->name, "cf");

    dev->private.data.cf.drive_num = drive_num;
    dev->private.data.cf.start_sector = 0;
    dev->private.data.cf.num_sectors = 0;

    dev->active = YES;

    return dev;
}

static int probe_cf_card(int drive_num) {
    if (cf_drive_ready(drive_num) == YES) {
        int table_type;

        // printk("CF%d ", drive_num);

        // Is it a raw disk or does it have partitions
        if ((table_type = has_partition_table(drive_num)) >= YES) {
            if (read_partition_table(drive_num) != OK) {
                printk("Failed to read partition table :-(\n");
                return NOT_OK;
            };

            // printk("(%d parts: ", dk_info.num_partitions);
            for (int i=0; i<dk_info.num_partitions; i++) {
                block_device_t *dev = new_dev(drive_num);

                if (dev == NULL) {
                    printk("Couldn't grab a block_device_t entry\n");
                    return NOT_OK;
                }

                dev->private.data.cf.start_sector = dk_info.partitions[i].start_sector;
                dev->private.data.cf.num_sectors = dk_info.partitions[i].num_sectors;

                snprintf(dev->name, sizeof(dev->name), "cf%d%c", drive_num, 'a'+i);
                // printk("%s ", dev->name);
            }
            // printk(") ");
        }
        else {
            block_device_t *dev = new_dev(drive_num);

            if (dev == NULL) {
                return NOT_OK;
            }

            snprintf(dev->name, sizeof(dev->name), "cf%d", drive_num);
            // printk("(%s) ", dev->name);
        }

        // printk("\n");
    }

    return OK;
}

/*
 * Is dev one of the block devices for the card in drive_num's position?
 * (Its read routine says it's a CF device.)
 */
bool_t cf_dev_on_drive(block_device_t *dev, int drive_num) {
    return (dev->active == YES) &&
           (dev->read_block == cf_dev_read_block) &&
           (dev->private.data.cf.drive_num == drive_num);
}

/*
 * A card has been plugged in: get it ready and make block devices for it
 * (one per partition) and initialise them. Returns how many were made, or
 * NOT_OK.
 */
int cf_add_card(int drive_num) {
    bool_t had[MAX_BLOCK_DEVICES];
    int made = 0;

    if (cf_setup_drive(drive_num) != OK) {
        return NOT_OK;
    }

    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        had[i] = block_devices[i].active;
    }

    int res = probe_cf_card(drive_num);

    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        block_device_t *bd = &block_devices[i];

        if ((had[i] == NO) && (bd->active == YES)) {
            if (res != OK) {
                bd->active = NO;        // a half-read partition table
            }
            else if (bd->init(bd) == NOT_OK) {
                printk("%s init failed!\n", bd->name);
                bd->active = NO;
            }
            else {
                made++;
            }
        }
    }

    return (res == OK) ? made : NOT_OK;
}

int create_cf_devs(void) {
    if (cf_init() == NOT_OK) {
        printk("No CF cards present (controller not responding)\n");
        return OK;
    }

    probe_cf_card(0);
    probe_cf_card(1);

    return OK;
}
