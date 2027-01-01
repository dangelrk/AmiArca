/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * segw.c -- distributes the block stream over segment files. Never seeks back.
 */
#include "core.h"

static char *dec(char *p, aa_u32 v, int width)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n < width) t[n++] = '0';
    while (n) *p++ = t[--n];
    return p;
}

int segw_name(struct segw *w, aa_u32 n, char *name)
{
    char *p = name;
    if (n > AF_SEGMENTS_MAX || (w->name83 && n > 9999)) return AA_E_LIMIT;
    memcpy(p, w->name83 ? "ARCA" : "backup_", w->name83 ? 4 : 7);
    p = dec(p + (w->name83 ? 4 : 7), n, 4);
    strcpy(p, w->name83 ? ".ACA" : ".arca");
    return AA_OK;
}

static int out(struct segw *w, const aa_u8 *p, aa_u32 n)
{
    long k = w->fs->write(w->fs->ctx, w->h, p, (long)n);
    if (k != (long)n) return k < 0 ? (int)k : AA_E_WRITE;
    w->crc = aa_crc32(w->crc, p, (long)n);
    return AA_OK;
}

static int seg_open(struct segw *w)
{
    aa_u8 h[AF_SEGHEAD];
    char name[24];
    struct aa_info info;
    aa_u32 first;
    int e = segw_name(w, w->n + 1, name);
    if (e) return e;
    e = w->fs->join(w->fs->ctx, w->path, AA_FULLPATH, w->dst, name, AF_ENC_AMIGA);
    if (e) return e;
    if (w->fs->info(w->fs->ctx, w->path, &info) == AA_OK) return AA_E_EXISTS;
    e = w->fs->open(w->fs->ctx, w->path, 1, &w->h);
    if (e) { w->h = 0; return e; }
    w->n++;
    w->used = 0; w->crc = 0;
    first = w->blk_left == w->blk_total ? 0 : w->blk_left;
    if (first >= w->segsize - AF_SEGHEAD - AF_SEGFOOT) first = AF_NONE;
    memset(h, 0, sizeof h);
    memcpy(h, "AmiArca\x1a", 8);
    put16(h + 8, AF_VERSION);
    put16(h + 10, AF_SEGHEAD);
    put32(h + 12, w->features);
    put64(h + 20, w->id);
    put32(h + 28, w->n);
    put64(h + 32, w->pos);
    put32(h + 40, first);
    put32(h + 44, w->blocksize);
    put32(h + 48, w->segsize);
    put32(h + 52, w->methods);
    put32(h + 56, w->detail);
    put32(h + 60, aa_crc32(0, h, 60));
    return out(w, h, AF_SEGHEAD);
}

int segw_close(struct segw *w, int last)
{
    aa_u8 f[AF_SEGFOOT];
    int e, e2;
    if (!w->h) return AA_OK;
    memcpy(f, "AAsf", 4);
    put32(f + 4, w->used);
    put32(f + 8, last ? AF_LAST : 0);
    e = out(w, f, 12);
    if (!e) { put32(f + 12, w->crc); e = out(w, f + 12, 4); }
    e2 = w->fs->close(w->fs->ctx, w->h);
    w->h = 0;
    return e ? e : e2;
}

int segw_reserve(struct segw *w, aa_u32 n)
{
    int e;
    if (w->h && w->segsize - AF_SEGHEAD - AF_SEGFOOT - w->used < n)
        if ((e = segw_close(w, 0)) != AA_OK) return e;
    w->blk_left = w->blk_total = n;
    return w->h ? AA_OK : seg_open(w);
}

/* whole block with header */
int segw_block(struct segw *w, const aa_u8 *p, aa_u32 n, int isend)
{
    aa_u32 cap = w->segsize - AF_SEGHEAD - AF_SEGFOOT, k;
    int e;
    w->blk_total = w->blk_left = n;
    while (n) {
        if (!w->h && (e = seg_open(w)) != AA_OK) return e;
        k = cap - w->used;
        if (k > n) k = n;
        if ((e = out(w, p, k)) != AA_OK) return e;
        p += k; n -= k;
        w->used += k; w->pos += k; w->blk_left -= k;
        if (w->used == cap && !(isend && !n) && (e = segw_close(w, 0)) != AA_OK) return e;
    }
    return AA_OK;
}
