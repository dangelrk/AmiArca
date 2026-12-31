/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * extract.c -- verify, extract, list. Damage does not end the job; in the end
 * every affected entry has been reported once.
 */
#include "core.h"
#include "version.h"

#define BITS_DEFAULT 65536u
#define BITS_MAX     8388608u

struct dirmeta { aa_u16 len, mode; aa_u32 prot; struct aa_date date; aa_u8 enc, has_mode; };

struct xj {
    struct aa_fs *fs;
    struct aa_env *env;
    const struct aa_extract_opt *o;
    struct aa_result *res;
    struct reader r;
    aa_u8 *bits;                /* entries that are done (or already reported) */
    aa_u32 nbits;               /* multiple of 8 */
    int  bitsfull;
    int  hasend;
    aa_u32 first, last;         /* only handle these entry numbers */
    /* current file */
    int  active, skip, bad;
    aa_u32 num, seen;           /* seen: block number of the last record */
    void *out;
    aa_u64 expect;
    int  replace;
    aa_u32 nlinks, ncat;
    aa_u32 ncatrec;             /* records in the catalog */
    char  *hits;                /* select[] entries that were found */
    int  depth;
    struct dirmeta dirs[AF_DEPTHMAX + 1];
    char dirpath[AF_PATHMAX + 1];
    char parent[AF_PATHMAX + 1];        /* folder checked last */
    int  parentok;
    struct entry e, c;                  /* current entry, catalog entry */
    struct aa_info tmpinfo, keepinfo;
    char full[AA_FULLPATH], tmp[AA_FULLPATH], old[AA_FULLPATH], alt[AF_PATHMAX + 16];
    aa_u8 zero[512];
    /* backup.sum */
    void *info;
    int  infoerr;
    aa_u32 infocrc;
    char infopath[AA_FULLPATH];
};

static void note(struct xj *x, int code, const char *path, aa_u32 num)
{
    if (x->env->note) x->env->note(x->env->ctx, code, path, num);
}

static void done(struct xj *x, aa_u32 n)
{
    /* without an end block the number of entries is unknown at first */
    while (n >= x->nbits && x->nbits < BITS_MAX && !x->bitsfull) {
        aa_u8 *b = x->env->alloc(x->env->ctx, (long)(x->nbits / 4 + 1));
        if (!b) { x->bitsfull = 1; break; }
        memset(b, 0, x->nbits / 4 + 1);
        memcpy(b, x->bits, x->nbits / 8);
        x->env->free(x->env->ctx, x->bits, (long)(x->nbits / 8 + 1));
        x->bits = b; x->nbits *= 2;
    }
    if (n < x->nbits) x->bits[n >> 3] |= (aa_u8)(1 << (n & 7));
}

static int isdone(struct xj *x, aa_u32 n)
{
    if (n >= x->nbits) return x->bitsfull || n >= BITS_MAX;
    return x->bits[n >> 3] >> (n & 7) & 1;
}

static int selected(struct xj *x, const struct entry *e)
{
    int i, hit = 0;
    if (!x->o->nselect) return 1;
    for (i = 0; i < x->o->nselect; i++)
        if (aa_path_under(e->path, x->o->select[i], e->info.enc)) {
            hit = 1;
            if (!x->hits) break;
            x->hits[i] = 1;
        }
    return hit;
}

static int target(struct xj *x, char *out, const char *rel, int enc)
{
    return x->fs->join(x->fs->ctx, out, AA_FULLPATH, x->o->dst, rel, enc);
}

/* Free name for a temporary file in the folder of rel. Existing files are
 * never touched, not even leftovers of an earlier abort. */
static int beside(struct xj *x, char *out, const char *rel, int enc)
{
    char name[] = "amiarca.t00";
    int i, e;
    const char *s = strrchr(rel, '/');
    long n = s ? (long)(s - rel) + 1 : 0;
    memcpy(x->alt, rel, (size_t)n);
    if (n + (long)strlen(name) >= (long)sizeof x->alt) return AA_E_PATH;
    for (i = 0; i < 100; i++) {
        name[9] = (char)('0' + i / 10); name[10] = (char)('0' + i % 10);
        strcpy(x->alt + n, name);
        if (aa_path_equal(x->alt, rel, enc)) continue;
        if ((e = target(x, out, x->alt, enc)) != AA_OK) return e;
        e = x->fs->info(x->fs->ctx, out, &x->tmpinfo);
        if (e == AA_E_NOTFOUND) return AA_OK;
        if (e) return e;
    }
    return AA_E_EXISTS;
}

/* Check the folder of rel and create it if needed. If a link or a file is in
 * the way, nothing is written. Uses x->old and x->alt. */
static int need_parent(struct xj *x, const char *rel, int enc)
{
    const char *s = strrchr(rel, '/');
    long n = s ? (long)(s - rel) : 0, i;
    int e;
    if (!n) return AA_OK;
    if (x->parentok && !strncmp(x->parent, rel, (size_t)n) && !x->parent[n]) return AA_OK;
    x->parentok = 0;
    for (i = 1; i <= n; i++) {
        if (rel[i] != '/') continue;
        memcpy(x->parent, rel, (size_t)i); x->parent[i] = 0;
        if ((e = target(x, x->old, x->parent, enc)) != AA_OK) return e;
        e = x->fs->info(x->fs->ctx, x->old, &x->tmpinfo);
        if (e == AA_E_NOTFOUND) e = x->fs->mkdir(x->fs->ctx, x->old);
        else if (!e && x->tmpinfo.kind != AF_KIND_DIR) e = AA_E_PATH;
        if (e) return e;
    }
    x->parentok = 1;
    return AA_OK;
}

static int fatal(int e) { return e == AA_E_FULL || e == AA_E_ABORT || e == AA_E_MEMORY || e == AA_E_WRITE; }

static int setmeta(struct xj *x, const char *full, const struct aa_info *in, int what, const char *rel)
{
    if (x->fs->set_info(x->fs->ctx, full, in, what)) { x->res->meta++; note(x, AA_N_META, rel, 0); }
    return AA_OK;
}

/* ---- folder stack: date and protection only after the contents ---------- */
static void dirs_leave(struct xj *x, const char *path)
{
    while (x->depth) {
        struct dirmeta *d = &x->dirs[x->depth - 1];
        x->dirpath[d->len] = 0;
        if (path && !strncmp(path, x->dirpath, d->len) && path[d->len] == '/') return;
        memset(&x->tmpinfo, 0, sizeof x->tmpinfo);
        x->tmpinfo.kind = AF_KIND_DIR; x->tmpinfo.prot = d->prot; x->tmpinfo.date = d->date;
        x->tmpinfo.has_mode = d->has_mode; x->tmpinfo.mode = d->mode;
        if (!target(x, x->old, x->dirpath, d->enc))
            setmeta(x, x->old, &x->tmpinfo, AA_SET_DATE | AA_SET_PROT, x->dirpath);
        x->depth--;
    }
}

/* ---- current file -------------------------------------------------------- */
static int put(struct xj *x, const void *p, long n)
{
    long k = x->fs->write(x->fs->ctx, x->out, p, n);
    return k == n ? AA_OK : k < 0 ? (int)k : AA_E_WRITE;
}

static int fill(struct xj *x, aa_u64 to)
{
    int e;
    /* more than the missing blocks can hold cannot have been lost */
    if (to - x->expect > (aa_u64)(x->r.num - x->seen + 1) * x->r.blocksize) return AA_OK;
    while (x->expect < to) {
        long n = to - x->expect > sizeof x->zero ? (long)sizeof x->zero : (long)(to - x->expect);
        if ((e = put(x, x->zero, n)) != AA_OK || (e = rd_poll(&x->r)) != AA_OK) return e;
        x->expect += (aa_u32)n;
    }
    return AA_OK;
}

static int file_close(struct xj *x)
{
    struct aa_fs *fs = x->fs;
    struct entry *e = &x->e;
    int r = AA_OK, k, prot = 0;
    x->active = 0;
    done(x, x->num);
    if (x->skip) return AA_OK;
    if (x->out) {
        r = fs->close(fs->ctx, x->out);
        x->out = 0;
        if (r) { fs->remove(fs->ctx, x->tmp); return r; }
    }
    if (x->bad) {
        x->res->damaged++;
        if (x->o->dst && x->o->keep_damaged) {
            long n = (long)strlen(e->path);
            for (k = 0; k < 10; k++) {
                memcpy(x->alt, e->path, (size_t)n);
                strcpy(x->alt + n, ".damaged");
                if (k) { x->alt[n + 8] = (char)('0' + k); x->alt[n + 9] = 0; }
                if (n + 9 > AF_PATHMAX || target(x, x->full, x->alt, e->info.enc)) break;
                if (fs->info(fs->ctx, x->full, &x->tmpinfo) == AA_OK) continue;
                if (fs->rename(fs->ctx, x->tmp, x->full)) break;
                setmeta(x, x->full, &e->info, AA_SET_COMMENT | AA_SET_DATE, e->path);
                note(x, AA_N_KEPT, x->alt, 0);
                return AA_OK;
            }
        }
        if (x->o->dst && x->o->keep_damaged && !beside(x, x->full, e->path, e->info.enc) &&
            !fs->rename(fs->ctx, x->tmp, x->full)) note(x, AA_N_KEPT, x->alt, 0);  /* name too long for the suffix */
        else if (x->o->dst) fs->remove(fs->ctx, x->tmp);
        note(x, AA_N_DAMAGED, e->path, 0);
        return AA_OK;
    }
    if (x->o->dst) {
        if (x->replace) {
            /* give up the existing file only when the new one is complete */
            if ((r = beside(x, x->old, e->path, e->info.enc)) == AA_OK) {
                prot = !fs->info(fs->ctx, x->full, &x->keepinfo);
                memset(&x->tmpinfo, 0, sizeof x->tmpinfo);
                x->tmpinfo.kind = AF_KIND_FILE;
                /* still protected: it could not be deleted later */
                r = fs->set_info(fs->ctx, x->full, &x->tmpinfo, AA_SET_PROT);
                if (!r) r = fs->rename(fs->ctx, x->full, x->old);
            }
        }
        k = 0;
        if (!r && (r = fs->rename(fs->ctx, x->tmp, x->full)) != AA_OK && x->replace)
            k = fs->rename(fs->ctx, x->old, x->full);
        if (r) {
            /* the old file stays as it was, protection included */
            if (prot) fs->set_info(fs->ctx, k ? x->old : x->full, &x->keepinfo, AA_SET_PROT);
            if (k) note(x, AA_N_OLDNAME, x->alt, 0);
            fs->remove(fs->ctx, x->tmp);
            x->res->failed++;
            note(x, AA_N_CREATE, e->path, 0);
            return AA_OK;
        }
        if (x->replace && fs->remove(fs->ctx, x->old)) note(x, AA_N_LEFTOVER, x->alt, 0);
        setmeta(x, x->full, &e->info, AA_SET_COMMENT | AA_SET_DATE | AA_SET_PROT, e->path);
    }
    x->res->files++;
    x->res->bytes += x->expect;
    return AA_OK;
}

/* open the target for x->e; if that fails the file is skipped */
static int file_open(struct xj *x)
{
    struct aa_fs *fs = x->fs;
    struct entry *e = &x->e;
    int r;
    x->active = 1; x->skip = x->bad = x->replace = 0; x->expect = 0; x->out = 0;
    if (!x->o->dst) return AA_OK;
    r = need_parent(x, e->path, e->info.enc);
    if (!r) r = target(x, x->full, e->path, e->info.enc);
    if (!r && fs->info(fs->ctx, x->full, &x->tmpinfo) == AA_OK) {
        if (x->tmpinfo.kind != AF_KIND_FILE) r = AA_E_EXISTS;
        else if (x->o->overwrite == AA_OVER_REPLACE ||
                 (x->o->overwrite == AA_OVER_ASK && x->env->ask &&
                  x->env->ask(x->env->ctx, AA_ASK_OVERWRITE, e->path, 0, 0, 0) == AA_YES)) x->replace = 1;
        else {
            x->res->skipped++; x->skip = 1;
            note(x, AA_N_EXISTS, e->path, 0);
            return AA_OK;
        }
    }
    if (!r) r = beside(x, x->tmp, e->path, e->info.enc);
    if (!r) {
        r = fs->open(fs->ctx, x->tmp, 1, &x->out);
        if (r) x->out = 0;
    }
    if (r) {
        x->skip = 1;
        if (fatal(r)) return r;
        x->res->failed++;
        note(x, AA_N_CREATE, e->path, 0);
    }
    return AA_OK;
}

static int do_entry(struct xj *x, const struct rec *rc)
{
    struct entry *e = &x->e;
    struct aa_fs *fs = x->fs;
    int r;
    x->num = rc->num;
    if (!rec_entry(rc, e)) {
        x->res->failed++; done(x, rc->num);
        note(x, AA_N_REJECTED, e->path, rc->num);
        x->active = 0;
        return AA_OK;
    }
    x->r.prog.path = e->path;
    x->r.prog.file_done = 0; x->r.prog.file_size = e->info.kind == AF_KIND_FILE ? e->info.size : 0;
    x->r.prog.entries++;
    dirs_leave(x, e->path);
    if (!selected(x, e)) { done(x, rc->num); x->active = 1; x->skip = 1; return AA_OK; }
    if (e->info.kind == AF_KIND_FILE) return file_open(x);
    x->active = 0;
    done(x, rc->num);
    if (e->info.kind == AF_KIND_LINK) {
        if (x->o->dst) x->nlinks++; else x->res->links++;
        return AA_OK;
    }
    if (x->o->dst) {
        r = need_parent(x, e->path, e->info.enc);
        if (!r) r = target(x, x->full, e->path, e->info.enc);
        if (!r) {
            r = fs->info(fs->ctx, x->full, &x->tmpinfo);
            if (r == AA_E_NOTFOUND) r = fs->mkdir(fs->ctx, x->full);
            else if (!r && x->tmpinfo.kind != AF_KIND_DIR) r = AA_E_EXISTS;
        }
        if (r) {
            if (fatal(r)) return r;
            x->res->failed++;
            note(x, AA_N_CREATE, e->path, 0);
            return AA_OK;
        }
        if (e->info.comment_len || e->info.has_owner) setmeta(x, x->full, &e->info, AA_SET_COMMENT, e->path);
        if (x->depth <= AF_DEPTHMAX) {
            struct dirmeta *d = &x->dirs[x->depth++];
            d->len = (aa_u16)strlen(e->path); d->prot = e->info.prot; d->date = e->info.date;
            d->enc = e->info.enc; d->has_mode = e->info.has_mode; d->mode = e->info.mode;
            strcpy(x->dirpath, e->path);
        }
    }
    x->res->dirs++;
    return AA_OK;
}

/* Find entry num in the catalog (only after damage, so it may be slow).
 * Leaves the reader on the block that was loaded before. */
static int lookup(struct xj *x, aa_u32 num, int *found)
{
    struct reader *r = &x->r;
    aa_u64 back = r->blkpos;
    int e, q = r->quiet;
    *found = 0;
    if (!x->hasend) return AA_OK;
    r->quiet = 1;
    rd_seek(r, r->end.catpos);
    while (!*found && (e = rd_block(r)) == AA_OK && r->type == AF_BLK_CATALOG) {
        aa_u32 off = 0;
        struct rec rc;
        rc.num = 0;
        while (rec_next(r->raw, r->rawlen, &off, &rc) > 0)
            if (rc.num == num && rec_catalog(&rc, &x->c)) { *found = 1; break; }
        if (rc.num > num) break;
    }
    rd_seek(r, back);
    e = rd_block(r);
    r->quiet = q;
    return e == AA_EOF || (!e && r->blkpos != back) ? AA_E_READ : e;
}

static int do_data(struct xj *x, const struct rec *rc)
{
    aa_u64 at;
    long n = (long)rc->len - AF_DATAFIX;
    int e;
    if (n < 1) return AA_OK;
    at = get64(rc->body);
    if (!x->active || x->num != rc->num) {
        int found = 0;
        if (x->active && (e = (x->bad = 1, file_close(x))) != AA_OK) return e;
        /* the entry itself was lost */
        x->num = rc->num;
        if (isdone(x, rc->num) || !x->o->dst || !x->o->keep_damaged) return AA_OK;
        /* the same block is back in r.raw afterwards */
        if ((e = lookup(x, rc->num, &found)) != AA_OK) return e;
        if (!found || x->c.info.kind != AF_KIND_FILE || !selected(x, &x->c)) return AA_OK;
        x->e = x->c;
        dirs_leave(x, x->e.path);
        if ((e = file_open(x)) != AA_OK) return e;
        x->bad = 1;
        x->seen = 0;
    }
    if (x->skip) { x->seen = x->r.num; return AA_OK; }
    if (at != x->expect) {
        x->bad = 1;
        if (at < x->expect) return AA_OK;       /* can only be forged */
        if (x->o->dst && x->o->keep_damaged && (e = fill(x, at)) != AA_OK) return e;
        if (at != x->expect && x->o->keep_damaged) return AA_OK;
    }
    if (x->o->dst && (!x->bad || x->o->keep_damaged) && (e = put(x, rc->body + AF_DATAFIX, n)) != AA_OK) return e;
    x->expect = at + (aa_u32)n;
    x->seen = x->r.num;
    x->r.prog.bytes += (aa_u32)n;
    x->r.prog.file_done = x->expect;
    return AA_OK;
}

static int do_end(struct xj *x, const struct rec *rc)
{
    aa_u64 size;
    aa_u32 st;
    int e;
    if (rc->len < AF_FILEENDLEN) return AA_OK;
    if (!x->active || x->num != rc->num) {
        if (x->active) { x->bad = 1; return file_close(x); }
        return AA_OK;
    }
    size = get64(rc->body); st = get32(rc->body + 8);
    if (x->skip) { x->active = 0; done(x, x->num); return AA_OK; }
    if (size != x->expect) {
        x->bad = 1;
        if (x->o->dst && x->o->keep_damaged && size > x->expect && (e = fill(x, size)) != AA_OK) return e;
    }
    if (!x->bad && st && !x->o->write_info && (!x->o->dst || st == AF_ST_CHANGED)) {
        x->res->warnings++;             /* the archive is fine, but the file was not */
        note(x, AA_N_INCOMPLETE_SRC, x->e.path, st);
    } else if (!x->bad && x->o->dst && (st == AF_ST_READERR || st == AF_ST_UNREADABLE)) {
        /* the archive is fine, but the backup only had a part of the file */
        note(x, AA_N_INCOMPLETE_SRC, x->e.path, st);
        x->res->warnings++;
        if (st == AF_ST_UNREADABLE || !x->o->keep_damaged) {
            x->fs->close(x->fs->ctx, x->out); x->out = 0;
            x->fs->remove(x->fs->ctx, x->tmp);
            x->active = 0; done(x, x->num);
            return AA_OK;
        }
        x->bad = 1;
        e = file_close(x);
        x->res->damaged--;          /* not damage of the archive */
        return e;
    }
    return file_close(x);
}

/* records of a data block from off; 1 = got past x->last */
static int data_block(struct xj *x, aa_u32 off)
{
    struct rec rc;
    int k, e = AA_OK;
    while ((k = rec_next(x->r.raw, x->r.rawlen, &off, &rc)) > 0) {
        if (rc.kind == AF_REC_INFO || rc.kind >= 128 || rc.num < x->first) continue;
        if (rc.num > x->last) return 1;
        if (rc.kind == AF_REC_ENTRY) {
            if (x->active) { x->bad |= !x->skip; e = file_close(x); }
            if (!e) e = do_entry(x, &rc);
        } else if (rc.kind == AF_REC_DATA) e = do_data(x, &rc);
        else if (rc.kind == AF_REC_FILEEND) e = do_end(x, &rc);
        if (e) return e;
    }
    if (k < 0) {        /* CRC correct, structure not: not an honest archive */
        x->res->defects++;
        note(x, AA_N_BLOCK, 0, x->r.num);
    }
    return AA_OK;
}

/* Remember or restore the date of the folder of rel when something is still
 * created in it after dirs_leave() */
static void parent_date(struct xj *x, const char *rel, int enc, struct aa_info *keep, int restore)
{
    const char *s = strrchr(rel, '/');
    long n = s ? (long)(s - rel) : 0;
    if (!restore) keep->kind = 0;
    if (!n || (restore && !keep->kind)) return;
    memcpy(x->alt, rel, (size_t)n); x->alt[n] = 0;
    if (target(x, x->old, x->alt, enc)) return;
    if (restore) x->fs->set_info(x->fs->ctx, x->old, keep, AA_SET_DATE);
    else if (x->fs->info(x->fs->ctx, x->old, keep)) keep->kind = 0;
}

/* x->c is in the catalog but never appeared. Folders can be created anyway,
 * only comment and owner are missing then. */
static int lost(struct xj *x)
{
    struct entry *c = &x->c;
    int r = AA_OK;
    done(x, x->num);
    if (c->info.kind != AF_KIND_DIR) {
        x->res->lost++;
        note(x, AA_N_LOST, c->path, 0);
        return AA_OK;
    }
    if (x->o->dst) {
        r = need_parent(x, c->path, c->info.enc);
        if (!r) r = target(x, x->full, c->path, c->info.enc);
        if (!r) {
            r = x->fs->info(x->fs->ctx, x->full, &x->tmpinfo);
            if (r == AA_E_NOTFOUND) {
                parent_date(x, c->path, c->info.enc, &x->keepinfo, 0);
                r = x->fs->mkdir(x->fs->ctx, x->full);
                parent_date(x, c->path, c->info.enc, &x->keepinfo, 1);
            } else if (!r && x->tmpinfo.kind != AF_KIND_DIR) r = AA_E_EXISTS;
        }
        if (r) {
            if (fatal(r)) return r;
            x->res->failed++;
            note(x, AA_N_CREATE, c->path, 0);
            return AA_OK;
        }
        setmeta(x, x->full, &c->info, AA_SET_DATE | AA_SET_PROT, c->path);
    }
    x->res->dirs++;
    note(x, AA_N_META, c->path, 0);
    return AA_OK;
}

static int cat_block(struct xj *x)
{
    struct rec rc;
    aa_u32 off = 0;
    int k, e;
    x->ncat++;
    while ((k = rec_next(x->r.raw, x->r.rawlen, &off, &rc)) > 0) {
        if (!rec_catalog(&rc, &x->c)) {
            if (rc.kind < 128) x->res->defects++;
            continue;
        }
        x->ncatrec++;
        if (isdone(x, rc.num)) continue;
        x->num = rc.num;
        if (!selected(x, &x->c)) done(x, rc.num);
        else if ((e = lost(x)) != AA_OK) return e;
    }
    if (k < 0) x->res->defects++;
    return AA_OK;
}

/* whole archive in order */
static int run_all(struct xj *x)
{
    struct reader *r = &x->r;
    aa_u32 ndata = 0;
    int e, ended = 0;
    x->first = 1; x->last = AF_NONE - 1;
    rd_seek(r, 0);
    while ((e = rd_block(r)) == AA_OK) {
        if (r->type == AF_BLK_DATA) {
            ndata++;
            if ((e = data_block(x, 0)) > 0) { x->res->defects++; note(x, AA_N_BLOCK, 0, r->num); e = AA_OK; }     /* forged number */
        }
        else {
            if (x->active) { x->bad |= !x->skip; e = file_close(x); }
            if (r->type == AF_BLK_CATALOG) { if (!e) e = cat_block(x); }
            else {
                ended = 1;
                if (!x->hasend) {               /* segment supplied later */
                    int k = rd_end(r);
                    if (k < 0) return k;
                    x->hasend = k;
                }
                break;
            }
        }
        if (e) return e;
    }
    if (e < 0) return e;
    if (x->active) { x->bad |= !x->skip; if ((e = file_close(x)) != AA_OK) return e; }
    x->res->has_end = (aa_u8)(ended && x->hasend);
    if (!x->hasend) note(x, AA_N_NOEND, 0, 0);
    if (x->hasend && ended) {
        if (x->ncat != r->end.ncat) note(x, AA_N_NOCATALOG, 0, 0);
        if ((x->ncat != r->end.ncat || ndata != r->end.ndata || x->ncatrec != r->end.entries) && !x->res->defects) x->res->defects++;
    } else note(x, AA_N_NOCATALOG, 0, 0);
    return AA_OK;
}

/* selection by catalog: adjacent hits in one go */
static int run_selected(struct xj *x)
{
    struct reader *r = &x->r;
    aa_u64 cb, want, scb;
    aa_u32 off = 0, coff, woff, scoff;
    struct rec rc;
    int e, k;
    rd_seek(r, r->end.catpos);
    e = rd_block(r);
    while (e == AA_OK && r->type == AF_BLK_CATALOG) {
        coff = off;
        k = rec_next(r->raw, r->rawlen, &off, &rc);
        if (k <= 0) { off = 0; e = rd_block(r); continue; }
        if (!rec_catalog(&rc, &x->c) || !selected(x, &x->c)) continue;
        /* remember the start of a run, find its end */
        scb = r->blkpos; scoff = coff;
        want = x->c.blkpos; woff = x->c.off;
        x->first = x->last = rc.num;
        for (;;) {
            k = rec_next(r->raw, r->rawlen, &off, &rc);
            if (k <= 0) {
                off = 0;
                e = rd_block(r);
                if (e < 0) return e;
                if (e || r->type != AF_BLK_CATALOG) break;
                continue;
            }
            /* descending numbers exist only in forged catalogs; without this check
             * the loop below would never advance */
            if (rc.num <= x->last || !rec_catalog(&rc, &x->c) || !selected(x, &x->c)) break;
            x->last = rc.num;
        }
        rd_seek(r, want);
        while ((e = rd_block(r)) == AA_OK && r->type == AF_BLK_DATA) {
            e = data_block(x, r->blkpos == want ? woff : 0);
            if (e) break;
        }
        if (e < 0) return e;
        if (x->active) { x->bad |= !x->skip; if ((e = file_close(x)) != AA_OK) return e; }
        dirs_leave(x, 0);
        /* back to the catalog: name what is missing */
        rd_seek(r, scb);
        off = scoff;
        e = rd_block(r);
        cb = r->blkpos;
        if (!e && cb != scb) off = 0;
        while (e == AA_OK && r->type == AF_BLK_CATALOG) {
            coff = off;
            k = rec_next(r->raw, r->rawlen, &off, &rc);
            if (k <= 0) { off = 0; e = rd_block(r); continue; }
            if (rc.num > x->last) { off = coff; break; }
            if (rec_catalog(&rc, &x->c) && !isdone(x, rc.num)) {
                x->num = rc.num;
                if ((k = lost(x)) != AA_OK) return k;
            }
        }
    }
    /* a part of the catalog is gone: there may have been more to restore */
    if (e >= 0 && r->damage && !x->res->defects) { x->res->defects++; note(x, AA_N_NOCATALOG, 0, 0); }
    return e < 0 ? e : AA_OK;
}

static int make_links(struct xj *x)
{
    struct reader *r = &x->r;
    struct aa_fs *fs = x->fs;
    aa_u32 off = 0, o, seen = 0;
    aa_u64 cb;
    struct rec rc;
    int e, k;
    if (!x->hasend) { note(x, AA_N_LINK_SKIPPED, 0, x->nlinks); x->res->failed += x->nlinks; return AA_OK; }
    r->quiet = 1;
    rd_seek(r, r->end.catpos);
    e = rd_block(r);
    while (e == AA_OK && r->type == AF_BLK_CATALOG) {
        k = rec_next(r->raw, r->rawlen, &off, &rc);
        if (k <= 0) { off = 0; e = rd_block(r); continue; }
        if (!rec_catalog(&rc, &x->c) || x->c.info.kind != AF_KIND_LINK || !selected(x, &x->c)) continue;
        cb = r->blkpos;
        rd_seek(r, x->c.blkpos);
        e = rd_block(r);
        if (e < 0) return e;
        o = x->c.off;
        k = 0;
        if (!e && r->blkpos == x->c.blkpos && r->type == AF_BLK_DATA && o < r->rawlen &&
            rec_next(r->raw, r->rawlen, &o, &rc) > 0 && rc.kind == AF_REC_ENTRY && rec_entry(&rc, &x->e) &&
            x->e.info.kind == AF_KIND_LINK) {
            seen++;
            x->parentok = 0;            /* may have become a link meanwhile */
            if (!need_parent(x, x->e.path, x->e.info.enc) && !target(x, x->full, x->e.path, x->e.info.enc)) {
                if (fs->info(fs->ctx, x->full, &x->tmpinfo) == AA_OK) {
                    x->res->skipped++; note(x, AA_N_EXISTS, x->e.path, 0); k = 1;
                } else {
                    parent_date(x, x->e.path, x->e.info.enc, &x->keepinfo, 0);
                    k = fs->makelink(fs->ctx, x->full, x->e.link);
                    if (k == AA_E_UNSUPPORTED) {        /* not a fault of the archive */
                        x->res->skipped++;
                        note(x, AA_N_LINK_SKIPPED, x->e.path, 1);
                        k = 1;
                    } else if (!k) { x->res->links++; k = 1; }
                    else k = 0;
                    parent_date(x, x->e.path, x->e.info.enc, &x->keepinfo, 1);
                }
            }
            if (!k) { x->res->failed++; note(x, AA_N_LINK_SKIPPED, x->e.path, 1); }
        }                       /* else: the loss has been reported already */
        rd_seek(r, cb);
        e = rd_block(r);
    }
    if (e >= 0 && seen < x->nlinks) {   /* segment no longer there */
        x->res->failed += x->nlinks - seen;
        note(x, AA_N_LINK_SKIPPED, 0, x->nlinks - seen);
    }
    return e < 0 ? e : AA_OK;
}

/* ---- backup.sum ------------------------------------------------------------ */
static void line(struct xj *x, const char *s)
{
    long n = (long)strlen(s);
    if (x->infoerr) return;
    x->infocrc = aa_crc32(x->infocrc, s, n);
    if (x->fs->write(x->fs->ctx, x->info, s, n) != n) x->infoerr = 1;
}

static char *dec(char *p, aa_u32 v, int w)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n < w) t[n++] = '0';
    while (n) *p++ = t[--n];
    return p;
}

static char *hex(char *p, aa_u32 v)
{
    int i;
    for (i = 28; i >= 0; i -= 4) *p++ = "0123456789ABCDEF"[v >> i & 15];
    return p;
}

static void number(struct xj *x, const char *key, aa_u32 v)
{
    char b[40], *p;
    strcpy(b, key);
    p = dec(b + strlen(b), v, 1);
    *p++ = '\n'; *p = 0;
    line(x, b);
}

static void segline(void *ctx, const struct seg *s, aa_u32 size, aa_u32 crc)
{
    struct xj *x = ctx;
    char b[48], *p = b;
    const char *q, *name = s->path;
    if (!x->info) return;
    strcpy(p, "segment="); p += 8;
    p = dec(p, s->no, 1); *p++ = ' ';
    p = dec(p, size, 1); *p++ = ' ';
    p = hex(p, crc); *p++ = ' '; *p = 0;
    line(x, b);
    for (q = name; *q; q++) if (*q == '/' || *q == ':' || *q == '\\') name = q + 1;
    line(x, name);
    line(x, "\n");
}

static void datestr(char *p, const struct aa_date *d)
{
    /* days since 1.1.1978 to year/month/day */
    static const aa_u8 ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    aa_u32 n = d->days, y = 1978, m = 0, leap, k;
    if (n > 100000) n = 0;
    for (;;) {
        leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
        if (n < 365 + leap) break;
        n -= 365 + leap; y++;
    }
    while (n >= (k = ml[m] + (m == 1 ? leap : 0))) { n -= k; m++; }
    p = dec(p, y, 4); *p++ = '-'; p = dec(p, m + 1, 2); *p++ = '-'; p = dec(p, n + 1, 2);
    *p++ = ' '; p = dec(p, d->mins / 60 % 24, 2); *p++ = ':'; p = dec(p, d->mins % 60, 2);
    *p++ = ':'; p = dec(p, d->ticks / 50 % 60, 2); *p = 0;
}

static int info_begin(struct xj *x)
{
    struct aa_date d;
    char b[80], *p;
    int e = x->fs->join(x->fs->ctx, x->infopath, AA_FULLPATH, x->o->src, "backup.new", AF_ENC_AMIGA);
    if (e) return e;
    if (x->fs->info(x->fs->ctx, x->infopath, &x->tmpinfo) == AA_OK) return AA_E_EXISTS;
    if ((e = x->fs->open(x->fs->ctx, x->infopath, 1, &x->info)) != AA_OK) { x->info = 0; return e; }
    line(x, SUM_MAGIC "\nid=");
    p = hex(b, (aa_u32)(x->r.id >> 32)); p = hex(p, (aa_u32)x->r.id); strcpy(p, "\n");
    line(x, b);
    line(x, "program=" AA_NAME " " AA_VERSION "\ndate=");
    x->env->now(x->env->ctx, &d);
    datestr(b, &d); line(x, b); line(x, "\n");
    line(x, "compression=");
    aa_compression_text(b, x->res->methods, x->res->detail);
    line(x, b); line(x, "\n");
    number(x, "entries=", x->r.end.entries);
    number(x, "errors=", x->r.end.bad);
    number(x, "segments=", x->r.end.segments);
    x->r.segdone = segline; x->r.segctx = x;
    return AA_OK;
}

static int info_finish(struct xj *x, int ok)
{
    char b[24], *p;
    int e = AA_OK;
    if (!x->info) return AA_OK;
    if (ok) { strcpy(b, "crc="); p = hex(b + 4, x->infocrc); *p++ = '\n'; *p = 0; line(x, b); }
    if (x->fs->close(x->fs->ctx, x->info) || x->infoerr) e = AA_E_WRITE;
    x->info = 0;
    if (!e && ok) {
        e = x->fs->join(x->fs->ctx, x->full, AA_FULLPATH, x->o->src, SUM_NAME, AF_ENC_AMIGA);
        if (!e && x->fs->info(x->fs->ctx, x->full, &x->tmpinfo) == AA_OK) x->fs->remove(x->fs->ctx, x->full);
        if (!e) e = x->fs->rename(x->fs->ctx, x->infopath, x->full);
        if (!e) { x->res->verified = 1; return AA_OK; }
    }
    x->fs->remove(x->fs->ctx, x->infopath);
    return e;
}

/* does this file match the archive? */
static int sum_matches(struct xj *x, const char *name)
{
    char ln[64], id[24], *p;
    aa_u8 b[256];
    void *h;
    long n, i;
    aa_u32 crc = 0, before = 0, fill = 0;
    int idok = 0, crcok = 0, first = 1, magic = 0;
    if (x->fs->join(x->fs->ctx, x->full, AA_FULLPATH, x->o->src, name, AF_ENC_AMIGA) ||
        x->fs->open(x->fs->ctx, x->full, 0, &h)) return 0;
    strcpy(id, "id="); p = hex(id + 3, (aa_u32)(x->r.id >> 32)); p = hex(p, (aa_u32)x->r.id); *p = 0;
    while ((n = x->fs->read(x->fs->ctx, h, b, sizeof b)) > 0)
        for (i = 0; i < n; i++) {
            crc = aa_crc32(crc, b + i, 1);
            if (b[i] != '\n') { if (fill < sizeof ln - 1) ln[fill++] = (char)b[i]; continue; }
            ln[fill] = 0; fill = 0;
            if (first) magic = !strcmp(ln, SUM_MAGIC);
            first = 0;
            if (!strcmp(ln, id)) idok = 1;
            if (!strncmp(ln, "crc=", 4)) { char c[12]; *hex(c, before) = 0; crcok = !strcmp(ln + 4, c); }
            before = crc;
        }
    x->fs->close(x->fs->ctx, h);
    return magic && idok && crcok;
}
static int info_check(struct xj *x) { return sum_matches(x, SUM_NAME) || sum_matches(x, SUM_OLD); }

/* ---- entry points -------------------------------------------------------- */
int aa_extract(struct aa_fs *fs, struct aa_env *env, const struct aa_extract_opt *o,
               struct aa_result *res)
{
    struct xj *x;
    int e, e2;
    memset(res, 0, sizeof *res);
    if (o->write_info && (o->dst || o->nselect)) return AA_E_PARAM;
    if (!(x = env->alloc(env->ctx, sizeof *x))) return AA_E_MEMORY;
    memset(x, 0, sizeof *x);
    x->fs = fs; x->env = env; x->o = o; x->res = res;
    e = rd_open(&x->r, fs, env, o->src, o->id, res);
    if (!e) {
        x->hasend = rd_end(&x->r);
        if (x->hasend < 0) { e = x->hasend; x->hasend = 0; }
    }
    if (!e) {
        res->has_end = (aa_u8)x->hasend;
        x->nbits = x->hasend && x->r.end.entries < BITS_MAX ? (x->r.end.entries | 7) + 1 : BITS_DEFAULT;
        x->bits = env->alloc(env->ctx, (long)(x->nbits / 8 + 1));
        if (!x->bits && x->nbits > BITS_DEFAULT) {
            x->nbits = BITS_DEFAULT;
            x->bits = env->alloc(env->ctx, (long)(x->nbits / 8 + 1));
        }
        if (x->bits) memset(x->bits, 0, x->nbits / 8 + 1);
        else e = AA_E_MEMORY;
    }
    if (!e && o->nselect) {
        if ((x->hits = env->alloc(env->ctx, o->nselect)) != 0) memset(x->hits, 0, (size_t)o->nselect);
        else e = AA_E_MEMORY;
    }
    if (!e && o->write_info) { if (x->hasend) e = info_begin(x); }
    else if (!e) res->verified = (aa_u8)info_check(x);
    if (!e) {
        e = o->nselect && x->hasend ? run_selected(x) : run_all(x);
        if (x->out) { fs->close(fs->ctx, x->out); x->out = 0; fs->remove(fs->ctx, x->tmp); }
        if (!e && x->nlinks) e = make_links(x);
        if (o->dst) dirs_leave(x, 0);
        res->packed = x->r.end.total;
        res->segments = x->r.nseg;
    }
    e2 = info_finish(x, !e && AA_CLEAN(res));
    if (!e) e = e2;
    if (x->hits) {
        int i, k;
        for (i = 0; !e && i < o->nselect; i = k) {
            int hit = x->hits[i];
            for (k = i + 1; k < o->nselect && o->select_alt && o->select_alt[k]; k++) hit |= x->hits[k];
            if (!hit) { res->warnings++; note(x, AA_N_NOMATCH, o->select[i], 0); }
        }
        env->free(env->ctx, x->hits, o->nselect);
    }
    if (x->bits) env->free(env->ctx, x->bits, (long)(x->nbits / 8 + 1));
    rd_close(&x->r);
    env->free(env->ctx, x, sizeof *x);
    return e;
}

/* information about the source from the first record */
static void read_source(struct reader *r, struct aa_result *res)
{
    struct rec rc;
    aa_u32 off = 0, o = 0;
    int q = r->quiet;
    r->quiet = 1;
    rd_seek(r, 0);
    if (rd_block(r) == AA_OK && r->type == AF_BLK_DATA && rec_next(r->raw, r->rawlen, &off, &rc) > 0 &&
        rc.kind == AF_REC_INFO)
        while (o + 4 <= rc.len) {
            aa_u32 id = get16(rc.body + o), n = get16(rc.body + o + 2);
            o += 4;
            if (n > rc.len - o) break;
            if (id == AF_TLV_FILESYSTEM && n == 4) res->fstype = get32(rc.body + o);
            o += n;
        }
    r->quiet = q; r->damage = 0;
    rd_seek(r, 0);
}

void aa_fstype_text(char *out, aa_u32 t)
{
    static const char *const dos[] = { "OFS", "FFS", "OFS", "FFS", "OFS", "FFS", "OFS long names", "FFS long names" };
    aa_u8 b[4];
    int i;
    const char *n = "";
    put32(b, t);
    if (t >> 8 == 0x444F53u && b[3] < 8) n = dos[b[3]];
    else if (t >> 8 == 0x504653u || t >> 8 == 0x504453u) n = "PFS";
    else if (t >> 8 == 0x534653u) n = "SFS";
    else if (t >> 8 == 0x4D5344u || t >> 8 == 0x464154u) n = "FAT";
    else if (t >> 8 == 0x52414Du) n = "RAM disk";
    strcpy(out, n); out += strlen(out);
    if (*n) { *out++ = ' '; *out++ = '('; }
    for (i = 0; i < 4; i++) {
        if (b[i] > 32 && b[i] < 127) *out++ = (char)b[i];
        else { *out++ = '\\'; if (b[i] > 99) *out++ = (char)('0' + b[i] / 100); if (b[i] > 9) *out++ = (char)('0' + b[i] / 10 % 10); *out++ = (char)('0' + b[i] % 10); }
    }
    if (*n) *out++ = ')';
    *out = 0;
}

int aa_list(struct aa_fs *fs, struct aa_env *env, const char *src, aa_u64 id,
            void (*show)(void *ctx, const struct aa_listed *e), void *ctx, struct aa_result *res)
{
    struct { struct reader r; struct entry e; struct aa_listed l; } *x;
    int e;
    memset(res, 0, sizeof *res);
    if (!(x = env->alloc(env->ctx, sizeof *x))) return AA_E_MEMORY;
    memset(x, 0, sizeof *x);
    e = rd_open(&x->r, fs, env, src, id, res);
    if (!e) {
        int cat;
        read_source(&x->r, res);
        cat = rd_end(&x->r);
        if (cat < 0) { rd_close(&x->r); env->free(env->ctx, x, sizeof *x); return cat; }
        res->has_end = (aa_u8)cat;
        res->packed = cat ? x->r.end.total : 0;
        if (cat) rd_seek(&x->r, x->r.end.catpos);
        else if (env->note) env->note(env->ctx, AA_N_NOEND, 0, 0);
        while ((e = rd_block(&x->r)) == AA_OK && x->r.type != AF_BLK_END) {
            aa_u32 off = 0;
            struct rec rc;
            if (!cat && x->r.type != AF_BLK_DATA) break;
            while (rec_next(x->r.raw, x->r.rawlen, &off, &rc) > 0) {
                if (cat ? !rec_catalog(&rc, &x->e) : rc.kind != AF_REC_ENTRY || !rec_entry(&rc, &x->e)) continue;
                if (x->e.info.kind == AF_KIND_FILE) { res->files++; res->bytes += x->e.info.size; }
                else if (x->e.info.kind == AF_KIND_DIR) res->dirs++;
                else res->links++;
                x->l.path = x->e.path; x->l.info = x->e.info; x->l.status = x->e.status;
                show(ctx, &x->l);
            }
        }
        if (e == AA_EOF) e = AA_OK;
        if (!e && cat) {                /* all segments there? the end block knows */
            aa_u32 no, i;
            for (no = 1, i = 0; no <= x->r.end.segments && res->defects < 1000; no++) {
                while (i < x->r.nseg && x->r.segs[i].no < no) i++;
                if (i < x->r.nseg && x->r.segs[i].no == no) continue;
                res->defects++;
                if (env->note) env->note(env->ctx, AA_N_SEGMENT_MISSING, 0, no);
            }
        }
        if (!e && x->r.damage && !res->defects) {
            res->defects++;
            if (env->note) env->note(env->ctx, AA_N_NOCATALOG, 0, 0);
        }
    }
    rd_close(&x->r);
    env->free(env->ctx, x, sizeof *x);
    return e;
}
