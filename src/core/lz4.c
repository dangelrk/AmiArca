/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * lz4.c -- eigener Packer und Entpacker fuer das LZ4-Blockformat
 * (Beschreibung: lz4_Block_format.md des LZ4-Projekts). Nur Byte-Zugriffe,
 * auf allen Plattformen dieselben Ausgabebytes. Bloecke bis 65536 Byte.
 * Die Assembler-Fassungen fuer den Amiga stehen in src/amiga/aa_68k.s.
 */
#include "core.h"
#include "lz4.h"

typedef aa_u8  u8;
typedef aa_u16 u16;
typedef aa_u32 u32;

#define HASHLOG  AA_LZ4_HASHLOG
#define FASTWORK AA_LZ4_FASTWORK

/* Mischt beide Haelften; eine 16-Bit-Multiplikation genuegt */
static u16 hash(const u8 *p)
{
    u16 hi = (u16)((p[0] << 8) | p[1]), lo = (u16)((p[2] << 8) | p[3]);
    hi = (u16)((hi << 5) | (hi >> 11));
    return (u16)((u16)((u32)(u16)(hi ^ lo) * (u32)40503) >> (16 - HASHLOG));
}

static u8 *putlen(u8 *op, long l)
{
    while (l >= 255) { *op++ = 255; l -= 255; }
    *op++ = (u8)l;
    return op;
}

/* Sucht nur an geraden Positionen: kostet rund 2 Prozentpunkte Packrate,
 * erlaubt dem 68000 aber Langwortzugriffe. aa_68k.s macht genau dasselbe. */
long aa_lz4_pack_c(const u8 *src, long n, u8 *dst, long cap, u16 *tab)
{
    const u8 *ip = src + 2, *anchor = src, *end = src + n;
    u8 *op = dst, *oend = dst + cap;
    long lit;
    int step = 2, cnt = 64;

    memset(tab, 0, (size_t)FASTWORK);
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

long aa_lz4_unpack_c(const u8 *ip, long n, u8 *dst, long cap)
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

/* ---- gruendliche Stufe: Hashketten, an jeder Position ------------------- */
#define NIL 0xFFFFu     /* Position 65535 kann nie Anfang einer Folge sein */

struct best { const u8 *m; long len; };

/* Traegt alle Positionen bis to-1 ein. Der Hash ist derselbe wie in hash(), aber die vier
 * Bytes werden mitgefuehrt; vbcc bettet Funktionen nicht ein. */
static void hc_insert(const u8 *src, u16 *head, u16 *chain, long to)
{
    const u8 *p = src;
    u32 v = ((u32)p[0] << 16) | ((u32)p[1] << 8) | p[2];
    u16 *e = chain + to, *h, x, i = 0;
    p += 3;
    while (chain < e) {
        v = (v << 8) | *p++;
        x = (u16)(v >> 16);
        x = (u16)((x << 5) | (x >> 11));
        x ^= (u16)v;
        h = head + ((u16)((u32)x * (u32)(u16)40503) >> (16 - HASHLOG));
        *chain++ = *h;
        *h = i++;
    }
}

/* Laengste Folge fuer Position i, wenn sie laenger ist als b->len. Position i
 * ist schon eingetragen; chain[i] ist ihr Vorgaenger mit gleichem Hash. */
static int hc_find(const u8 *src, long i, const u8 *mlimit, const u16 *chain, int depth, struct best *b)
{
    const u8 *ip = src + i;
    u16 c = chain[i];
    long len = b->len;
    int hit = 0;
    u8 want = ip[len];
    while (c != NIL) {
        const u8 *m = src + c;
        /* erst das Byte pruefen, das eine Verbesserung ausmachen wuerde */
        if (m[len] == want && m[0] == ip[0] && m[1] == ip[1] && m[2] == ip[2] && m[3] == ip[3]) {
            const u8 *p = ip + 4, *q = m + 4;
            while (p < mlimit && *p == *q) { p++; q++; }
            if (p - ip > len) {
                len = (long)(p - ip);
                b->m = m;
                hit = 1;
                if (p >= mlimit) break;
                want = ip[len];
            }
        }
        if (--depth == 0) break;
        c = chain[c];
    }
    b->len = len;
    return hit;
}

long aa_lz4_pack_hc(const u8 *src, long n, u8 *dst, long cap, u16 *work, int depth)
{
    u16 *head = work, *chain = work + (1L << HASHLOG);
    const u8 *end = src + n, *mlimit = end - 5;
    u8 *op = dst, *oend = dst + cap;
    long i = 0, anchor = 0, last = n - 12, lit;

    /* chain[i] zeigt nur zurueck, darum darf gleich alles eingetragen werden */
    memset(head, 0xFF, (size_t)FASTWORK);
    if (last >= 0) hc_insert(src, head, chain, last + 1);
    while (i <= last) {
        struct best b;
        const u8 *ip, *m;
        u8 *token;
        long ml;
        u16 off;
        b.len = 3;
        if (chain[i] == NIL || !hc_find(src, i, mlimit, chain, depth, &b)) { i++; continue; }
        /* lohnt es sich, eine Stelle spaeter anzufangen? */
        while (i < last && i + 1 + b.len + 1 < n - 5) {
            if (!hc_find(src, i + 1, mlimit, chain, depth, &b)) break;
            i++;
        }
        ip = src + i; m = b.m;
        off = (u16)(ip - m);
        while (i > anchor && m > src && ip[-1] == m[-1]) { ip--; m--; i--; b.len++; }
        lit = i - anchor;
        ml = b.len - 4;
        if (lit + (lit >> 7) + (ml >> 7) + 12 > oend - op) return 0;
        token = op++;
        if (lit >= 15) { *token = 0xF0; op = putlen(op, lit - 15); }
        else *token = (u8)(lit << 4);
        memcpy(op, src + anchor, (size_t)lit); op += lit;
        *op++ = (u8)off; *op++ = (u8)(off >> 8);
        if (ml >= 15) { *token |= 15; op = putlen(op, ml - 15); }
        else *token |= (u8)ml;
        i += b.len;
        anchor = i;
    }
    lit = n - anchor;
    if (lit + (lit >> 7) + 2 > oend - op) return 0;
    if (lit >= 15) { *op++ = 0xF0; op = putlen(op, lit - 15); }
    else *op++ = (u8)(lit << 4);
    memcpy(op, src + anchor, (size_t)lit);
    return (long)(op + lit - dst);
}
