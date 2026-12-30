/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 * alz4.c -- siehe alz4.h. Format: lz4_Block_format.md des LZ4-Projekts.
 */
#include <string.h>
#include "alz4.h"

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;     /* 32 Bit auf vbcc/m68k und allen Hosts */

/* Mischt beide Haelften; eine 16-Bit-Multiplikation genuegt */
static u16 hash(const u8 *p)
{
    u16 hi = (u16)((p[0] << 8) | p[1]), lo = (u16)((p[2] << 8) | p[3]);
    hi = (u16)((hi << 5) | (hi >> 11));
    return (u16)((u16)((u32)(u16)(hi ^ lo) * (u32)40503) >> (16 - ALZ4_HASHLOG));
}

static u8 *putlen(u8 *op, long l)
{
    while (l >= 255) { *op++ = 255; l -= 255; }
    *op++ = (u8)l;
    return op;
}

/* Sucht nur an geraden Positionen: kostet rund 2 Prozentpunkte Packrate,
 * erlaubt dem 68000 aber Langwortzugriffe. alz4_68k.s macht genau dasselbe. */
long alz4_pack(const u8 *src, long n, u8 *dst, long cap, u16 *tab)
{
    const u8 *ip = src + 2, *anchor = src, *end = src + n;
    u8 *op = dst, *oend = dst + cap;
    long lit;
    int step = 2, cnt = 64;

    memset(tab, 0, (size_t)ALZ4_WORKSIZE);
    if (n >= 14) {
        const u8 *mflimit = end - 12, *mlimit = end - 5;
        while (ip <= mflimit) {
            u16 h = hash(ip);
            const u8 *ref = src + tab[h];
            tab[h] = (u16)(ip - src);
            if (ref[0] == ip[0] && ref[1] == ip[1] && ref[2] == ip[2] && ref[3] == ip[3]) {
                const u8 *p = ip + 4, *m = ref + 4;
                u8 *token;
                long ml, q;
                u16 off = (u16)(ip - ref);
                while (p < mlimit && *p == *m) { p++; m++; }
                while (ip > anchor && ref > src && ip[-1] == ref[-1]) { ip--; ref--; }
                lit = ip - anchor;
                ml = (p - ip) - 4;
                if (lit + (lit >> 7) + (ml >> 7) + 12 > oend - op) return 0;
                token = op++;
                if (lit >= 15) { *token = 0xF0; op = putlen(op, lit - 15); }
                else *token = (u8)(lit << 4);
                memcpy(op, anchor, (size_t)lit); op += lit;
                *op++ = (u8)off; *op++ = (u8)(off >> 8);
                if (ml >= 15) { *token |= 15; op = putlen(op, ml - 15); }
                else *token |= (u8)ml;
                anchor = p;
                ip = src + ((p - src + 1) & ~1L);
                step = 2; cnt = 64;
                if (ip <= mflimit) {
                    q = (p - src - 2) & ~1L;
                    tab[hash(src + q)] = (u16)q;
                }
                continue;
            }
            ip += step;
            if (--cnt == 0) { cnt = 64; step += 2; }
        }
    }
    lit = end - anchor;
    if (lit + (lit >> 7) + 2 > oend - op) return 0;
    if (lit >= 15) { *op++ = 0xF0; op = putlen(op, lit - 15); }
    else *op++ = (u8)(lit << 4);
    memcpy(op, anchor, (size_t)lit);
    return (long)(op + lit - dst);
}

long alz4_unpack(const u8 *ip, long n, u8 *dst, long cap)
{
    const u8 *iend = ip + n;
    u8 *op = dst, *oend = dst + cap;

    for (;;) {
        u8 token, b;
        long l;
        const u8 *m;
        u16 off;
        if (ip >= iend) return -1;
        token = *ip++;
        l = token >> 4;
        if (l == 15) do { if (ip >= iend) return -1; b = *ip++; l += b; } while (b == 255);
        if (l > iend - ip || l > oend - op) return -1;
        if (l > 16) { memcpy(op, ip, (size_t)l); op += l; ip += l; }
        else while (l--) *op++ = *ip++;
        if (ip == iend) return (long)(op - dst);
        if (iend - ip < 2) return -1;
        off = (u16)(ip[0] | (ip[1] << 8)); ip += 2;
        if (off == 0 || off > op - dst) return -1;
        m = op - off;
        l = token & 15;
        if (l == 15) do { if (ip >= iend) return -1; b = *ip++; l += b; } while (b == 255);
        l += 4;
        if (l > oend - op) return -1;
        if (l > 24 && off >= l) { memcpy(op, m, (size_t)l); op += l; }
        else { u16 c = (u16)(l - 1); do *op++ = *m++; while (c--); }
    }
}
