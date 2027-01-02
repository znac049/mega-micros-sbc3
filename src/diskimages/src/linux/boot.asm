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

; Linux boot trampoline.
;
; This code is never run where it was linked. linux.c copies it (from
; boot_trampoline to boot_trampoline_end) into the staging block, out of the
; way of the kernel's destination, and calls the copy. It's position-
; independent and only uses registers once it has read its arguments, so it
; doesn't matter what the copies overwrite, including the monitor.
;
; C prototype:
;   void trampoline(const boot_args_t *args);
;
; boot_args_t is eight longs, in the order the movem below loads them. Both
; lengths are multiples of 4, and may be 0. The copies go forwards, so a
; destination may overlap its source if it's below it.

                section .text,code

boot_trampoline::
                move.w  #$2700,sr               ; no interrupts from here on
                move.l  4(sp),a6

                ; d0 = kernel length    d1 = ramdisk length
                ; a0 = kernel from      a1 = kernel to
                ; a2 = ramdisk from     a3 = ramdisk to
                ; a4 = entry point      a5 = stack
                movem.l (a6),d0-d1/a0-a5
                move.l  a5,sp

                ; Caches off (and cleared), then the MMU and the transparent
                ; translation registers off, before the copy: Mega-DOS's
                ; page tables (for the data cache) are in low RAM, which
                ; the copy lands on, and what we start expects the MMU off.
                ; Mega-DOS maps every address to itself, so turning the MMU
                ; off here moves nothing, code and stack included.
                move.l  #$0808,d2               ; clear both caches and leave
                movec   d2,cacr                 ; them off for the kernel

                clr.l   -(sp)
                pmove   (sp),tc                 ; MMU off
                pmove   (sp),tt0
                pmove   (sp),tt1
                addq.l  #4,sp

                lsr.l   #2,d0                   ; bytes to longs
                beq.s   .ramdisk
.copy_kernel    move.l  (a0)+,(a1)+
                subq.l  #1,d0
                bne.s   .copy_kernel

.ramdisk        lsr.l   #2,d1
                beq.s   .go
.copy_ramdisk   move.l  (a2)+,(a3)+
                subq.l  #1,d1
                bne.s   .copy_ramdisk

.go             jmp     (a4)

boot_trampoline_end::
