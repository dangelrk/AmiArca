/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * mid.h -- prototype of a method between LZ4 and Deflate, see mid.c. Not in the program.
 */
#ifndef MID_H
#define MID_H
typedef unsigned char u8; typedef unsigned short u16;
#ifdef AMIGA
typedef unsigned long u32;
#else
typedef unsigned int u32;
#endif
#define MID_HB 13
#define MID_SEQS 4096
/* The assembler (mid_68k.s) knows the layout of these structures. */
struct mid_val { u16 v, s; };                   /* value, class * 8 */
struct mid_ent { u32 delta; u16 len, cnt; };    /* value + delta = code and extra bits, len together */
struct mid_work {
    const u8 *ip, *a, *end, *last, *src;        /*  0  4  8 12 16  state of the search */
    struct mid_val *q, *qend;                   /* 20 24 */
    u32 rep;                                    /* 28 */
    long depth, nlit;                           /* 32 36 */
    u16 *chainbase; const u8 *cls;              /* 40 44 */
    u8 *op, *lp;                                /* 48 52  bit stream, literals or 0 */
    const u8 *start;                            /* 56  of the block; src = of the part */
    struct mid_ent e[3][34];                    /* 60 332 604 */
    struct mid_ent le[256];                     /* 876 */
    struct mid_val seq[MID_SEQS * 3];
    u16 order[256], parent[512], cnt[256], code[256]; u32 weight[512];
    u8 len[256];
    u16 head[1 << MID_HB], chain[65536];
};
/* packed length, 0 = not smaller than cap. n <= 65536, src and dst even. level = positions
 * to try, + 256: Huffman codes for the literals, too */
long mid_pack(const u8 *src, long n, u8 *dst, long cap, struct mid_work *w, int level);
struct mid_un {
    const u8 *bp, *be, *ip, *iend;              /*  0  4  8 12  bit stream, literals */
    u8 *op, *oend, *dst;                        /* 16 20 24 */
    u32 rep;                                    /* 28 */
    long nq, tail, full;                        /* 32 36 40 */
    u32 t[3][256];                              /* 44  value << 16 | extra bits << 8 | 128 if any | length */
    u8 tl[4096];                                /* 3116  length, value */
};
#define MID_UNWORK ((long)sizeof(struct mid_un))
long mid_unpack(const u8 *src, long n, u8 *dst, long cap, void *work);  /* length or -1 */
#ifdef MIDASM
void mid_enter_68k(const u8 *src, u16 *head, u16 *chain, long to);
void mid_search_68k(struct mid_work *w);
void mid_emit_68k(struct mid_work *w, struct mid_val *end, long tail);
long mid_part_68k(struct mid_un *u);
#endif
#endif
