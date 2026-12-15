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
 * Whether libmega's floating point arithmetic (arith.c) uses the floating
 * point coprocessor: the monitor's asked (BIOS_FPU) the first time it's
 * needed.
 */

#include <errno.h>
#include <unistd.h>
#include <bios.h>
#include <fpu.h>

/*
 * The FPU's control register: rounding to double precision (not extended),
 * to nearest, and no exceptions, so a result's rounded as the software
 * rounds it
 */
#define FPCR_DOUBLE     0x0080

int __fpu_state = -1;
static int fpu_model = -1;

void __fpu_set_fpcr(unsigned long fpcr);

int fpu_available(void)
{
#ifdef BAREMETAL
    fpu_model = 0;
#else
    if (fpu_model < 0) {
        const int saved = errno;        /* (an older ROM doesn't know the call) */
        const int r = syscall(BIOS_FPU, 0, 0, 0);

        fpu_model = (r > 0) ? r : 0;
        errno = saved;
    }
#endif
    return fpu_model;
}

void fpu_use(int on)
{
    __fpu_state = (on && fpu_available()) ? 1 : 0;
    if (__fpu_state) {
        __fpu_set_fpcr(FPCR_DOUBLE);
    }
}

/* The first floating point sum: is there an FPU to do it? */
int __fpu_init(void)
{
    fpu_use(1);
    return __fpu_state;
}
