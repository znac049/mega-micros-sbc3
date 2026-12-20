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

                section .text,code


ill_inst_vec    equ     4<<2

;
; void cpu_spin(uint32_t n)
;
; Burn exactly n * 65536 DBRA iterations, with the instruction cache on,
; for measuring the CPU clock. From the cache, "DBRA Dn,*" takes 6 clocks
; (MC68030 UM table 11-6.15) whatever the ROM and RAM wait states are, and
; the loop makes no data accesses. The cache is put back as it was.
;
cpu_spin::
                move.l  4(sp),d1
                beq.s   cs_done
                movec   cacr,a0                 ; Save the cache settings
                move.l  a0,d0
                ori.l   #$09,d0                 ; Clear and enable the I-cache
                movec   d0,cacr
cs_outer        move.w  #$ffff,d0               ; 65536 iterations
cs_inner        dbra    d0,cs_inner
                subq.l  #1,d1
                bne.s   cs_outer
                move.l  a0,d0
                movec   d0,cacr
cs_done         rts

;
; void cpu_spin_n(uint32_t n)
;
; The same, for n DBRA iterations (1 to 65536). The call, and setting up
; the cache, take a few more clocks, the same each time: measure_cpu_clock()
; times two lengths, and only the difference counts.
;
cpu_spin_n::
                move.l  4(sp),d0
                beq.s   csn_done
                movec   cacr,a0                 ; Save the cache settings
                move.l  a0,d1
                ori.l   #$09,d1                 ; Clear and enable the I-cache
                movec   d1,cacr
                subq.l  #1,d0                   ; DBRA runs n times from n-1
csn_loop        dbra    d0,csn_loop
                move.l  a0,d1
                movec   d1,cacr
csn_done        rts


; Result in d0:
;    0: 68000/68008
;    1: 68010
;    2: 68020
;    3: 68030
;
detect_cpu_type::
                movem.l d1/d2/d3/a0/a2,-(sp)

                move.l  #0,a0
                move.l  ill_inst_vec(a0),d1     ; Temporarily take over the illegal
                move.l  d1,saved_vector         ; instruction handler.

                lea     illegal_inst,a2
                movea.l a2,ill_inst_vec(a0)

                move.l  sp,a2                   ; Remember the stack pointer

                move.b  #0,d3
                moveq.l #0,d0                   ; Default is 68000/68008 (0)

; Now try executing instructions for each processor in ascending order until one fails
                move    ccr,d2                  ; Needs 68010 (1)
                tst.b   d3                      ; Did an exception take place?
                bne     cpu_detected
                addi.l  #1,d0

                movec   cacr,d2                 ; Needs 68020 (2)
                tst.b   d3                      ; Did an exception take place?
                bne     cpu_detected
                addi.l  #1,d0

                pmove   tc,saved_tt0            ; Needs a 68030 (3)
                tst.b   d3                      ; Did an exception take place?
                bne     cpu_detected
                addi.l  #1,d0

cpu_detected
                move.l  saved_vector,d1         ; instruction handler
                move.l  d1,ill_inst_vec(a0)     

                movem.l (sp)+,d1/d2/d3/a0/a2
                rts

illegal_inst:
                move.b  #$ff,d3
                rte


; void cpu_reboot(void)
;
; Start again from the ROM (Ctrl-Alt-Delete), as near a power-on as
; software gets: interrupts off; caches, MMU and transparent translation
; off, as at reset; VBR back to 0; then RESET, which pulses the board's
; reset line (the DUART, PI/T and the rest, but not the CPU itself), and
; the ROM's reset entry, as from its vector. Needs a 68030 (PMOVE).
;
cpu_reboot::
                move.w  #$2700,sr               ; Supervisor, no interrupts
                move.l  #$0808,d0               ; Clear the caches...
                movec   d0,cacr
                moveq   #0,d0                   ; ...and turn them off
                movec   d0,cacr
                clr.l   -(sp)
                pmove   (sp),tc                 ; MMU off
                pmove   (sp),tt0
                pmove   (sp),tt1
                pflusha
                movec   d0,vbr
                reset
                jmp     _start

; The MMU (mmu.c)
;
; void mmu_set_crp(const uint32_t crp[2]): the CPU root pointer
mmu_set_crp::
                move.l  4(sp),a0
                pmove   (a0),crp
                pflusha
                rts

; void mmu_set_tc(uint32_t tc): the translation control register (0: off)
mmu_set_tc::
                lea     4(sp),a0
                pmove   (a0),tc
                pflusha
                rts

; uint32_t mmu_get_tc(void)
mmu_get_tc::
                subq.l  #4,sp
                pmove   tc,(sp)
                move.l  (sp)+,d0
                rts

; void mmu_set_tt1(uint32_t tt)
mmu_set_tt1::
                lea     4(sp),a0
                pmove   (a0),tt1
                rts

; uint32_t mmu_ptest(uint32_t addr, uint32_t *desc): PTESTR (supervisor data,
; all levels) on addr; returns the MMUSR, and the last descriptor's address
; in *desc
mmu_ptest::
                move.l  4(sp),a0
                ptestr  #5,(a0),#7,a1
                move.l  8(sp),a0
                move.l  a1,(a0)
                subq.l  #2,sp
                pmove   psr,(sp)
                moveq   #0,d0
                move.w  (sp)+,d0
                rts

; void mmu_clear_tt(void): the transparent translation registers off
mmu_clear_tt::
                clr.l   -(sp)
                pmove   (sp),tt0
                pmove   (sp),tt1
                addq.l  #4,sp
                rts


; int call_on_stack(uint32_t fn, int argc, char *argv[], void *stack_top)
;
; Call fn(argc, argv) on a stack of its own, growing down from stack_top,
; and come back to the caller's stack when it returns. (A program that
; calls exit() comes back by longjmp instead, which puts the stack back
; too.)
call_on_stack::
                move.l  4(sp),a0                ; fn
                move.l  8(sp),d0                ; argc
                move.l  12(sp),d1               ; argv
                move.l  16(sp),a1               ; the top of the new stack

                move.l  sp,-(a1)                ; the caller's stack, to go back to
                move.l  a1,sp

                move.l  d1,-(sp)                ; fn(argc, argv)
                move.l  d0,-(sp)
                jsr     (a0)
                addq.l  #8,sp

                move.l  (sp),sp                 ; back on the caller's stack
                rts

                section .data,data

saved_vector    dc.l    0
saved_tt0       dc.l    0