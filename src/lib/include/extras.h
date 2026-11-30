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
#ifndef __MEGA_EXTRAS_H		// for compilers without #pragma once (vbcc)
#define __MEGA_EXTRAS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ctype.h>

int char_available(void);
void dump_mem(uint8_t *buf, size_t count, uint8_t print_zeroes);
char *ltrim(char *s);
char *midstr(char *dest, size_t max_len, const char *s, int from, int to);
uint32_t reset_ticks(void);
char *rtrim(char *s);
int split_str(const char *s, char sep, char *bits[], int max_bits);
int strblank(const char *s);
int strpad(char *str, int width, char pad_ch);
uint32_t ticks(void);

#ifdef __cplusplus
}
#endif

#endif // __MEGA_EXTRAS_H
