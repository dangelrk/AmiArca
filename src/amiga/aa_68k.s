; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Ronny Krueger
;
; aa_68k.s -- LZ4-Block-Packer/-Entpacker und CRC32 fuer den 68000.
; Nur 68000-Befehle und gerade Wort-/Langwortzugriffe. Der Packer liefert
; exakt dieselben Bytes wie aa_lz4_pack_c() in src/core/lz4.c.
; Aufruf: C-Konvention von vbcc (alles auf dem Stack, Ergebnis in d0).

        section code,code
        xdef    _alz4_pack_68k
        xdef    _alz4_unpack_68k
        xdef    _crc32_68k

; \2 = \1 kopieren, \3.w = Laenge (< 65536), \4/\5 Hilfsregister.
; Bei gleicher Paritaet in Langwoertern.
COPY    macro
        cmpi.w  #16,\3
        bcs.s   .cb\@
        move.l  \1,\4
        move.l  \2,\5
        eor.w   \4,\5
        btst    #0,\5
        bne.s   .cb\@
        btst    #0,\4
        beq.s   .ca\@
        move.b  (\1)+,(\2)+
        subq.w  #1,\3
.ca\@   move.w  \3,\4
        lsr.w   #4,\4
        beq.s   .cr\@
        subq.w  #1,\4
.cl\@   move.l  (\1)+,(\2)+
        move.l  (\1)+,(\2)+
        move.l  (\1)+,(\2)+
        move.l  (\1)+,(\2)+
        dbra    \4,.cl\@
.cr\@   andi.w  #15,\3
.cb\@   move.w  \3,\4
        lsr.w   #3,\4
        beq.s   .cs\@
        subq.w  #1,\4
.c8\@   move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        move.b  (\1)+,(\2)+
        dbra    \4,.c8\@
.cs\@   andi.w  #7,\3
        beq.s   .ce\@
        subq.w  #1,\3
.c1\@   move.b  (\1)+,(\2)+
        dbra    \3,.c1\@
.ce\@
        endm

; Laengenbytes: d6.l nach (a5)+
PUTLEN  macro
.pl\@   cmpi.l  #255,d6
        bcs.s   .pe\@
        move.b  #255,(a5)+
        subi.l  #255,d6
        bra.s   .pl\@
.pe\@   move.b  d6,(a5)+
        endm

; long alz4_pack_68k(const UBYTE *src /*gerade*/, long n, UBYTE *dst,
;                    long cap, UWORD *work)
_alz4_pack_68k:
        movem.l d2-d7/a2-a6,-(sp)
        lea     -12(sp),sp              ; 0 Ende, 4 Ende-5, 8 Zielende
        move.l  60(sp),a3
        move.l  68(sp),a5
        move.l  76(sp),a2
        move.l  a2,a0
        moveq   #0,d0
        move.w  #1023,d1
.clr    move.l  d0,(a0)+
        move.l  d0,(a0)+
        move.l  d0,(a0)+
        move.l  d0,(a0)+
        dbra    d1,.clr
        move.l  a5,d1
        add.l   72(sp),d1
        move.l  d1,8(sp)
        move.l  a3,d0
        add.l   64(sp),d0
        move.l  d0,(sp)
        move.l  d0,d1
        subq.l  #5,d1
        move.l  d1,4(sp)
        moveq   #12,d1
        sub.l   d1,d0
        move.l  d0,a4                   ; letzte Suchposition
        move.l  a3,a6                   ; Anfang der Literale
        move.l  a3,a0
        addq.l  #2,a0
        moveq   #2,d4
        moveq   #2,d6
        moveq   #64,d5
        move.w  #40503,d7
        moveq   #0,d3
        cmpa.l  a4,a0
        bhi     .tail
.loop   move.l  (a0),d0
        move.w  (a0),d2
        rol.w   #5,d2
        eor.w   d0,d2
        mulu.w  d7,d2
        lsr.w   #2,d2
        andi.w  #$3ffe,d2
        move.w  (a2,d2.w),d3
        move.w  d4,(a2,d2.w)
        cmp.l   (a3,d3.l),d0
        beq.s   .match
        adda.w  d6,a0
        add.w   d6,d4
        subq.w  #1,d5
        beq.s   .bump
.next   cmpa.l  a4,a0
        bls.s   .loop
        bra     .tail
.bump   addq.w  #2,d6
        moveq   #64,d5
        bra.s   .next

.match  lea     (a3,d3.l),a1
        move.w  d4,d1
        sub.w   d3,d1                   ; Abstand
        move.l  a0,d2
        addq.l  #4,a0
        addq.l  #4,a1
        move.l  4(sp),d0
        sub.l   a0,d0
        move.w  d0,d4
        lsr.w   #1,d4
        subq.w  #1,d4
.fw     cmpm.w  (a0)+,(a1)+
        dbne    d4,.fw
        bne.s   .neq
        btst    #0,d0
        beq.s   .fd
        cmpm.b  (a0)+,(a1)+
        beq.s   .fd
        subq.l  #1,a0
        bra.s   .fd
.neq    subq.l  #2,a0
        subq.l  #2,a1
        cmpm.b  (a0)+,(a1)+
        beq.s   .fd
        subq.l  #1,a0
.fd     move.l  a0,d0                   ; Ende der Uebereinstimmung
        move.l  d2,a0
        lea     (a3,d3.l),a1
.back   cmpa.l  a6,a0
        bls.s   .bd
        cmpa.l  a3,a1
        bls.s   .bd
        move.b  -(a0),d4
        cmp.b   -(a1),d4
        beq.s   .back
        addq.l  #1,a0
.bd     move.l  d0,d3
        sub.l   a0,d3
        subq.l  #4,d3                   ; Laenge - 4
        move.l  a0,d2
        sub.l   a6,d2                   ; Literale
        move.l  a5,d4
        add.l   d2,d4
        move.l  d2,d5
        lsr.l   #7,d5
        add.l   d5,d4
        move.l  d3,d5
        lsr.l   #7,d5
        add.l   d5,d4
        moveq   #12,d5
        add.l   d5,d4
        cmp.l   8(sp),d4
        bhi     .fail
        move.l  a5,a1                   ; Token
        addq.l  #1,a5
        moveq   #15,d4
        cmp.l   d4,d2
        bcs.s   .ls
        move.b  #$f0,d5
        move.l  d2,d6
        sub.l   d4,d6
        PUTLEN
        bra.s   .lc
.ls     move.b  d2,d5
        lsl.b   #4,d5
.lc     COPY    a6,a5,d2,d4,d6
        move.b  d1,(a5)+
        lsr.w   #8,d1
        move.b  d1,(a5)+
        moveq   #15,d4
        cmp.l   d4,d3
        bcs.s   .ms
        or.b    d4,d5
        move.l  d3,d6
        sub.l   d4,d6
        PUTLEN
        bra.s   .mt
.ms     or.b    d3,d5
.mt     move.b  d5,(a1)
        move.l  d0,a6
        addq.l  #1,d0
        bclr    #0,d0
        move.l  d0,a0
        moveq   #2,d6
        moveq   #64,d5
        moveq   #0,d3
        cmpa.l  a4,a0
        bhi.s   .tail
        move.l  a0,d4
        sub.l   a3,d4
        move.l  a6,d0
        subq.l  #2,d0
        bclr    #0,d0
        move.l  d0,a1
        move.w  (a1),d2
        rol.w   #5,d2
        move.w  2(a1),d1
        eor.w   d1,d2
        mulu.w  d7,d2
        lsr.w   #2,d2
        andi.w  #$3ffe,d2
        sub.l   a3,d0
        move.w  d0,(a2,d2.w)
        bra     .loop

.tail   move.l  (sp),d2
        sub.l   a6,d2
        move.l  a5,d4
        add.l   d2,d4
        move.l  d2,d5
        lsr.l   #7,d5
        add.l   d5,d4
        addq.l  #2,d4
        cmp.l   8(sp),d4
        bhi     .fail
        moveq   #15,d4
        cmp.l   d4,d2
        bcs.s   .ts
        move.b  #$f0,(a5)+
        move.l  d2,d6
        sub.l   d4,d6
        PUTLEN
        bra.s   .tc
.ts     move.b  d2,d5
        lsl.b   #4,d5
        move.b  d5,(a5)+
.tc     COPY    a6,a5,d2,d4,d6
        move.l  a5,d0
        sub.l   68(sp),d0
.exit   lea     12(sp),sp
        movem.l (sp)+,d2-d7/a2-a6
        rts
.fail   moveq   #0,d0
        bra.s   .exit

; long alz4_unpack_68k(const UBYTE *src, long n, UBYTE *dst, long cap)
_alz4_unpack_68k:
        movem.l d2-d5/a2-a5,-(sp)
        move.l  36(sp),a0
        move.l  40(sp),d0
        move.l  44(sp),a1
        cmpi.l  #65535,d0
        bhi     .err
        lea     (a0,d0.l),a2
        move.l  a1,a4
        move.l  a1,a3
        adda.l  48(sp),a3
.loop   cmpa.l  a2,a0
        bcc     .err
        moveq   #0,d0
        move.b  (a0)+,d0
        move.l  d0,d1
        lsr.w   #4,d1
        beq     .nolit
        cmpi.w  #15,d1
        bne.s   .l1
.lx     cmpa.l  a2,a0
        bcc     .err
        moveq   #0,d2
        move.b  (a0)+,d2
        add.l   d2,d1
        addq.b  #1,d2
        beq.s   .lx
.l1     move.l  a2,d2
        sub.l   a0,d2
        cmp.l   d2,d1
        bhi     .err
        move.l  a3,d2
        sub.l   a1,d2
        cmp.l   d2,d1
        bhi     .err
        COPY    a0,a1,d1,d2,d3
.nolit  cmpa.l  a2,a0
        beq     .done
        move.l  a2,d2
        sub.l   a0,d2
        subq.l  #2,d2
        bmi     .err
        moveq   #0,d2
        move.b  1(a0),d2
        lsl.w   #8,d2
        move.b  (a0),d2
        beq     .chk0
.ofs    addq.l  #2,a0
        move.l  a1,d3
        sub.l   a4,d3
        cmp.l   d3,d2
        bhi     .err
        move.l  a1,a5
        suba.l  d2,a5
        moveq   #15,d1
        and.w   d0,d1
        cmpi.w  #15,d1
        bne.s   .m1
.mx     cmpa.l  a2,a0
        bcc     .err
        moveq   #0,d3
        move.b  (a0)+,d3
        add.l   d3,d1
        addq.b  #1,d3
        beq.s   .mx
.m1     addq.l  #4,d1
        move.l  a3,d3
        sub.l   a1,d3
        cmp.l   d3,d1
        bhi     .err
        cmpi.w  #4,d2
        bcs.s   .bytes
        COPY    a5,a1,d1,d3,d4
        bra     .loop
.bytes  subq.w  #1,d1
.by     move.b  (a5)+,(a1)+
        dbra    d1,.by
        bra     .loop
.chk0   tst.w   d2
        bne     .ofs
.err    moveq   #-1,d0
        bra.s   .ex
.done   move.l  a1,d0
        sub.l   a4,d0
.ex     movem.l (sp)+,d2-d5/a2-a5
        rts

; ULONG crc32_68k(ULONG crc, const UWORD *p /*gerade*/, long woerter, ULONG *tab)
; crc und Tabellen sind bytegedreht, zwei Tabellen zu 256 Langwoertern.
CRCW    macro
        swap    d0
        move.w  (a0)+,d1
        eor.w   d0,d1
        clr.w   d0
        moveq   #0,d2
        move.b  d1,d2
        add.w   d2,d2
        add.w   d2,d2
        move.l  (a2,d2.w),d3
        eor.l   d3,d0
        andi.w  #$ff00,d1
        lsr.w   #6,d1
        move.l  (a1,d1.w),d3
        eor.l   d3,d0
        endm
_crc32_68k:
        movem.l d2-d5/a2,-(sp)
        move.l  24(sp),d0
        move.l  28(sp),a0
        move.l  32(sp),d4
        move.l  36(sp),a1
        lea     1024(a1),a2
        move.l  d4,d5
        lsr.l   #3,d5
        beq     .rest
        subq.w  #1,d5
.c8     CRCW
        CRCW
        CRCW
        CRCW
        CRCW
        CRCW
        CRCW
        CRCW
        dbra    d5,.c8
.rest   andi.w  #7,d4
        beq.s   .cend
        subq.w  #1,d4
.c1     CRCW
        dbra    d4,.c1
.cend   movem.l (sp)+,d2-d5/a2
        rts
