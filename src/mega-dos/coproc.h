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

/* The floating point coprocessor (coproc.c, _fpu.asm) */

#ifndef _COPROC_H_
#define _COPROC_H_

#include <stdint.h>

/* An FSAVE frame (up to 216 bytes), FP0-FP7 (8 x 12) and the 3 control registers */
#define FPU_CONTEXT_BYTES   (216 + 8 * 12 + 3 * 4)

extern int fpu_type;            /* 0 (none), 68881 or 68882 */

void fpu_init(void);
int fpu_probe(void);
void fpu_reset(void);
void fpu_save(void *context);
void fpu_restore(const void *context);

int bios_fpu(int unused1, int unused2, int unused3);

/* An F-line exception (break_entry.asm): stop the program that had it? */
int fline_stops_program(uint32_t pc);
void program_fline(void);

#endif
