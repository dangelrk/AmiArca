/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * reader.c -- Segmente finden und den Blockstrom lesen, auch wenn Teile
 * fehlen oder defekt sind (docs/archive-format.md, Abschnitt 11).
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

/* ---- Segmente suchen ---------------------------------------------------- */
static int seg_add(struct reader *r, const struct seg *s)
{
    if (r->nseg == r->capseg) {
        aa_u32 cap = r->capseg ? r->capseg * 2 : 16;
        struct seg *n = r->env->alloc(r->env->ctx, (long)(cap * sizeof *n));
        if (!n) return AA_E_MEMORY;
        if (r->nseg) memcpy(n, r->segs, r->nseg * sizeof *n);
        if (r->segs) r->env->free(r->env->ctx, r->segs, (long)(r->capseg * sizeof *n));
        r->segs = n; r->capseg = cap;
    }
    r->segs[r->nseg++] = *s;
    return AA_OK;
}

/* Eine Datei ansehen. want = 0: alle Segmente des Archivs, sonst nur dieses.
 * *why merkt sich, warum nichts brauchbar war. */
static int look(struct reader *r, const char *path, aa_u64 size, aa_u32 want, int fixed, int *why)
{
    aa_u8 h[AF_SEGHEAD];
    struct seg s;
    void *f;
    aa_u64 id;
    aa_u32 bs, i, room;
    int e = AA_OK;
    if (size < AF_SEGHEAD + 1 || size > (aa_u64)AF_SEGMAX) return AA_OK;
    if (r->fs->open(r->fs->ctx, path, 0, &f)) return AA_OK;
    if (r->fs->read(r->fs->ctx, f, h, AF_SEGHEAD) != AF_SEGHEAD || memcmp(h, "AmiArca\x1a", 8) ||
        get32(h + 60) != aa_crc32(0, h, 60)) goto out;
    if (get16(h + 8) != AF_VERSION || get16(h + 10) != AF_SEGHEAD) { *why = AA_E_VERSION; goto out; }
    if (get32(h + 12)) { *why = AA_E_UNSUPPORTED; goto out; }
    id = get64(h + 20);
    bs = get32(h + 44);
    memset(&s, 0, sizeof s);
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
    for (i = 0; i < r->nseg; i++)
        if (r->segs[i].no == s.no) { note(r, AA_N_SEGMENT_DUPLICATE, path, s.no); goto out; }
    /* Fuss: nur wenn er passt, sonst bestimmt das naechste Segment das Ende */
    room = (aa_u32)size - AF_SEGHEAD;
    s.len = room;
    if (room >= AF_SEGFOOT && !r->fs->seek(r->fs->ctx, f, size - AF_SEGFOOT) &&
        r->fs->read(r->fs->ctx, f, h, AF_SEGFOOT) == AF_SEGFOOT && !memcmp(h, "AAsf", 4) &&
        get32(h + 4) == room - AF_SEGFOOT) {
        s.len = room - AF_SEGFOOT;
        s.last = (aa_u8)(get32(h + 8) & AF_LAST);
        s.footok = 1;
    }
    s.pathsize = (long)strlen(path) + 1;
    if (!(s.path = r->env->alloc(r->env->ctx, s.pathsize))) { e = AA_E_MEMORY; goto out; }
    memcpy(s.path, path, (size_t)s.pathsize);
    if ((e = seg_add(r, &s)) != AA_OK) r->env->free(r->env->ctx, s.path, s.pathsize);
out:
    r->fs->close(r->fs->ctx, f);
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
    /* Ueberlappungen kann es nur in kaputten Archiven geben */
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
    if (!e && !r->nseg) e = why;
    if (!e) sort(r);
    return e;
}

/* ---- Blockstrom --------------------------------------------------------- */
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

/* Ende der Nutzdaten erreicht: Pruefsumme der Datei vergleichen */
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
    r->off = AF_NONE;       /* Dateizeiger steht hinter dem Fuss */
}

/* An pos gibt es kein Segment. 1: nachgeliefert, sonst Grund in r->err */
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
    if ((next && next->no <= want) || want == r->skipped || r->quiet) return 0;
    if (r->env->ask) {
        char *b = r->env->alloc(r->env->ctx, AA_FULLPATH);
        while (b && r->env->ask(r->env->ctx, AA_ASK_SEGMENT, r->dir, want, b, AA_FULLPATH) == AA_YES) {
            aa_u32 had = r->nseg;
            seg_leave(r);           /* sort() verschiebt die Eintraege */
            if (!scan_dir(r, b, want, 1) && r->nseg > had) {
                r->env->free(r->env->ctx, b, AA_FULLPATH);
                return 1;
            }
        }
        if (b) r->env->free(r->env->ctx, b, AA_FULLPATH);
    }
    r->skipped = want;
    if (next) for (i = want; i < next->no; i++) defect(r, AA_N_SEGMENT_MISSING, 0, i);
    else defect(r, AA_N_SEGMENT_MISSING, 0, want);
    return 0;
}

/* bis zu n Byte ab pos; weniger nur mit Grund in r->err */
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
        if (r->cur < 0) s->len = 0;     /* laesst sich gar nicht oeffnen: wie fehlend */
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
           b->stored >= 1 && b->stored <= b->raw && (b->method != AF_STORE || b->stored == b->raw);
}

/* erster Block eines Segments hinter pos; 0 = keins mehr */
static int next_start(struct reader *r, aa_u64 *pos)
{
    aa_u32 i;
    for (i = 0; i < r->nseg; i++) {
        struct seg *s = &r->segs[i];
        if (s->pos > *pos && s->first < s->len) { *pos = s->pos + s->first; return 1; }
    }
    return 0;
}

/* naechsten gueltigen Blockkopf ab *pos suchen: AA_OK, AA_EOF, Abbruch */
static int resync(struct reader *r, aa_u64 *pos)
{
    struct head b;
    long m, i;
    int e;
    for (;;) {
        if ((e = rd_poll(r)) != AA_OK) return e;
        m = rd_read(r, *pos, r->pk, (long)r->blocksize);
        for (i = 0; i + 4 <= m; i++) {
            if (r->pk[i] != 'A' || memcmp(r->pk + i, "AAbk", 4)) continue;
            if (i + AF_BLKHEAD > m) break;
            if (head_ok(r, r->pk + i, &b)) { *pos += (aa_u32)i; return AA_OK; }
        }
        if (m == (long)r->blocksize) { *pos += (aa_u32)i; continue; }
        if (r->err == AA_E_NOTFOUND) {
            *pos += (aa_u32)m;
            return next_start(r, pos) ? AA_OK : AA_EOF;
        }
        if (r->err == AA_EOF) return AA_EOF;
        *pos += (aa_u32)m + 512;        /* Lesefehler: naechster Diskettenblock */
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
            if (!c) {
                r->damage = 1;
                defect(r, AA_N_METHOD, 0, b.method);
                continue;
            }
            if (c->external) {
                if (n < 5 || get32(src) != aa_crc32(0, src + 4, n - 4)) n = -1;
                else { src += 4; n -= 4; }
            }
            if (n > 0) n = c->unpack(src, n, r->raw, (long)b.raw, r->work);
        }
        if (n != (long)b.raw || aa_crc32(0, r->raw, n) != b.crc) {
            r->damage = 1;
            defect(r, AA_N_BLOCK, 0, b.num);
            continue;
        }
        if (b.type >= 128) continue;            /* spaetere Erweiterung */
        if (b.type < AF_BLK_DATA || b.type > AF_BLK_END) { r->damage = 1; defect(r, AA_N_BLOCK, 0, b.num); continue; }
        r->type = b.type; r->num = b.num; r->rawlen = b.raw; r->blkpos = p;
        return AA_OK;
    }
}

void rd_seek(struct reader *r, aa_u64 pos) { r->pos = pos; }

/* Endeblock ueber das letzte vorhandene Segment, ohne Rueckfragen.
 * 1 = gelesen, 0 = keiner da, <0 = Abbruch */
int rd_end(struct reader *r)
{
    struct seg *s = r->nseg ? &r->segs[r->nseg - 1] : 0;
    aa_u64 keep = r->pos;
    int q = r->quiet, ok;
    if (!s || !s->last || s->len < AF_BLKHEAD + AF_ENDSIZE) return 0;
    r->quiet = 1;
    r->pos = s->pos + s->len - (AF_BLKHEAD + AF_ENDSIZE);
    ok = rd_block(r);
    if (ok < 0) { r->quiet = q; r->pos = keep; return ok; }
    if (ok == AA_OK && r->type == AF_BLK_END && r->rawlen >= AF_ENDSIZE) {
        const aa_u8 *b = r->raw;
        r->end.catpos = get64(b); r->end.catlen = get64(b + 8);
        r->end.ncat = get32(b + 16); r->end.ndata = get32(b + 20);
        r->end.entries = get32(b + 24); r->end.segments = get32(b + 28);
        r->end.total = get64(b + 32); r->end.bytes = get64(b + 40);
        r->end.bad = get32(b + 48);
        ok = r->end.total == s->pos + s->len;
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
    for (i = 0; (c = aa_codec_at(i)) != 0; i++) {
        long w = c->unpack_work((long)r->blocksize);
        if (w > r->worksize) r->worksize = w;
        if (c->slack > slack) slack = c->slack;
    }
    r->raw = env->alloc(env->ctx, (long)r->blocksize + slack);
    r->pk = env->alloc(env->ctx, (long)r->blocksize);
    if (r->worksize) r->work = env->alloc(env->ctx, r->worksize);
    res->id = r->id;
    res->segments = r->nseg;
    return r->raw && r->pk && (!r->worksize || r->work) ? AA_OK : AA_E_MEMORY;
}

void rd_close(struct reader *r)
{
    const struct aa_codec *c;
    long slack = 0;
    aa_u32 k;
    int i;
    seg_leave(r);
    for (i = 0; (c = aa_codec_at(i)) != 0; i++) if (c->slack > slack) slack = c->slack;
    if (r->work) r->env->free(r->env->ctx, r->work, r->worksize);
    if (r->pk) r->env->free(r->env->ctx, r->pk, (long)r->blocksize);
    if (r->raw) r->env->free(r->env->ctx, r->raw, (long)r->blocksize + slack);
    for (k = 0; k < r->nseg; k++) r->env->free(r->env->ctx, r->segs[k].path, r->segs[k].pathsize);
    if (r->segs) r->env->free(r->env->ctx, r->segs, (long)(r->capseg * sizeof *r->segs));
    memset(r, 0, sizeof *r);
}
