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


; Interrupt entry points that can stop a program on a break (see break.c).
;
; Each calls the C function that does the work for its device, then asks
; break_abort_now() whether to stop the program. If so, the exception
; frame's return address becomes break_abort, so the RTE goes there
; instead of back into the program. Only d0-d1/a0-a1 need saving: C
; functions keep the rest.

        section .text,code

; d0-d1/a0-a1 (16 bytes), then the frame: SR at 16(sp), PC at 18(sp)
FRAME_PC    equ     18

duart_irq_entry::
        movem.l d0-d1/a0-a1,-(sp)
        jsr     duart_service
        bra.s   irq_check

pit_irq_entry::
        movem.l d0-d1/a0-a1,-(sp)
        jsr     pit_service

irq_check
        move.l  FRAME_PC(sp),-(sp)
        jsr     break_abort_now
        addq.l  #4,sp
        tst.l   d0
        beq.s   irq_done
        move.l  #break_abort,FRAME_PC(sp)
irq_done
        movem.l (sp)+,d0-d1/a0-a1
        rte

; Where a stopped program "returns" to, on its own stack
break_abort::
        jmp     program_break

; F-line (vector 11): an FPU instruction on a board without one (or an
; instruction for a later processor). In a program, the program's stopped
; (coproc.c); anywhere else it's an exception like any other.
fline_entry::
        movem.l d0-d1/a0-a1,-(sp)
        move.l  FRAME_PC(sp),-(sp)
        jsr     fline_stops_program
        addq.l  #4,sp
        tst.l   d0
        beq.s   fline_other
        move.l  #fline_abort,FRAME_PC(sp)
        movem.l (sp)+,d0-d1/a0-a1
        rte
fline_other
        movem.l (sp)+,d0-d1/a0-a1
        jmp     _not_handled

fline_abort::
        jmp     program_fline
