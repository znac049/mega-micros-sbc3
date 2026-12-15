;
; MIT License
;
; Copyright (c) 2026 Bob Green
;
; Permission is hereby granted, free of charge, to any person obtaining a copy
; of this software and associated documentation files (the "Software"), to deal
; in the Software without restriction, including without limitation the rights
; to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
; copies of the Software, and to permit persons to whom the Software is
; furnished to do so, subject to the following conditions:
;
; The above copyright notice and this permission notice shall be included in all
; copies or substantial portions of the Software.
;
; THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
; IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
; FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
; AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
; LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
; OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
; SOFTWARE.
;

; The floating point coprocessor's versions of arith.c's arithmetic, used
; when there's one (fpu.c). They're called as the software versions are:
; the arguments on the stack, a double returned in d0:d1, a float in d0.
;
; The FPU's precision is set to double (fpu.c), so a result is rounded
; once, as the software rounds it: they give the same answers. float is
; done in double and then rounded, as in arith.c.

        machine 68030
        fpu     1

        section .text,code

; double (double a, double b): a at 4(sp), b at 12(sp)
__fpu_adddf3::
        fmove.d 4(sp),fp0
        fadd.d  12(sp),fp0
        bra.s   return_double

__fpu_subdf3::
        fmove.d 4(sp),fp0
        fsub.d  12(sp),fp0
        bra.s   return_double

__fpu_muldf3::
        fmove.d 4(sp),fp0
        fmul.d  12(sp),fp0
        bra.s   return_double

__fpu_divdf3::
        fmove.d 4(sp),fp0
        fdiv.d  12(sp),fp0

return_double
        fmove.d fp0,-(sp)
        move.l  (sp)+,d0
        move.l  (sp)+,d1
        rts

; float (float a, float b): a at 4(sp), b at 8(sp)
__fpu_addsf3::
        fmove.s 4(sp),fp0
        fadd.s  8(sp),fp0
        fmove.s fp0,d0
        rts

__fpu_subsf3::
        fmove.s 4(sp),fp0
        fsub.s  8(sp),fp0
        fmove.s fp0,d0
        rts

__fpu_mulsf3::
        fmove.s 4(sp),fp0
        fmul.s  8(sp),fp0
        fmove.s fp0,d0
        rts

__fpu_divsf3::
        fmove.s 4(sp),fp0
        fdiv.s  8(sp),fp0
        fmove.s fp0,d0
        rts

; void __fpu_set_fpcr(uint32_t fpcr)
__fpu_set_fpcr::
        fmove.l 4(sp),fpcr
        rts
