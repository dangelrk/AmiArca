/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * reader.c -- find segments and read the block stream, even if parts are
 * missing or damaged (docs/archive-format.md, section 11).
 */
#include "core.h"

static void note(struct reader *r, int code, const char *path, aa_u32 num)
{
    if (!r->quiet && r->env->note) r->env->note(r->env->ctx, code, path, num);
}

static void defect(struct reader *r, int code, const char *path, aa_u32 num)
{
    if (!r->quiet) r->res->defects++;
    note(r, code, path, num);
}

int rd_poll(struct reader *r)
{
    r->prog.segment = r->cur >= 0 ? r->segs[r->cur].no : 0;
    return r->env->poll && r->env->poll(r->env->ctx, &r->prog) ? AA_E_ABORT : AA_OK;
}

/* ---- finding segments ---------------------------------------------------- */
static int seg_add(struct reader *r, const struct seg *s, const char *path)
{
    struct seg t = *s;
    if (r->nseg == r->capseg) {
        aa_u32 cap = r->capseg ? r->capseg * 2 : 16;
        struct seg *n = r->env->alloc(r->env->ctx, (long)(cap * sizeof *n));
        if (!n) return AA_E_MEMORY;
        if (r->nseg) memcpy(n, r->segs, r->nseg * sizeof *n);
        if (r->segs) r->env->free(r->env->ctx, r->segs, (long)(r->capseg * sizeof *n));
        r->segs = n; r->capseg = cap;
    }
    t.pathsize = (long)strlen(path) + 1;
    if (!(t.path = r->env->alloc(r->env->ctx, t.pathsize))) return AA_E_MEMORY;
    memcpy(t.path, path, (size_t)t.pathsize);
    r->segs[r->nseg++] = t;
    return AA_OK;
}

static void seg_drop(struct reader *r, aa_u32 i)
{
    r->env->free(r->env->ctx, r->segs[i].path, r->segs[i].pathsize);
    r->nseg--;
    for (; i < r->nseg; i++) r->segs[i] = r->segs[i + 1];
}

static int head_valid(const aa_u8 *h)
{ return !memcmp(h, "AmiArca\x1a", 8) && get32(h + 60) == aa_crc32(0, h, 60); }

/* Look at one file. want = 0: every segment of the archive, else only that one.
 * *why remembers the reason when nothing usable was found. A segment whose
 * header is damaged but whose footer is intact is kept with number 0; adopt()
 * finds its place later. */
static int look(struct reader *r, const char *path, aa_u64 size, aa_u32 want, int fixed, int *why)
{
    aa_u8 h[AF_SEGHEAD];
    struct seg s;
    void *f;
    aa_u64 id;
    aa_u32 bs, i, room, twin = AF_NONE;
    int e = AA_OK, bad;
    if (size < AF_SEGHEAD + 1 || size > (aa_u64)AF_SEGMAX) return AA_OK;
    if (r->fs->open(r->fs->ctx, path, 0, &f)) return AA_OK;
    memset(&s, 0, sizeof s);
    bad = r->fs->read(r->fs->ctx, f, h, AF_SEGHEAD) != AF_SEGHEAD || !head_valid(h);
    if (!bad) {
        if (get16(h + 8) != AF_VERSION || get16(h + 10) != AF_SEGHEAD) { *why = AA_E_VERSION; goto out; }
        if (get32(h + 12) & ~AF_FEAT_PLUGIN) { *why = AA_E_UNSUPPORTED; goto out; }
        id = get64(h + 20);
        bs = get32(h + 44);
        s.no = get32(h + 28); s.pos = get64(h + 32); s.first = get32(h + 40);
        if (!id || !s.no || s.no > AF_SEGMENTS_MAX || s.pos >> 48 ||
            (bs != 16384 && bs != 32768 && bs != 65536)) goto out;
        if (r->id && id != r->id) {
            if (!fixed) e = AA_E_AMBIGUOUS;
            else note(r, AA_N_FOREIGN, path, 0);
            goto out;
        }
        if (r->blocksize && bs != r->blocksize) goto out;
        if (want && s.no != want) goto out;
        r->id = id; r->blocksize = bs;
        r->res->methods |= get32(h + 52); r->res->detail = get32(h + 56);
        for (i = 0; i < r->nseg; i++)
            if (r->segs[i].no == s.no) twin = i;
    }
    /* footer: only if it fits, otherwise the next segment tells where this ends */
    room = (aa_u32)size - AF_SEGHEAD;
    s.len = room;
    if (room >= AF_SEGFOOT && !r->fs->seek(r->fs->ctx, f, size - AF_SEGFOOT) &&
        r->fs->read(r->fs->ctx, f, h, AF_SEGFOOT) == AF_SEGFOOT && !memcmp(h, "AAsf", 4) &&
        get32(h + 4) == room - AF_SEGFOOT) {
        s.len = room - AF_SEGFOOT;
        s.last = (aa_u8)(get32(h + 8) & AF_LAST);
        s.footok = 1;
    }
    if (twin != AF_NONE) {              /* prefer the complete one */
        struct seg *t = &r->segs[twin];
        if (t->footok || !s.footok) { note(r, AA_N_SEGMENT_DUPLICATE, path, s.no); goto out; }
        note(r, AA_N_SEGMENT_DUPLICATE, t->path, s.no);
        r->env->free(r->env->ctx, t->path, t->pathsize);
        *t = r->segs[--r->nseg];
    }
    if (!bad || (s.footok && s.len)) e = seg_add(r, &s, path);
out:
    r->fs->close(r->fs->ctx, f);
    return e;
}

/* Does the segment file hold blocks of this archive? Looks for the first valid
 * block header. 1 yes, 0 no, -1 none found. Learns the ID if it is unknown. */
static int probe(struct reader *r, const struct seg *s, aa_u8 *b, long cap)
{
    aa_u64 at = AF_SEGHEAD, end = (aa_u64)AF_SEGHEAD + s->len;
    void *f;
    int res = -1;
    if (r->fs->open(r->fs->ctx, s->path, 0, &f)) return -1;
    /* the first block starts within the length of one block */
    if (end > at + 65536 + AF_PLUGEXTRA + 2 * AF_BLKHEAD) end = at + 65536 + AF_PLUGEXTRA + 2 * AF_BLKHEAD;
    while (res < 0 && at + AF_BLKHEAD <= end) {
        long n, i;
        if (r->fs->seek(r->fs->ctx, f, at)) break;
        n = r->fs->read(r->fs->ctx, f, b, cap);
        if (n < 0) { at += 512; continue; }
        if (n < AF_BLKHEAD) break;
        for (i = 0; i + AF_BLKHEAD <= n; i++)
            if (b[i] == 'A' && !memcmp(b + i, "AAbk", 4) && get32(b + i + 28) == aa_crc32(0, b + i, 28)) {
                if (!r->id) r->id = get32(b + i + 20);
                res = get32(b + i + 20) == (aa_u32)r->id;
                break;
            }
        at += (aa_u32)i;
    }
    r->fs->close(r->fs->ctx, f);
    return res;
}

/* The last segment knows its place from the end block. */
static int place_last(struct reader *r, struct seg *s)
{
    aa_u8 b[AF_BLKHEAD + AF_ENDSIZE];
    const aa_u8 *q = b + AF_BLKHEAD;
    void *f;
    int ok;
    if (!s->last || s->len < sizeof b || r->fs->open(r->fs->ctx, s->path, 0, &f)) return 0;
    ok = !r->fs->seek(r->fs->ctx, f, (aa_u64)AF_SEGHEAD + s->len - sizeof b) &&
         r->fs->read(r->fs->ctx, f, b, sizeof b) == (long)sizeof b;
    r->fs->close(r->fs->ctx, f);
    if (!ok || memcmp(b, "AAbk", 4) || get32(b + 28) != aa_crc32(0, b, 28) || b[4] != AF_BLK_END ||
        get32(b + 24) != aa_crc32(0, q, AF_ENDSIZE)) return 0;
    if (!r->id) r->id = get32(b + 20);
    if (get32(b + 20) != (aa_u32)r->id || get64(q + 32) < s->len || !get32(q + 28) ||
        get32(q + 28) > AF_SEGMENTS_MAX) return 0;
    s->no = get32(q + 28);
    s->pos = get64(q + 32) - s->len;
    return 1;
}

/* Find the place of segments with a damaged header: the last one by its end
 * block, any other by the gap it fills exactly. The rest is dropped and will
 * be reported as missing. */
static int adopt(struct reader *r)
{
    enum { BUF = 2048 };
    aa_u8 *b = 0;
    aa_u32 i, k;
    int pass, e = AA_OK;
    for (i = 0; i < r->nseg && r->segs[i].no; i++) ;
    if (i == r->nseg) return AA_OK;
    if (!(b = r->env->alloc(r->env->ctx, BUF))) return AA_E_MEMORY;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < r->nseg; ) {
            struct seg *s = &r->segs[i];
            int ok = 0;
            if (s->no) { i++; continue; }
            if (!pass) ok = place_last(r, s);
            else for (k = 0; k < r->nseg && !ok; k++) {
                /* k: known segment right behind the gap */
                struct seg *n = &r->segs[k], *q = 0;
                aa_u32 m;
                if (n->no < 2) continue;
                for (m = 0; m < r->nseg; m++) {
                    if (r->segs[m].no == n->no - 1) break;
                    if (n->no > 2 && r->segs[m].no == n->no - 2) q = &r->segs[m];
                }
                if (m < r->nseg || (n->no > 2 && !q)) continue;
                if (n->pos != (q ? q->pos + q->len : 0) + s->len || !probe(r, s, b, BUF)) continue;
                s->no = n->no - 1;
                s->pos = n->pos - s->len;
                ok = 1;
            }
            for (k = 0; ok && k < r->nseg; k++) if (k != i && r->segs[k].no == s->no) ok = 0;
            if (ok) {
                s->noted = 1;           /* the checksum of the file cannot match */
                if (!r->blocksize) r->blocksize = 65536;
                defect(r, AA_N_SEGMENT_HEAD, s->path, s->no);
                i++;
            } else if (pass) seg_drop(r, i);
            else { s->no = 0; i++; }
        }
    }
    r->env->free(r->env->ctx, b, BUF);
    return e;
}

int aa_identify(struct aa_fs *fs, const char *path, aa_u64 *id)
{
    aa_u8 h[AF_SEGHEAD];
    void *f;
    int e = fs->open(fs->ctx, path, 0, &f);
    *id = 0;
    if (e) return e;
    if (fs->read(fs->ctx, f, h, AF_SEGHEAD) == AF_SEGHEAD && head_valid(h)) {
        if (get16(h + 8) != AF_VERSION) e = AA_E_VERSION;
        else *id = get64(h + 20);
    }
    fs->close(fs->ctx, f);
    return e;
}

static void sort(struct reader *r)
{
    aa_u32 gap, i, j;
    struct seg t;
    for (gap = r->nseg / 2; gap; gap /= 2)
        for (i = gap; i < r->nseg; i++) {
            t = r->segs[i];
            for (j = i; j >= gap && r->segs[j - gap].no > t.no; j -= gap) r->segs[j] = r->segs[j - gap];
            r->segs[j] = t;
        }
    /* overlaps exist only in broken archives */
    for (i = 0; i + 1 < r->nseg; i++) {
        struct seg *a = &r->segs[i], *b = a + 1;
        if (b->pos <= a->pos) a->len = 0;
        else if (a->pos + a->len > b->pos) a->len = (aa_u32)(b->pos - a->pos);
    }
}

static int scan_dir(struct reader *r, const char *dir, aa_u32 want, int fixed)
{
    struct aa_fs *fs = r->fs;
    struct { struct aa_info info; char name[260]; char path[AA_FULLPATH]; } *t;
    void *d;
    int e, why = AA_E_NOARCHIVE, k;
    if (!(t = r->env->alloc(r->env->ctx, sizeof *t))) return AA_E_MEMORY;
    e = fs->dir_open(fs->ctx, dir, &d);
    if (!e) {
        while (!e && (k = fs->dir_next(fs->ctx, d, t->name, &t->info)) != 0) {
            if (k < 0) { e = k; break; }
            if (t->info.kind != AF_KIND_FILE) continue;
            if (fs->join(fs->ctx, t->path, AA_FULLPATH, dir, t->name, t->info.enc)) continue;
            e = look(r, t->path, t->info.size, want, fixed, &why);
        }
        fs->dir_close(fs->ctx, d);
    }
    r->env->free(r->env->ctx, t, sizeof *t);
    if (!e) e = adopt(r);
    if (!e && !r->nseg) e = why;
    if (!e) sort(r);
    return e;
}

/* ---- block stream -------------------------------------------------------- */
static void seg_leave(struct reader *r)
{
    if (r->h) r->fs->close(r->fs->ctx, r->h);
    r->h = 0; r->cur = -1;
}

static long seg_find(struct reader *r, aa_u64 pos)
{
    aa_u32 i;
    if (r->cur >= 0 && pos >= r->segs[r->cur].pos && pos - r->segs[r->cur].pos < r->segs[r->cur].len)
        return r->cur;
    for (i = 0; i < r->nseg; i++)
        if (pos >= r->segs[i].pos && pos - r->segs[i].pos < r->segs[i].len) return (long)i;
    return -1;
}

static int seg_enter(struct reader *r, long i)
{
    aa_u8 h[AF_SEGHEAD];
    struct seg *s = &r->segs[i];
    if (r->cur == i) return AA_OK;
    seg_leave(r);
    if (r->fs->open(r->fs->ctx, s->path, 0, &r->h)) { r->h = 0; return AA_E_READ; }
    r->cur = i;
    r->off = 0; r->crcoff = AF_NONE;
    if (r->fs->read(r->fs->ctx, r->h, h, AF_SEGHEAD) != AF_SEGHEAD) return AA_E_READ;
    r->crc = aa_crc32(0, h, AF_SEGHEAD);
    r->crcoff = 0;
    return AA_OK;
}

/* end of payload reached: compare the checksum of the file */
static void seg_end(struct reader *r)
{
    aa_u8 f[AF_SEGFOOT];
    struct seg *s = &r->segs[r->cur];
    if (r->crcoff != s->len) return;
    r->crcoff = AF_NONE;
    if (s->footok && r->fs->read(r->fs->ctx, r->h, f, AF_SEGFOOT) == AF_SEGFOOT &&
        aa_crc32(r->crc, f, 12) == get32(f + 12)) {
        if (r->segdone) r->segdone(r->segctx, s, AF_SEGHEAD + s->len + AF_SEGFOOT, get32(f + 12));
    } else if (!s->noted && !r->quiet) {
        s->noted = 1;
        defect(r, AA_N_SEGMENT_CRC, s->path, s->no);
    }
    r->off = AF_NONE;       /* the file position is behind the footer */
}

static int is_gone(struct reader *r, aa_u32 no)
{ return no < sizeof r->gone * 8 ? r->gone[no >> 3] >> (no & 7) & 1 : no == r->skipped; }

/* No segment at pos. 1: supplied now, else the reason is in r->err */
static int missing(struct reader *r, aa_u64 pos)
{
    struct seg *prev = 0, *next = 0;
    aa_u32 i, want;
    for (i = 0; i < r->nseg; i++) {
        if (r->segs[i].pos <= pos) prev = &r->segs[i];
        else { next = &r->segs[i]; break; }
    }
    r->err = next ? AA_E_NOTFOUND : AA_EOF;
    if (prev && prev->last) { r->err = AA_EOF; return 0; }
    want = prev ? prev->no + 1 : 1;
    if (next && next->no <= want) {     /* the segment is there, but too short */
        if (prev && !prev->noted && !r->quiet) { prev->noted = 1; defect(r, AA_N_SEGMENT_CRC, prev->path, prev->no); }
        return 0;
    }
    if (r->quiet) return 0;
    if (!r->env->ask) r->nomore = 1;
    /* one after the other: the next ones may be there even if this one is lost */
    for (i = want; !next || i < next->no; i++) {
        if (!next && r->nomore && i > want) break;
        if (is_gone(r, i)) continue;
        if (!r->nomore) {
            char *b = r->env->alloc(r->env->ctx, AA_FULLPATH);
            int k = AA_NOMORE;
            seg_leave(r);           /* its disk may be changed; sort() moves the entries */
            while (b && (k = r->env->ask(r->env->ctx, next || i == want ? AA_ASK_SEGMENT : AA_ASK_MORE, r->dir, i, b, AA_FULLPATH)) == AA_YES) {
                aa_u32 had = r->nseg;
                if (!scan_dir(r, b, i, 1) && r->nseg > had) {
                    r->env->free(r->env->ctx, b, AA_FULLPATH);
                    return 1;
                }
            }
            if (b) r->env->free(r->env->ctx, b, AA_FULLPATH);
            if (k == AA_NOMORE) {
                r->nomore = 1;
                if (!next && i > want) break;       /* it probably never existed */
            }
        }
        if (i < sizeof r->gone * 8) r->gone[i >> 3] |= (aa_u8)(1 << (i & 7)); else r->skipped = i;
        defect(r, AA_N_SEGMENT_MISSING, 0, i);
    }
    return 0;
}

/* up to n bytes from pos; fewer only with a reason in r->err */
static long rd_read(struct reader *r, aa_u64 pos, aa_u8 *buf, long n)
{
    long got = 0;
    r->err = AA_OK;
    while (got < n) {
        struct seg *s;
        long k, m;
        aa_u32 off;
        long i = seg_find(r, pos);
        if (i < 0) {
            if (missing(r, pos)) continue;
            break;
        }
        if (seg_enter(r, i)) { r->err = AA_E_READ; goto bad; }
        s = &r->segs[i];
        off = (aa_u32)(pos - s->pos);
        if (r->off != off) {
            if (r->fs->seek(r->fs->ctx, r->h, (aa_u64)AF_SEGHEAD + off)) { r->err = AA_E_READ; goto bad; }
            r->off = off;
        }
        k = n - got;
        if ((aa_u32)k > s->len - off) k = (long)(s->len - off);
        m = r->fs->read(r->fs->ctx, r->h, buf + got, k);
        if (m <= 0) { r->off = AF_NONE; r->err = AA_E_READ; goto bad; }
        if (r->crcoff == off) { r->crc = aa_crc32(r->crc, buf + got, m); r->crcoff += (aa_u32)m; }
        got += m; pos += (aa_u32)m; r->off += (aa_u32)m;
        if (r->off == s->len) seg_end(r);
        continue;
bad:
        s = &r->segs[i];
        if (!s->noted && !r->quiet) { s->noted = 1; defect(r, AA_N_SEGMENT_READ, s->path, s->no); }
        if (r->cur < 0) s->len = 0;     /* cannot be opened at all: treat as missing */
        break;
    }
    return got;
}

struct head { aa_u8 type, method; aa_u32 num, raw, stored, crc; };

static int head_ok(struct reader *r, const aa_u8 *h, struct head *b)
{
    if (memcmp(h, "AAbk", 4) || get32(h + 28) != aa_crc32(0, h, 28)) return 0;
    b->type = h[4]; b->method = h[5];
    b->num = get32(h + 8); b->raw = get32(h + 12); b->stored = get32(h + 16);
    b->crc = get32(h + 24);
    return !get16(h + 6) && get32(h + 20) == (aa_u32)r->id && b->raw >= 1 && b->raw <= r->blocksize &&
           b->stored >= 1 && b->stored <= b->raw + (b->method == AF_PLUGIN ? AF_PLUGEXTRA : 0) && (b->method != AF_STORE || b->stored == b->raw);
}

/* first block of a segment behind pos; 0 = none left */
static int next_start(struct reader *r, aa_u64 *pos)
{
    aa_u32 i;
    struct seg *s;
    do {
        for (i = 0; i < r->nseg; i++) {
            s = &r->segs[i];
            /* do not jump over missing ones without asking for them */
            if (i && s->no > s[-1].no + 1 && s[-1].pos + s[-1].len >= *pos && missing(r, s[-1].pos + s[-1].len)) { i = (aa_u32)-1; continue; }
            if (s->pos > *pos && s->first < s->len) { *pos = s->pos + s->first; return 1; }
        }
        /* a block may cover several segments: the ones behind the last known one count too */
        s = r->nseg ? &r->segs[r->nseg - 1] : 0;
    } while (s && !s->last && missing(r, s->pos + s->len));
    return 0;
}

/* find the next valid block header from *pos: AA_OK, AA_EOF, abort */
static int resync(struct reader *r, aa_u64 *pos)
{
    struct head b;
    long m, i, n = (long)r->blocksize;
    int e;
    for (;;) {
        if ((e = rd_poll(r)) != AA_OK) return e;
        m = rd_read(r, *pos, r->pk, n);
        for (i = 0; i + 4 <= m; i++) {
            if (r->pk[i] != 'A' || memcmp(r->pk + i, "AAbk", 4)) continue;
            if (i + AF_BLKHEAD > m) break;
            if (head_ok(r, r->pk + i, &b)) { *pos += (aa_u32)i; return AA_OK; }
        }
        if (m == n) { *pos += (aa_u32)i; continue; }
        if (r->err == AA_E_NOTFOUND) {
            *pos += (aa_u32)m;
            return next_start(r, pos) ? AA_OK : AA_EOF;
        }
        if (r->err == AA_EOF) return AA_EOF;
        /* some file systems return nothing at all if one disk block is bad */
        if (!m && n > 512) { n = 512; continue; }
        *pos += (aa_u32)m + 512;        /* read error: next disk block */
        n = (long)r->blocksize;
    }
}

int rd_block(struct reader *r)
{
    aa_u8 h[AF_BLKHEAD];
    struct head b;
    long got;
    int e;
    for (;;) {
        aa_u64 p = r->pos;
        const struct aa_codec *c;
        const aa_u8 *src = r->pk;
        long n;
        if ((e = rd_poll(r)) != AA_OK) return e;
        got = rd_read(r, p, h, AF_BLKHEAD);
        if (got < AF_BLKHEAD) {
            if (r->err == AA_EOF) { if (got) r->damage = 1; return AA_EOF; }
            r->damage = 1;
            r->pos = p + (aa_u32)got;
            if (r->err == AA_E_NOTFOUND) { if (!next_start(r, &r->pos)) return AA_EOF; }
            else { r->pos += 512; if ((e = resync(r, &r->pos)) != AA_OK) return e; }
            continue;
        }
        if (!head_ok(r, h, &b)) {
            r->damage = 1;
            defect(r, AA_N_BLOCK, 0, AF_NONE);
            r->pos = p + 1;
            if ((e = resync(r, &r->pos)) != AA_OK) return e;
            continue;
        }
        r->pos = p + AF_BLKHEAD + b.stored;
        if (b.method == AF_STORE) src = r->raw;
        got = rd_read(r, p + AF_BLKHEAD, b.method == AF_STORE ? r->raw : r->pk, (long)b.stored);
        if (got < (long)b.stored) {
            r->damage = 1;
            defect(r, AA_N_BLOCK, 0, b.num);
            if (r->err == AA_EOF) return AA_EOF;
            if (r->err == AA_E_NOTFOUND) {
                r->pos = p + AF_BLKHEAD + (aa_u32)got;
                if (!next_start(r, &r->pos)) return AA_EOF;
            }
            continue;
        }
        n = (long)b.stored;
        if (b.method != AF_STORE) {
            c = aa_codec_find(b.method);
            if (c && c->external) {
                if (n < 5 || get32(src) != aa_crc32(0, src + 4, n - 4)) n = -1;
                else { src += 4; n -= 4; }
            }
            if (c && c->ext) c->ext->block(b.num, b.type, (aa_u32)r->id, &b.crc);
            if (c && n > 0) n = c->unpack(src, n, r->raw, (long)b.raw, r->work);
            if (!c || n == AA_UNPACK_OTHER) {
                r->damage = 1;
                if (!r->quiet) r->res->unusable = 1;
                if (r->methnoted >> (b.method & 31) & 1) { if (!r->quiet) r->res->defects++; }
                else defect(r, AA_N_METHOD, 0, b.method);
                if (!r->quiet) r->methnoted |= 1u << (b.method & 31);
                continue;
            }
        }
        if (n != (long)b.raw || aa_crc32(0, r->raw, n) != b.crc) {
            r->damage = 1;
            defect(r, AA_N_BLOCK, 0, b.num);
            continue;
        }
        if (b.type >= 128) continue;            /* later extension */
        if (b.type < AF_BLK_DATA || b.type > AF_BLK_END) { r->damage = 1; defect(r, AA_N_BLOCK, 0, b.num); continue; }
        r->type = b.type; r->num = b.num; r->rawlen = b.raw; r->blkpos = p;
        return AA_OK;
    }
}

void rd_seek(struct reader *r, aa_u64 pos) { r->pos = pos; }

/* End block, via the last segment present, without questions.
 * 1 = read, 0 = none, <0 = abort */
int rd_end(struct reader *r)
{
    struct seg *s = r->nseg ? &r->segs[r->nseg - 1] : 0;
    aa_u64 keep = r->pos;
    aa_u32 foot;
    int q = r->quiet, ok;
    if (!s) return 0;
    /* a damaged footer does not say whether this is the last segment: just look */
    foot = s->last || s->footok ? 0 : AF_SEGFOOT;
    if ((!s->last && !foot) || s->len < AF_BLKHEAD + AF_ENDSIZE + foot) return 0;
    r->quiet = 1;
    r->pos = s->pos + s->len - foot - (AF_BLKHEAD + AF_ENDSIZE);
    ok = rd_block(r);
    if (ok < 0) { r->quiet = q; r->pos = keep; return ok; }
    if (ok == AA_OK && r->type == AF_BLK_END && r->rawlen >= AF_ENDSIZE) {
        const aa_u8 *b = r->raw;
        r->end.catpos = get64(b); r->end.catlen = get64(b + 8);
        r->end.ncat = get32(b + 16); r->end.ndata = get32(b + 20);
        r->end.entries = get32(b + 24); r->end.segments = get32(b + 28);
        r->end.total = get64(b + 32); r->end.bytes = get64(b + 40);
        r->end.bad = get32(b + 48);
        ok = r->end.total == s->pos + s->len - foot;
        if (ok && foot) { s->len -= foot; s->last = 1; }
    } else ok = 0;
    r->quiet = q; r->pos = keep; r->damage = 0;
    return ok;
}

int rd_open(struct reader *r, struct aa_fs *fs, struct aa_env *env, const char *dir,
            aa_u64 id, struct aa_result *res)
{
    const struct aa_codec *c;
    long slack = 0;
    int e, i;
    memset(r, 0, sizeof *r);
    r->fs = fs; r->env = env; r->res = res; r->id = id; r->cur = -1;
    if (strlen(dir) >= AA_FULLPATH) return AA_E_PATH;
    strcpy(r->dir, dir);
    if ((e = scan_dir(r, dir, 0, id != 0)) != AA_OK) return e;
    /* no intact header: any method is possible */
    aa_codec_need(res->methods ? res->methods : ~(aa_u32)0);
    for (i = 0; (c = aa_codec_at(i)) != 0; i++) {
        long w = c->unpack_work((long)r->blocksize);
        if (w > r->worksize) r->worksize = w;
        if (c->slack > slack) slack = c->slack;
    }
    r->rawsize = (long)r->blocksize + slack;
    r->raw = env->alloc(env->ctx, r->rawsize);
    r->pk = env->alloc(env->ctx, (long)r->blocksize + AF_PLUGEXTRA);
    if (r->worksize) r->work = env->alloc(env->ctx, r->worksize);
    res->id = r->id;
    res->segments = r->nseg;
    return r->raw && r->pk && (!r->worksize || r->work) ? AA_OK : AA_E_MEMORY;
}

void rd_close(struct reader *r)
{
    aa_u32 k;
    seg_leave(r);
    if (r->work) r->env->free(r->env->ctx, r->work, r->worksize);
    if (r->pk) r->env->free(r->env->ctx, r->pk, (long)r->blocksize + AF_PLUGEXTRA);
    if (r->raw) r->env->free(r->env->ctx, r->raw, r->rawsize);
    for (k = 0; k < r->nseg; k++) r->env->free(r->env->ctx, r->segs[k].path, r->segs[k].pathsize);
    if (r->segs) r->env->free(r->env->ctx, r->segs, (long)(r->capseg * sizeof *r->segs));
    memset(r, 0, sizeof *r);
}
