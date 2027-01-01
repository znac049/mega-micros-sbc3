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

#include "cf_block.h"
#include "rom_block.h"

#define BLOCK_DEVICE_BLOCK_SIZE 2048
#define BLOCK_NUM_SHIFT 11
#define MAX_BLOCK_DEVICES 8


struct block_dev_private {
    union {
        cf_disk_data_t  cf;
        rom_disk_data_t rom;
    } data;
};

typedef struct block_dev_private block_dev_private_t;

// typedef struct device_block device_block_t;
typedef struct block_device block_device_t;

struct block_device {
    bool_t active;
    char name[16];
    // uint8_t num_sub_devices;

    int (*init)(block_device_t *dev);
    int (*finish)(void);

    int (*read_block)(block_device_t *dev, uint32_t block_num, uint8_t *buff);
    // Optional - any number of 512-byte sectors at once. NULL if it can't
    int (*read_sectors)(block_device_t *dev, uint32_t sector, uint32_t count, uint8_t *buff);
    int (*write_block)(block_device_t *dev, uint32_t block_num, uint8_t *buff);

    block_dev_private_t private;
};

extern block_device_t block_devices[MAX_BLOCK_DEVICES];

block_device_t *find_free_device_slot(void);