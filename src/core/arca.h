/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 */
#ifndef AA_ARCA_H
#define AA_ARCA_H
#define ARCA_HASHBITS 13
#define ARCA_SEQS 4096
/* The assembler (arca_68k.s) knows the layout of these structures. */
struct arca_val { aa_u16 v, s; };                   /* value, class * 8 */
struct arca_ent { aa_u32 delta; aa_u16 len, cnt; };    /* value + delta = code and extra bits, len together */
struct arca_work {
    const aa_u8 *ip, *a, *end, *last, *src;        /*  0  4  8 12 16  state of the search */
    struct arca_val *q, *qend;                   /* 20 24 */
    aa_u32 rep;                                    /* 28 */
    long depth, nlit;                           /* 32 36 */
    aa_u16 *chainbase; const aa_u8 *cls;              /* 40 44 */
    aa_u8 *op, *lp;                                /* 48 52  bit stream, literals or 0 */
    const aa_u8 *start;                            /* 56  of the block; src = of the part */
    struct arca_ent e[3][34];                    /* 60 332 604 */
    struct arca_ent le[256];                     /* 876 */
    struct arca_val seq[ARCA_SEQS * 3];
    aa_u16 order[256], parent[512], cnt[256], code[256]; aa_u32 weight[512];
    aa_u8 len[256];
    aa_u16 head[1 << ARCA_HASHBITS], chain[65536];         /* chain: only one entry per byte of the block is allocated */
};
/* level 0 fast, 1 normal, 2 best. Pack: length, or 0 if cap is too small; dst and work even.
 * Unpack: length, -1 = damaged, AA_UNPACK_OTHER; src and work even. */
long aa_arca_work(long blocksize);
long aa_arca_pack(const aa_u8 *src, long n, aa_u8 *dst, long cap, void *work, int level);
struct arca_un {
    const aa_u8 *bp, *be, *ip, *iend;              /*  0  4  8 12  bit stream, literals */
    aa_u8 *op, *oend, *dst;                        /* 16 20 24 */
    aa_u32 rep;                                    /* 28 */
    long nq, tail, full;                        /* 32 36 40 */
    aa_u32 t[3][256];                              /* 44  value << 16 | extra bits << 8 | 128 if any | length */
    aa_u8 tl[4096];                                /* 3116  length, value */
};
#define ARCA_UNWORK ((long)sizeof(struct arca_un))
long aa_arca_unpack(const aa_u8 *src, long n, aa_u8 *dst, long cap, void *work);
#ifdef AMIGA
void arca_enter_68k(const aa_u8 *src, aa_u16 *head, aa_u16 *chain, long to);
void arca_search_68k(struct arca_work *w);
void arca_emit_68k(struct arca_work *w, struct arca_val *end, long tail);
long arca_part_68k(struct arca_un *u);
#endif
#endif
