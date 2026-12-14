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

#include <stdint.h>
#include <extras.h>

// mmu.c
bool_t mmu_on(void);
bool_t dcache_on(void);
#define CACHE_RAM       1
#define CACHE_ROM       2
#define CACHE_ALL       (CACHE_RAM | CACHE_ROM)

void dcache_enable(bool_t on, int areas);
void mmu_enable(bool_t on, int areas);
int dcache_areas(void);
void mmu_check(void);

// _misc.asm
void mmu_set_crp(const uint32_t crp[2]);
void mmu_set_tc(uint32_t tc);
uint32_t mmu_get_tc(void);
void mmu_clear_tt(void);
void mmu_set_tt1(uint32_t tt);
uint32_t mmu_ptest(uint32_t addr, uint32_t *desc);
