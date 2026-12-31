/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * arca.c -- method "arca": LZ77 with Huffman codes for lengths and distances, and in the
 * level "best" for the literals, too. The format is described in docs/archive-format.md,
 * section 4a. The same output bytes on all platforms; blocks up to 65536 bytes.
 * The inner loops have assembler versions for the Amiga in src/amiga/arca_68k.s.
 */
#include <stddef.h>
#include "core.h"
#include "arca.h"

typedef aa_u8  u8;
typedef aa_u16 u16;
typedef aa_u32 u32;

#define NSYM 34         /* entries in the archive */
#define USED 32         /* the last two have no meaning */
#define LIM  8          /* longest code of the three alphabets */
#define LLIM 11         /* ... of the literals */
#define NIL  0xFFFFu

/* ---- Huffman ---------------------------------------------------------------------- */
static void lengths(const u16 *cnt, int n, int lim, u8 *len, struct arca_work *w)
{
    u16 *o = w->order, *par = w->parent, num[34];
    u32 *wt = w->weight, total;
    int k = 0, i, j, gap, a, b, m;
    memset(len, 0, (size_t)n);
    for (i = 0; i < n; i++) if (cnt[i]) o[k++] = (u16)i;
    if (k == 0) return;
    if (k == 1) { len[o[0]] = 1; return; }
    for (gap = k > 40 ? 40 : k > 13 ? 13 : 4; gap; gap = gap == 40 ? 13 : gap == 13 ? 4 : gap == 4 ? 1 : 0)
        for (i = gap; i < k; i++) {
            u16 t = o[i], c = cnt[t];
            for (j = i; j >= gap && cnt[o[j - gap]] > c; j -= gap) o[j] = o[j - gap];
            o[j] = t;
        }
    for (i = 0; i < k; i++) wt[i] = cnt[o[i]];
    a = 0; b = k; m = k;
    while (m < 2 * k - 1) {
        wt[m] = 0;
        for (i = 0; i < 2; i++) {
            j = a < k && (b >= m || wt[a] <= wt[b]) ? a++ : b++;
            wt[m] += wt[j]; par[j] = (u16)m;
        }
        m++;
    }
    memset(num, 0, sizeof num);
    par[m - 1] = 0;             /* from here on: depth */
    for (i = m - 2; i >= 0; i--) {
        par[i] = (u16)(par[par[i]] + 1);
        if (i < k) num[par[i] > lim ? lim : par[i]]++;
    }
    for (total = 0, i = 1; i <= lim; i++) total += (u32)num[i] << (lim - i);
    while (total > 1u << lim) {
        num[lim]--;
        for (i = lim - 1; !num[i]; i--) ;
        num[i]--; num[i + 1] = (u16)(num[i + 1] + 2);
        total--;
    }
    for (i = 1, j = k; i <= lim; i++) for (a = num[i]; a; a--) len[o[--j]] = (u8)i;
}
static void codes(const u8 *len, int n, u16 *code)
{
    u16 next[17], num[17], c = 0;
    int i;
    memset(num, 0, sizeof num);
    for (i = 0; i < n; i++) num[len[i]]++;
    num[0] = 0;
    for (i = 1; i < 17; i++) next[i] = c = (u16)((c + num[i - 1]) << 1);
    for (i = 0; i < n; i++) if (len[i]) code[i] = next[len[i]]++;
}
/* Table for the next lim bits; 0 = not a complete code. A single symbol gets everything. */
static int table(const u8 *len, int n, int lim, struct arca_un *u, int which)
{
    long at = 0, size = 1L << lim, k;
    int l, i, syms = 0, one = 0;
    u32 *t = which < 3 ? u->t[which] : 0;
    u8 *b = u->tl;
    for (i = 0; i < n; i++) if (len[i]) { if (len[i] > lim || (t && i >= USED)) return 0; syms++; one = i; }
    for (l = 1; l <= lim; l++)
        for (i = 0; i < n; i++) if (len[i] == l || (syms < 2 && i == one && l == 1)) {
            k = syms < 2 ? size : 1L << (lim - l);
            if (at + k > size) return 0;
            at += k;
            if (t) {
                int x = i < 4 ? 0 : (i >> 1) - 1;
                u32 v = (u32)(i < 4 ? i : (2 | (i & 1)) << x) << 16 | (u32)(x << 8) | (x ? 128u : 0) | (u32)l;
                while (k--) *t++ = v;
            } else while (k--) { *b++ = (u8)l; *b++ = (u8)i; }
        }
    return at == size;
}

/* ---- classes ---------------------------------------------------------------------- */
static u8 cls[512];
static void cls_init(void)
{
    int v, b;
    for (v = 0; v < 512; v++) { for (b = 0; v >> b > 3; b++) { } cls[v] = (u8)(v < 4 ? v : 2 * b + (v >> b)); }
}
#define CLASS(v) ((v) < 256 ? cls[v] : cls[(v) >> 7] + 14)
#define XBITS(i) ((i) < 4 ? 0 : ((i) >> 1) - 1)
#define BASE(i) ((i) < 4 ? (u32)(i) : (u32)(2 | ((i) & 1)) << XBITS(i))

/* ---- one part --------------------------------------------------------------------------- */
static u8 *nibbles(u8 *d, const u8 *len, int n) { while (n > 0) { *d++ = (u8)(len[0] << 4 | (n > 1 ? len[1] : 0)); len += 2; n -= 2; } return d; }

/* lengths and codes of one alphabet; bits needed */
static u32 alphabet(struct arca_work *w, struct arca_ent *e, int n, int lim)
{
    u32 sum = 0;
    int i;
    for (i = 0; i < n; i++) w->cnt[i] = e[i].cnt;
    lengths(w->cnt, n, lim, w->len, w);
    codes(w->len, n, w->code);
    for (i = 0; i < n; i++) {
        int x = n == 256 ? 0 : XBITS(i);
        if (!w->cnt[i]) continue;
        e[i].len = (u16)(w->len[i] + x);
        e[i].delta = ((u32)w->code[i] << x) - (n == 256 ? 0 : BASE(i));
        sum += (u32)w->cnt[i] * e[i].len;
    }
    return sum;
}

#ifndef AMIGA
#define PUT(c, l) do { u32 c_ = (c); int l_ = (l); \
    if (l_ > 16) { l_ -= 16; v = v << l_ | c_ >> 16; nb += l_; OUT c_ &= 0xFFFF; l_ = 16; } \
    v = v << l_ | c_; nb += l_; OUT } while (0)
#define OUT if (nb >= 16) { nb -= 16; op[0] = (u8)(v >> (nb + 8)); op[1] = (u8)(v >> nb); op += 2; }
static void emit(struct arca_work *w, struct arca_val *end, long tail)
{
    u8 *op = w->op, *lp = w->lp;
    const u8 *a = w->src;
    struct arca_val *q;
    u32 v = 0;
    int nb = 0, k;
    long l;
#define VAL(k) PUT(q[k].v + w->e[k][q[k].s >> 3].delta, w->e[k][q[k].s >> 3].len)
#define LITS while (l--) { if (lp) *lp++ = *a++; else { k = *a++; PUT(w->le[k].delta, w->le[k].len); } }
    for (q = w->seq; q < end; q += 3) {
        VAL(0);
        l = q[0].v; LITS
        VAL(1); VAL(2);
        a += q[1].v + 2L;
    }
    l = tail; LITS
    v <<= 16 - nb; put16(op, (u16)v); put16(op + 2, 0);
}
#else
#define emit arca_emit_68k
#endif

static u8 *part(u8 *op, u8 *oend, struct arca_work *w, long tail, int full)
{
    struct arca_val *q = w->q;
    long nlit = w->nlit, size, words, k;
    u32 sum = 0;
    u8 *h = op;
    if (oend - op < 58) return 0;
    op += 6;
    for (k = 0; k < 3; k++) { sum += alphabet(w, w->e[k], NSYM, LIM); op = nibbles(op, w->len, NSYM); }
    *op++ = 0;
    if (full) {         /* do the literals gain from it? */
        struct arca_val *s;
        const u8 *a = w->src, *e;
        u32 x;
        for (k = 0; k < 256; k++) w->le[k].cnt = 0;
        for (s = w->seq; s < q; s += 3) { for (e = a + s[0].v; a < e; a++) w->le[*a].cnt++; a += s[1].v + 2L; }
        for (e = a + tail; a < e; a++) w->le[*a].cnt++;
        x = alphabet(w, w->le, 256, LLIM);
        if ((long)(x / 8) + 128 + nlit / 32 < nlit) sum += x; else full = 0;
    }
    words = (long)(sum / 16) + 2;
    size = 58 + (full ? 128 : (nlit + 1) & ~1L) + words * 2;
    if (size > oend - h) return 0;
    put16(h, (u16)((q - w->seq) / 3 | (full ? 0x8000 : 0)));
    put16(h + 2, (u16)words);
    put16(h + 4, (u16)tail);
    if (full) op = nibbles(op, w->len, 256);
    w->op = op;
    w->lp = full ? 0 : op + words * 2;
    if (!full && (nlit & 1)) h[size - 1] = 0;
    emit(w, q, tail);
    return h + size;
}

/* ---- search ------------------------------------------------------------------------------ */
#ifndef AMIGA
static void enter(const u8 *p, u16 *head, u16 *chain, long to)
{
    u16 x, i = 0, *e = chain + to, *h;
    x = (u16)(p[0] << 5 ^ p[1]);
    p += 2;
    while (chain < e) {
        x = (u16)((x << 5 ^ *p++) & ((1 << ARCA_HASHBITS) - 1));
        h = head + x;
        *chain++ = *h; *h = i++;
    }
}
static long same(const u8 *a, const u8 *b, const u8 *e) { const u8 *s = b; while (b < e && *a == *b) { a++; b++; } return (long)(b - s); }

/* fills seq from q on until qend or the end of the data */
static void search(struct arca_work *w)
{
    const u8 *ip = w->ip, *a = w->a, *end = w->end;
    while (ip <= w->last && w->q < w->qend) {
        long len = 0, i = (long)(ip - w->start), k, l;
        long dist = 0, rep = (long)w->rep;
        u16 c = w->chain[i];
        if (ip[0] == ip[-rep] && ip[1] == ip[1 - rep]) { len = 2 + same(ip + 2 - rep, ip + 2, end); dist = rep; }
        k = len ? len + 1 : 2;
        if (c != NIL && ip + k < end) {
            int depth = (int)w->depth;
            for (;;) {
                const u8 *m = w->start + c;
                if (m[k] == ip[k]) {
                    l = same(m, ip, end);
                    if (l > k && (l > 3 || ip - m < 2048)) { len = k = l; dist = (long)(ip - m); if (ip + k >= end) break; }
                }
                if (--depth == 0 || (c = w->chain[c]) == NIL) break;
            }
        }
        if (!dist) { ip++; continue; }
        while (ip > a && ip - w->start > dist && ip[-1] == ip[-1 - dist]) { ip--; len++; }
        l = (long)(ip - a); w->nlit += l;
        for (k = 0; k < 3; k++) {
            u16 v = (u16)(k == 0 ? l : k == 1 ? len - 2 : dist == rep ? 0 : dist);
            int s = CLASS(v);
            w->q->v = v; w->q->s = (u16)(s * 8); w->q++;
            w->e[k][s].cnt++;
        }
        w->rep = (u32)dist;
        ip += len; a = ip;
    }
    w->ip = ip; w->a = a;
}
#else
/* the assembler relies on these */
#define AT(name, s, f, o) typedef char name[offsetof(struct s, f) == (o) ? 1 : -1]
AT(at_e, arca_work, e, 60); AT(at_le, arca_work, le, 876); AT(at_seq, arca_work, seq, 2924);
AT(at_start, arca_work, start, 56); AT(at_full, arca_un, full, 40); AT(at_t, arca_un, t, 44); AT(at_tl, arca_un, tl, 3116);
#define enter arca_enter_68k
#define search arca_search_68k
#endif

long aa_arca_work(long bs) { return (long)offsetof(struct arca_work, chain) + bs * 2; }

long aa_arca_pack(const u8 *src, long n, u8 *dst, long cap, void *work, int level)
{
    struct arca_work *w = work;
    u8 *op = dst, *oend = dst + cap;
    int k, i;

    if (n < 8 || n > 65536) return 0;
    if (!cls[1]) cls_init();
    memset(w->head, 0xFF, sizeof w->head);
    enter(src, w->head, w->chain, n - 2);
    w->start = w->a = w->src = src; w->ip = src + 1; w->end = src + n; w->last = w->end - 4;
    w->rep = 1; w->depth = level > 0 ? 4 : 1; w->chainbase = w->chain; w->cls = cls;
    do {
        w->q = w->seq; w->qend = w->seq + ARCA_SEQS * 3; w->nlit = 0; w->src = w->a;
        for (k = 0; k < 3; k++) for (i = 0; i < NSYM; i++) w->e[k][i].cnt = 0;
        search(w);
        k = w->q < w->qend;                     /* everything done? */
        if (k) { w->nlit += w->end - w->a; if (w->end - w->a > 65535) return 0; }
        if (!(op = part(op, oend, w, k ? (long)(w->end - w->a) : 0, level > 1))) return 0;
    } while (!k && w->a < w->end);
    return (long)(op - dst);
}

/* ---- unpacking ------------------------------------------------------------------------------ */
static const u8 *unnibble(const u8 *s, u8 *len, int n) { while (n > 0) { *len++ = *s >> 4; *len++ = *s++ & 15; n -= 2; } return s; }

#ifndef AMIGA
#define NEED if (nb < 16) { if (bp >= u->be) return -1; v |= (u32)(bp[0] << 8 | bp[1]) << (16 - nb); bp += 2; nb += 16; }
#define VALUE(k, r) { u32 e_; int k_; NEED e_ = u->t[k][v >> (32 - LIM)]; k_ = (int)(e_ & 127); v <<= k_; nb -= k_; r = e_ >> 16; \
    if (e_ & 128) { k_ = (int)(e_ >> 8 & 127); NEED r += v >> (32 - k_); v <<= k_; nb -= k_; } }
static long unpart(struct arca_un *u)
{
    const u8 *bp = u->bp, *ip = u->ip, *m;
    u8 *op = u->op;
    u32 v = 0, r, d, rep = u->rep;
    int nb = 0;
    long nq = u->nq;
    for (;;) {
        if (nq) VALUE(0, r) else r = (u32)u->tail;
        if ((long)r > u->oend - op) return -1;
        if (u->full) while (r--) {
            const u8 *e;
            NEED e = u->tl + 2 * (v >> (32 - LLIM));
            v <<= e[0]; nb -= e[0]; *op++ = e[1];
        } else {
            if ((long)r > u->iend - ip) return -1;
            while (r--) *op++ = *ip++;
        }
        if (!nq--) break;
        VALUE(1, r)
        VALUE(2, d) if (d) rep = d;
        r += 2;
        if ((long)rep > op - u->dst || (long)r > u->oend - op) return -1;
        m = op - rep;
        do *op++ = *m++; while (--r);
    }
    u->op = op; u->ip = ip; u->rep = rep;
    return 0;
}
#else
#define unpart arca_part_68k
#endif

long aa_arca_unpack(const u8 *ip, long n, u8 *dst, long cap, void *work)
{
    struct arca_un *u = work;
    const u8 *iend = ip + n;
    u8 len[256];
    int k;
    if (cap > 65536) return -1;
    u->op = u->dst = dst; u->oend = dst + cap; u->iend = iend; u->rep = 1;
    while (ip < iend) {
        long words;
        if (iend - ip < 58) return -1;
        u->nq = ip[0] << 8 | ip[1]; u->full = u->nq & 0x8000; u->nq &= 0x7FFF;
        if (u->nq > ARCA_SEQS) return -1;
        words = 2 * ((long)ip[2] << 8 | ip[3]);
        u->tail = (long)ip[4] << 8 | ip[5];
        ip += 6;
        for (k = 0; k < 3; k++) { ip = unnibble(ip, len, NSYM); if (!table(len, NSYM, LIM, u, k)) return -1; }
        if (*ip++) return AA_UNPACK_OTHER;      /* a later extension */
        if (u->full) {
            if (iend - ip < 128) return -1;
            ip = unnibble(ip, len, 256); if (!table(len, 256, LLIM, u, 3)) return -1;
        }
        if (words > iend - ip) return -1;
        u->bp = ip; ip += words; u->be = u->ip = ip;
        if (unpart(u)) return -1;
        if ((u->ip - ip) & 1) u->ip++;
        ip = u->ip;
    }
    return ip == iend ? (long)(u->op - dst) : -1;
}
