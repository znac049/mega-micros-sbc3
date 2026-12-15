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
 * The floating point coprocessor (a 68881 or 68882), if the board has one
 * (an SBC-4 does, an SBC-3 doesn't).
 *
 * A program is built the same way for both: libmega does its floating
 * point arithmetic with the FPU when there's one, and in software when
 * there isn't, with the same results. Nothing needs doing to use it.
 *
 * fpu_available() says which there is: 0 (none), 68881 or 68882.
 * fpu_use(0) stops libmega using it (and fpu_use(1) starts it again, if
 * there's one), to compare the two.
 */

#ifndef _FPU_H_
#define _FPU_H_

int fpu_available(void);
void fpu_use(int on);

/* libmega's own */
extern int __fpu_state;                 /* -1: not known yet; 0: not used; 1: used */
int __fpu_init(void);
#define __FPU_ON()      ((__fpu_state > 0) || ((__fpu_state < 0) && __fpu_init()))

#endif
