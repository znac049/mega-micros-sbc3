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

#include <string.h>

// 32 bits at a time, for as much as possible. See memcpy() for the attribute
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void *memset(void *s, int c, size_t n) {
    unsigned char *p = (unsigned char *)s;

    if (n >= 16) {
        unsigned long v = (unsigned char)c * 0x01010101UL;

        while ((unsigned long)p & 3) {
            *p++ = (unsigned char)c;
            n--;
        }

        for (size_t i = n / 32; i; i--) {
            __asm__ volatile (
                ".rept 8\n\t"
                "move.l %1,(%0)+\n\t"
                ".endr"
                : "+a" (p) : "d" (v) : "memory", "cc");
        }
        n %= 32;

        for (; n >= 4; n -= 4) {
            __asm__ volatile ("move.l %1,(%0)+" : "+a" (p) : "d" (v) : "memory", "cc");
        }
    }

    for (; n; n--) {
        *p++ = (unsigned char)c;
    }

    return s;
}
