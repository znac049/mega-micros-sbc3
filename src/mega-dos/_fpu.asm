; MIT License

; Copyright (c) 2026 Bob Green

; Permission is hereby granted, free of charge, to any person obtaining a copy
; of this software and associated documentation files (the "Software"), to deal
; in the Software without restriction, including without limitation the rights
; to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
; copies of the Software, and to permit persons to whom the Software is
; furnished to do so, subject to the following conditions:

; The above copyright notice and this permission notice shall be included in all
; copies or substantial portions of the Software.

; THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
; IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
; FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
; AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
; LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
; OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
; SOFTWARE.


; The floating point coprocessor, a 68881 or 68882, if there's one
; (coproc.c). An SBC-4 has one; on an SBC-3 an FPU instruction's
; coprocessor cycle gets a bus error from the glue logic, and the 68030
; takes an F-line exception instead.

        machine 68030
        fpu     1

        section .text,code

BERR_VEC        equ     2<<2
FLINE_VEC       equ     11<<2

; Where things are in an FPU context (FPU_CONTEXT_BYTES in coproc.h): the
; FSAVE frame (up to 216 bytes, a busy 68882's), FP0-FP7, FPCR/FPSR/FPIAR
FPC_REGS        equ     216
FPC_CTRL        equ     FPC_REGS+8*12

; int fpu_probe(void): 0 if there's no FPU, otherwise the size of its idle
; FSAVE frame ($18 for a 68881, $38 for a 68882)
fpu_probe::
        movem.l d1/a0-a3,-(sp)
        move.w  sr,d1
        ori.w   #$0700,sr                   ; no interrupts: any bus error's the probe's
        movec   vbr,a0
        move.l  FLINE_VEC(a0),a2            ; the handlers, for afterwards
        move.l  BERR_VEC(a0),a3
        lea     .absent(pc),a1
        move.l  a1,FLINE_VEC(a0)            ; either means there's no FPU
        move.l  a1,BERR_VEC(a0)
        move.l  sp,a1                       ; the stack, to come back to

        fnop                                ; no FPU: an exception
        fsave   -(sp)                       ; an FPU: its frame says which
        move.l  (sp),d0
        move.l  a1,sp
        swap    d0
        andi.l  #$ff,d0                     ; the frame's size
        bra.s   .done

.absent
        move.l  a1,sp                       ; the exception's frame dropped
        moveq   #0,d0

.done
        move.l  a2,FLINE_VEC(a0)
        move.l  a3,BERR_VEC(a0)
        move.w  d1,sr
        movem.l (sp)+,d1/a0-a3
        rts

; void fpu_reset(void): as at reset (a null frame), registers and all
fpu_reset::
        clr.l   -(sp)
        frestore (sp)+
        rts

; void fpu_save(void *context)
fpu_save::
        move.l  4(sp),a0
        fsave   (a0)
        tst.b   (a0)                        ; a null frame: nothing more to keep
        beq.s   .saved
        fmovem.x fp0-fp7,FPC_REGS(a0)
        fmovem.l fpcr/fpsr/fpiar,FPC_CTRL(a0)
.saved
        rts

; void fpu_restore(const void *context)
fpu_restore::
        move.l  4(sp),a0
        tst.b   (a0)
        beq.s   .null
        fmovem.l FPC_CTRL(a0),fpcr/fpsr/fpiar
        fmovem.x FPC_REGS(a0),fp0-fp7
.null
        frestore (a0)
        rts
