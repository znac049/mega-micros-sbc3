; The machine-dependent part of the native BCPL run time, for the
; 68020/68030 (vasm, Motorola syntax). Modelled on natbcpl/i386/mlib.s.
;
; BCPL registers (see sial-68k.b): A d1, B d2, C d3, P a4, G a5, as byte
; addresses. A BCPL call has a0 = the new P, a1 = the entry address,
; a2 = the return address and d1 = the first argument.

        machine 68030
        section .text,code

        xdef    callstart
        xref    dosys
        xref    stackupb

G_sys       equ 3*4
G_clihook   equ 4*4
G_changeco  equ 6*4
G_currco    equ 7*4

; long callstart(long *stackbase, long *gvec)
;
; Called from C: runs clihook(stackupb) (G4) as a BCPL function, with
; P = stackbase and G = gvec, and returns its result.
callstart:
        movem.l d2-d7/a2-a6,-(sp)       ; 44 bytes
        move.l  48(sp),a4               ; P := stackbase
        move.l  52(sp),a5               ; G := gvec
        move.l  #sys,G_sys(a5)
        move.l  #changeco,G_changeco(a5)
        move.l  stackupb,d1             ; A := stackupb
        lea     24(a4),a0               ; NP := P + 6 words
        move.l  G_clihook(a5),a1
        lea     (cs_ret,pc),a2
        jmp     (a1)
cs_ret:
        move.l  d1,d0                   ; clihook's result
        movem.l (sp)+,d2-d7/a2-a6
        rts

; sys(op, ...) -- BCPL global 3: calls dosys(P, G) in C, with the
; arguments in P!3, P!4, ...
        cnop    0,2
sys:
        move.l  a4,(a0)                 ; NP!0 := P
        move.l  a2,4(a0)                ; NP!1 := <return address>
        move.l  a1,8(a0)                ; NP!2 := <entry address>
        move.l  d1,12(a0)               ; NP!3 := <first argument>
        move.l  a0,a4                   ; P := NP
        move.l  a5,-(sp)
        move.l  a4,-(sp)
        jsr     dosys                   ; dosys(P, G): C keeps a4/a5
        addq.l  #8,sp
        move.l  d0,d1                   ; the result, in A
        move.l  4(a4),a0
        move.l  (a4),a4
        jmp     (a0)

; changeco(val, cptr) -- BCPL global 6: switch to coroutine cptr,
; giving it val. currco (G7) is the word address of the current
; coroutine, whose word 0 holds its suspended P.
        cnop    0,2
changeco:
        move.l  a4,(a0)                 ; NP!0 := P
        move.l  a2,4(a0)                ; NP!1 := <return address>
        move.l  a1,8(a0)
        move.l  d1,12(a0)
        move.l  a0,a4                   ; P := NP
        move.l  (a4),d0                 ; the caller's P
        move.l  G_currco(a5),d4
        move.l  d0,(0,d4.l*4)           ; !currco := P!0
        move.l  4(a4),a0                ; pc := P!1
        move.l  16(a4),d4               ; cptr (the second argument)
        move.l  d4,G_currco(a5)         ; currco := cptr
        move.l  (0,d4.l*4),a4           ; P := !cptr
        jmp     (a0)                    ; A (d1) is still val
