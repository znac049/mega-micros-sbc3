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


#define RAM_LOW_BASE        0x00000000
/*
 * The high RAM area, at A28. With the CPLD's MEM_MAP 0 it's bank 1. With
 * MEM_MAP 1 it's one block of both banks: bank 0 (the same RAM as at 0),
 * then bank 1 straight after it. size_ram() finds out which, and sets
 * ram_high_base to where bank 1 really is.
 */
#define RAM_HIGH_BASE       0x10000000
#define RAM_AREA_MAX        EIGHT_MEG

/*
 * Where in each area to test: in the low area this is vector 252, which
 * nothing uses. It must not be anywhere this code's own stack frame
 * could be.
 */
#define RAM_PROBE_OFFSET    0x3f0

#define MARK_BASE           0x5a5aa5a5U
#define MARK_ALIAS          0xc33c3cc3U

// 68030 CACR data cache bits
#define CACR_ED             0x0100      // data cache enabled
#define CACR_CD             0x0800      // clear data cache

#define RAM_MAX ((1024*1024*8)-1)
#define ONE_MEG (1024*1024)
#define TWO_MEG (ONE_MEG*2)
#define THREE_MEG (ONE_MEG*3)
#define FOUR_MEG (ONE_MEG*4)
#define FIVE_MEG (ONE_MEG*5)
#define EIGHT_MEG (ONE_MEG*8)

// Result of a RAM test (memory.c)
typedef struct {
    int stage;              // 0 if it passed, else the failing stage (1-6)
    uint32_t addr;          // failing address
    uint32_t expected;
    uint32_t actual;
    bool_t aborted;         // a key was pressed
} memtest_result_t;


int mem_test_quick(uint32_t start, uint32_t end, bool_t verbose, memtest_result_t *r);
int mem_test_march(uint32_t start, uint32_t end, bool_t verbose, memtest_result_t *r);
const char *mem_test_stage_name(int stage);
void pr_mem_test_failure(const memtest_result_t *r);
uint32_t ram_test_start(void);
