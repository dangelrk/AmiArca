; SPDX-License-Identifier: GPL-3.0-only
; Copyright (C) 2026 Ronny Krueger
;
; arca_68k.s -- the inner loops of src/core/arca.c for the 68000, same results. Offsets: arca.h.
; C convention of vbcc: everything on the stack, result in d0.

        section code,code
        xdef    _arca_enter_68k
        xdef    _arca_search_68k
        xdef    _arca_emit_68k
        xdef    _arca_part_68k

; copy \3.w bytes (0 to 65535) from \1 to \2, overlapping allowed; \4 scratch
COPYB   macro
        moveq   #16,\4
.ca\@   sub.w   \3,\4
        bcs.s   .cl\@
        add.w   \4,\4
        jmp     .cj\@(pc,\4.w)
.cl\@
        rept    16
        move.b  (\1)+,(\2)+
        endr
        moveq   #16,\4
        sub.w   \4,\3
        bra.s   .ca\@
.cj\@
        rept    16
        move.b  (\1)+,(\2)+
        endr
        endm

; void arca_enter_68k(const u8 *src, u16 *head, u16 *chain, long to)
_arca_enter_68k:
        movem.l d2-d7/a2,-(sp)
        movem.l 32(sp),a0-a2
        move.l  44(sp),d7
        moveq   #0,d0
        moveq   #0,d1
        moveq   #0,d4
        move.w  #$1fff,d3
        move.b  (a0)+,d0
        lsl.w   #5,d0
        move.b  (a0)+,d1
        eor.w   d1,d0
        subq.w  #1,d7
.l      lsl.w   #5,d0
        move.b  (a0)+,d1
        eor.w   d1,d0
        and.w   d3,d0
        move.w  d0,d2
        add.w   d2,d2
        move.w  (a1,d2.w),(a2)+
        move.w  d4,(a1,d2.w)
        addq.w  #1,d4
        dbra    d7,.l
        movem.l (sp)+,d2-d7/a2
        rts

; d2.l = value -> sequence, count it; \1 = offset of its table. a2 classes, a5 sequence
RECORD  macro
        moveq   #0,d3
        move.w  d2,(a5)+
        cmp.w   #256,d2
        bcc.s   .rb\@
        move.b  (a2,d2.w),d3
        bra.s   .rc\@
.rb\@   move.w  d2,d3
        lsr.w   #7,d3
        move.b  (a2,d3.w),d3
        and.w   #255,d3
        add.w   #14,d3
.rc\@   lsl.w   #3,d3
        move.w  d3,(a5)+
        move.l  a6,a4
        adda.w  d3,a4
        addq.w  #1,\1+6(a4)
        endm

; void arca_search_68k(struct arca_work *w)
; a0 position, a1 its chain entry, a2 position - last distance, a3 block, a6 w
; d0 length to beat, d1 distance, d2 candidate, d4 last position, d5 byte wanted, d6 tries
_arca_search_68k:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  48(sp),a6
        move.l  (a6),a0
        move.l  56(a6),a3
        move.l  12(a6),d4
        moveq   #-1,d7
.again  move.l  a0,a2
        suba.l  28(a6),a2
        move.l  a0,d0
        sub.l   a3,d0
        add.l   d0,d0
        move.l  40(a6),a1
        adda.l  d0,a1
        moveq   #0,d2
        bra.s   .pos
.none   addq.l  #1,a0
        addq.l  #1,a2
        addq.l  #2,a1
.pos    cmp.l   a0,d4
        bcs     .done
        move.b  (a0),d3
        cmp.b   (a2),d3
        beq     .rep
.norep  move.w  (a1),d2
        cmp.w   d7,d2
        beq.s   .none
        moveq   #2,d0
        moveq   #0,d1
        move.b  2(a0),d5
.first  move.w  34(a6),d6
.try    lea     (a3,d2.l),a4
        cmp.b   (a4,d0.l),d5
        beq.s   .cmp
.next   subq.w  #1,d6
        beq.s   .end
        move.l  40(a6),a4
        adda.l  d2,a4
        adda.l  d2,a4
        move.w  (a4),d2
        cmp.w   d7,d2
        bne.s   .try
.end    tst.l   d1
        beq.s   .none
        bra     .match

.cmp    move.l  a0,a5
        cmpm.b  (a4)+,(a5)+
        bne.s   .next
        cmpm.b  (a4)+,(a5)+
        bne.s   .next
        cmpm.b  (a4)+,(a5)+
        bne.s   .next
        move.l  8(a6),d3
        sub.l   a5,d3
        subq.w  #1,d3
.x      cmpm.b  (a4)+,(a5)+
        dbne    d3,.x
        beq.s   .xe
        subq.l  #1,a5
.xe     move.l  a5,d3
        sub.l   a0,d3
        cmp.l   d0,d3
        ble.s   .next
        move.l  a0,a5
        suba.l  a3,a5
        suba.l  d2,a5
        cmp.w   #3,d3
        bne.s   .take
        cmpa.w  #2048,a5
        bcc.s   .next
.take   move.l  d3,d0
        move.l  a5,d1
        lea     (a0,d0.l),a5
        cmpa.l  8(a6),a5
        bcc.s   .match
        move.b  (a5),d5
        bra.s   .next

.rep    move.b  1(a0),d3
        cmp.b   1(a2),d3
        bne     .norep
        lea     2(a0),a5
        lea     2(a2),a4
        move.l  8(a6),d3
        sub.l   a5,d3
        subq.w  #1,d3
.y      cmpm.b  (a4)+,(a5)+
        dbne    d3,.y
        beq.s   .ye
        subq.l  #1,a5
.ye     addq.l  #1,a5
        move.l  a5,d0
        sub.l   a0,d0                   ; one more than the length
        move.l  28(a6),d1
        cmpa.l  8(a6),a5
        bcc.s   .match
        move.w  (a1),d2
        cmp.w   d7,d2
        beq.s   .match
        move.b  (a5),d5
        bra     .first

.match  move.l  a0,a4                   ; d0 length, d1 distance
        suba.l  d1,a4
        move.l  4(a6),d5
        cmp.l   28(a6),d1
        bne.s   .back
        subq.l  #1,d0
.back   cmp.l   a0,d5
        bcc.s   .be
        cmpa.l  a3,a4
        bls.s   .be
        move.b  -1(a0),d3
        cmp.b   -1(a4),d3
        bne.s   .be
        subq.l  #1,a0
        subq.l  #1,a4
        addq.l  #1,d0
        bra.s   .back
.be     move.l  a0,d2
        sub.l   d5,d2
        add.l   d2,36(a6)
        move.l  20(a6),a5
        move.l  44(a6),a2
        RECORD  60
        move.l  d0,d2
        subq.l  #2,d2
        RECORD  332
        move.l  d1,d2
        cmp.l   28(a6),d1
        bne.s   .new
        moveq   #0,d2
.new    RECORD  604
        move.l  d1,28(a6)
        adda.l  d0,a0
        move.l  a0,4(a6)
        move.l  a5,20(a6)
        cmpa.l  24(a6),a5
        bcs     .again
.done   move.l  a0,(a6)
        movem.l (sp)+,d2-d7/a2-a6
        rts

; append the low d3.w (1 to 16) bits of d2 to d0; d1 = bits in d0 - 16, d7 = 16
PUT     macro
        lsl.l   d3,d0
        or.l    d2,d0
        add.w   d3,d1
        bmi.s   .pn\@
        move.l  d0,d2
        lsr.l   d1,d2
        move.w  d2,(a1)+
        sub.w   d7,d1
.pn\@
        endm
; the next value of the sequence, table at \1
VAL     macro
        moveq   #0,d2
        move.w  (a0)+,d2
        lea     \1(a6),a5
        adda.w  (a0)+,a5
        add.l   (a5)+,d2
        move.w  (a5),d3
        cmp.w   d7,d3
        bls.s   .vs\@
        move.l  d2,d4
        clr.w   d2
        swap    d2
        sub.w   d7,d3
        PUT
        moveq   #0,d2
        move.w  d4,d2
        moveq   #16,d3
.vs\@   PUT
        endm

; void arca_emit_68k(struct arca_work *w, struct arca_val *end, long tail)
_arca_emit_68k:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  48(sp),a6
        move.l  52(sp),d6
        move.l  48(a6),a1
        move.l  52(a6),a3
        move.l  16(a6),a2
        lea     2924(a6),a0
        moveq   #0,d0
        moveq   #-16,d1
        moveq   #16,d7
.seq    cmp.l   a0,d6
        bls     .tail
        moveq   #0,d5
        move.w  (a0),d5
        VAL     60
        bsr     .lits
        moveq   #2,d5
        add.w   (a0),d5
        bcc.s   .nc
        add.l   #65536,d5
.nc     adda.l  d5,a2
        VAL     332
        VAL     604
        bra     .seq
.tail   move.l  56(sp),d5
        bsr     .lits
        neg.w   d1
        lsl.l   d1,d0
        move.w  d0,(a1)+
        clr.w   (a1)
        movem.l (sp)+,d2-d7/a2-a6
        rts
.lits   move.l  a3,d4
        beq.s   .huff
        COPYB   a2,a3,d5,d4
        rts
.huff   tst.w   d5
        beq.s   .hx
        lea     876(a6),a5
        subq.w  #1,d5
.h      moveq   #0,d4
        move.b  (a2)+,d4
        lsl.w   #3,d4
        move.l  (a5,d4.w),d2
        move.w  4(a5,d4.w),d3
        PUT
        dbra    d5,.h
.hx     rts

; at least 16 bits in d0 (highest first); d1.b = bits - 16; d4 scratch
NEED    macro
        tst.b   d1
        bpl.s   .nn\@
        cmpa.l  4(a6),a1
        bcc     .bad
        moveq   #0,d4
        move.w  (a1)+,d4
        neg.b   d1
        lsl.l   d1,d4
        or.l    d4,d0
        neg.b   d1
        add.b   #16,d1
.nn\@
        endm
; d3.l = next value, table \1
VALUE   macro
        NEED
        move.l  d0,d2
        swap    d2
        lsr.w   #6,d2
        and.w   #$3fc,d2
        move.l  (\1,d2.w),d3
        lsl.l   d3,d0
        tst.b   d3
        bmi.s   .vx\@
        sub.b   d3,d1
        clr.w   d3
        swap    d3
        bra.s   .ve\@
.vx\@   move.w  d3,d2
        and.b   #127,d3
        sub.b   d3,d1
        lsr.w   #8,d2
        clr.w   d3
        swap    d3
        NEED
        rol.l   d2,d0
        sub.b   d2,d1
        add.w   d2,d2
        move.w  d0,d4
        lea     .mask(pc),a4
        and.w   (a4,d2.w),d4
        eor.w   d4,d0
        add.w   d4,d3
.ve\@
        endm

; long arca_part_68k(struct arca_un *u)
; d0 bits, d1 their number - 16, d5 length, d6 sequences left, d7 distance
; a0 first table, a1 bit stream, a2 literals (or their table), a3 output, a6 u
_arca_part_68k:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  48(sp),a6
        move.l  (a6),a1
        move.l  8(a6),a2
        move.l  16(a6),a3
        move.l  28(a6),d7
        move.w  34(a6),d6
        lea     44(a6),a0
        tst.l   40(a6)
        beq.s   .st
        lea     3116(a6),a2
.st     moveq   #0,d0
        moveq   #-16,d1
.seq    tst.w   d6
        bne.s   .val
        move.l  36(a6),d3
        bra     .lit
.bad    moveq   #-1,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts
.mask   dc.w    0,1,3,7,15,31,63,127,255,511,1023,2047,4095,8191,16383,32767
.val    VALUE   a0
.lit    move.l  20(a6),d4
        sub.l   a3,d4
        cmp.l   d3,d4
        bcs     .bad
        tst.l   40(a6)
        bne     .huff
        move.l  12(a6),d4
        sub.l   a2,d4
        cmp.l   d3,d4
        bcs     .bad
        COPYB   a2,a3,d3,d4
.copy   tst.w   d6
        beq     .fin
        subq.w  #1,d6
        lea     1068(a6),a5
        VALUE   a5
        move.l  d3,d5
        addq.l  #2,d5
        lea     2092(a6),a5
        VALUE   a5
        tst.w   d3
        beq.s   .same
        move.l  d3,d7
.same   move.l  a3,d4
        sub.l   24(a6),d4
        cmp.l   d7,d4
        bcs     .bad2
        move.l  20(a6),d4
        sub.l   a3,d4
        cmp.l   d5,d4
        bcs     .bad2
        move.l  a3,a4
        suba.l  d7,a4
        COPYB   a4,a3,d5,d4
        bra     .seq
.huff   tst.w   d3
        beq     .copy
        move.w  d3,d5
        subq.w  #1,d5
.h      NEED
        move.l  d0,d2
        swap    d2
        lsr.w   #4,d2
        and.w   #$ffe,d2
        move.b  (a2,d2.w),d3
        lsl.l   d3,d0
        sub.b   d3,d1
        move.b  1(a2,d2.w),(a3)+
        dbra    d5,.h
        bra     .copy
.bad2   bra     .bad
.fin    move.l  a3,16(a6)
        tst.l   40(a6)
        bne.s   .f2
        move.l  a2,8(a6)
.f2     move.l  d7,28(a6)
        moveq   #0,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts
