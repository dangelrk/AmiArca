; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Ronny Krueger
; calibration loops with known cycle counts (see calib.c)
        section code,code
        xdef    _loop_dbra
        xdef    _loop_mulu
        xdef    _loop_read
        xdef    _loop_write
        cnop    0,16
_loop_dbra:
        move.l  4(sp),d0
        cnop    0,16
.a      dbra    d0,.a
        rts
        cnop    0,16
_loop_mulu:
        move.l  4(sp),d0
        move.l  d2,-(sp)
        move.w  #$5555,d1
        cnop    0,16
.a      move.l  d1,d2
        mulu.w  d1,d2
        mulu.w  d1,d2
        mulu.w  d1,d2
        mulu.w  d1,d2
        dbra    d0,.a
        move.l  (sp)+,d2
        rts
        cnop    0,16
_loop_read:
        move.l  4(sp),a0
        move.l  8(sp),d0
        cnop    0,16
.a      move.l  (a0)+,d1
        move.l  (a0)+,d1
        move.l  (a0)+,d1
        move.l  (a0)+,d1
        dbra    d0,.a
        rts
        cnop    0,16
_loop_write:
        move.l  4(sp),a0
        move.l  8(sp),d0
        moveq   #0,d1
        cnop    0,16
.a      move.l  d1,(a0)+
        move.l  d1,(a0)+
        move.l  d1,(a0)+
        move.l  d1,(a0)+
        dbra    d0,.a
        rts
