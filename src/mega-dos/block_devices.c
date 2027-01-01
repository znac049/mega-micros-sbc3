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
#include <ctype.h>
#include <errno.h>
#include <machine.h>

#include "micromon.h"

block_device_t block_devices[MAX_BLOCK_DEVICES];

block_device_t *find_free_device_slot(void) {
    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        if (block_devices[i].active == NO) {
            return &block_devices[i];
        }
    }

    return NULL;
}

int bd_init(void) {
    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        block_devices[i].active = NO;
        // block_devices[i].num_sub_devices = 0;
        block_devices[i].name[0] = EOS;
    }

    create_rom_dev(find_free_device_slot());
    create_cf_devs();

    printk("Block Devices: ");
    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        block_device_t *bd = &block_devices[i];

        if (bd->active == YES) {
            printk(" %s ", bd->name);
        }
    }
    printk("\n");


    // Initialise each block device in turn
    for (int i=0; i<MAX_BLOCK_DEVICES; i++) {
        block_device_t *bd = &block_devices[i];

        if (bd->active == YES) {
            if (bd->init(bd) == NOT_OK) {
                printk("%s init failed!\n", bd->name);

                bd->active = NO;
            }
        }
    }

    return 0;
}

int bd_read(block_device_t *dev, uint32_t block_num, uint8_t *buff) {
    if ((dev != NULL) && (dev->active == YES)) {
        return dev->read_block(dev, block_num, buff);
    }

    return NOT_OK;
}

// Read 512-byte sectors, all at once if the device can. Only some can: bd_reads_sectors()
int bd_read_sectors(block_device_t *dev, uint32_t sector, uint32_t count, uint8_t *buff) {
    if (bd_reads_sectors(dev) == YES) {
        return dev->read_sectors(dev, sector, count, buff);
    }

    return NOT_OK;
}

bool_t bd_reads_sectors(block_device_t *dev) {
    return ((dev != NULL) && (dev->active == YES) && (dev->read_sectors != NULL))?YES:NO;
}

int bd_write(block_device_t *dev, uint32_t block_num, uint8_t *buff) {
    if ((dev == NULL) || (dev->active == NO)) {
        errno = ENODEV;
        return NOT_OK;
    }

    if (dev->write_block == NULL) {
        errno = EROFS;
        return NOT_OK;
    }

    return dev->write_block(dev, block_num, buff);
}
