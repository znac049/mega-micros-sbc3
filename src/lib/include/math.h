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
#ifndef __MEGA_MATH_H		// for compilers without #pragma once (vbcc)
#define __MEGA_MATH_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __GNUC__
#define HUGE_VAL    __builtin_huge_val()
#define INFINITY    __builtin_inff()
#define NAN         __builtin_nanf("")
#else
// Other compilers (vbcc): the values are in the library (vbcc/vbccrt.c)
extern const double __mega_huge_val;
extern const float __mega_inff;
extern const float __mega_nanf;
#define HUGE_VAL    __mega_huge_val
#define INFINITY    __mega_inff
#define NAN         __mega_nanf
#endif

double ldexp(double x, int exp);

#ifdef __cplusplus
}
#endif

#endif // __MEGA_MATH_H
