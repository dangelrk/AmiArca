/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * backup.c -- walk the source, write the archive, verify it.
 * All memory is requested at the start.
 */
#include "core.h"
#include "version.h"

#define CATBUF 4096     /* at least one whole record */
#define TMPNAME "backup.tmp"

struct job {
    struct aa_fs *fs;
    struct aa_env *env;
    const struct aa_backup_opt *o;
    struct aa_result *res;
    const struct aa_codec *codec;
    struct aa_progress prog;
    aa_u32 bs, used;            /* used: bytes used in the raw block */
    aa_u8 *rawmem, *pkmem, *raw;        /* raw = rawmem + AF_BLKHEAD */
    void *work;
    long rawsize, pksize, worksize;
    aa_u32 nblk, ndata;
    void *cat;                  /* temporary catalog file */
    int catmade;
    int count;                  /* aa_count: only look, write nothing */
    aa_u32 catused, num;
    struct segw w;
    int depth;
    void *dirs[AF_DEPTHMAX + 1];
    aa_u16 plen[AF_DEPTHMAX + 1];
    struct aa_info info, after;
    char name[260];
    char rel[AF_PATHMAX + 2];
    char full[AA_FULLPATH], catpath[AA_FULLPATH];
    char link[AF_LINKMAX + 1];
    aa_u8 catbuf[CATBUF];
};

static void note(struct job *j, int code, const char *path, aa_u32 num)
{
    if (j->env->note && !j->count) j->env->note(j->env->ctx, code, path, num);
}

static int poll(struct job *j)
{
    j->prog.path = j->rel; j->prog.bytes = j->res->bytes;
    j->prog.entries = j->num; j->prog.segment = j->w.n;
    return j->env->poll && j->env->poll(j->env->ctx, &j->prog) ? AA_E_ABORT : AA_OK;
}

/* pack the raw block and write it */
static int flush(struct job *j, int type)
{
    aa_u8 *b = j->rawmem;
    aa_u32 n = j->used, stored = n, method = AF_STORE, crc;
    int e, always;
    const struct aa_codec *c = j->codec;
    /* the catalog stays readable everywhere, so every system can list the files */
    if (c && c->external && type == AF_BLK_CATALOG && !(c->ext && c->ext->catalog)) c = aa_codec_find(AF_LZ4);
    always = c && c->ext && c->ext->always;
    if (!n) return AA_OK;
    crc = aa_crc32(0, j->raw, (long)n);
    if (c && type == AF_BLK_DATA) {
        j->prog.slow = 1;
        e = poll(j);
        j->prog.slow = 0;
        if (e) return e;
    }
    if (c && type != AF_BLK_END && (n > 8 || always)) {
        aa_u32 pre = c->external ? 4 : 0, pcrc = crc;
        long k;
        if (c->ext) c->ext->block(j->nblk, type, (aa_u32)j->w.id, &pcrc);
        k = c->pack(j->raw, (long)n, j->pkmem + AF_BLKHEAD + pre,
                    always ? (long)n + c->ext->expand : (long)(n - 1 - pre),
                                j->work, c == j->codec ? j->o->level : 0, j->o->codec_param);
        /* raw data in such an archive could be the very thing nobody may see */
        if (k <= 0 && always) return AA_E_PLUGIN;
        if (k > 0) {
            crc = pcrc;
            b = j->pkmem;
            if (pre) put32(b + AF_BLKHEAD, aa_crc32(0, b + AF_BLKHEAD + pre, k));
            stored = (aa_u32)k + pre;
            method = c->id;
        }
    }
    memcpy(b, "AAbk", 4);
    b[4] = (aa_u8)type; b[5] = (aa_u8)method;
    put16(b + 6, 0);
    put32(b + 8, j->nblk);
    put32(b + 12, n);
    put32(b + 16, stored);
    put32(b + 20, (aa_u32)j->w.id);
    put32(b + 24, crc);
    put32(b + 28, aa_crc32(0, b, 28));
    j->nblk++;
    j->used = 0;
    if ((e = segw_block(&j->w, b, AF_BLKHEAD + stored, type == AF_BLK_END)) != AA_OK) return e;
    /* only here both numbers belong together: everything read so far is written */
    j->prog.packed = j->w.pos; j->prog.packed_of = j->res->bytes;
    return AA_OK;
}

/* make room for a record; its position is final afterwards */
static int room(struct job *j, aa_u32 body, int type)
{
    if (j->used + AF_RECHEAD + body > j->bs) return flush(j, type);
    return AA_OK;
}

static aa_u8 *rechead(aa_u8 *p, int kind, aa_u32 num, aa_u32 body)
{
    p[0] = AF_RECMARK; p[1] = (aa_u8)kind; put16(p + 2, 0);
    put32(p + 4, num); put32(p + 8, body);
    return p + AF_RECHEAD;
}

static aa_u8 *tlv(aa_u8 *p, aa_u32 id, const void *d, aa_u32 n)
{
    put16(p, id); put16(p + 2, n);
    memcpy(p + 4, d, n);
    return p + 4 + n;
}

static int catflush(struct job *j)
{
    long k = j->catused ? j->fs->write(j->fs->ctx, j->cat, j->catbuf, (long)j->catused) : 0;
    if (k != (long)j->catused) return k < 0 ? (int)k : AA_E_WRITE;
    j->catused = 0;
    return AA_OK;
}

static int catalog(struct job *j, aa_u64 blkpos, aa_u32 off, aa_u32 status, aa_u64 size)
{
    aa_u32 pl = (aa_u32)strlen(j->rel), n = AF_CATFIX + pl;
    aa_u8 *b;
    if (j->catused + AF_RECHEAD + n > CATBUF) {
        int e = catflush(j);
        if (e) return e;
    }
    b = rechead(j->catbuf + j->catused, AF_REC_CATALOG, j->num, n);
    put64(b, blkpos); put32(b + 8, off); put32(b + 12, status); put64(b + 16, size);
    put32(b + 24, j->info.prot);
    put32(b + 28, j->info.date.days); put32(b + 32, j->info.date.mins); put32(b + 36, j->info.date.ticks);
    b[40] = j->info.kind; b[41] = j->info.enc;
    put16(b + 42, pl);
    memcpy(b + AF_CATFIX, j->rel, pl);
    j->catused += AF_RECHEAD + n;
    return AA_OK;
}

/* contents of a file; errors of the source end up in *status */
static int content(struct job *j, aa_u64 *size, aa_u32 *status)
{
    struct aa_fs *fs = j->fs;
    void *h;
    aa_u64 off = 0;
    int e = fs->open(fs->ctx, j->full, 0, &h);
    *size = 0;
    j->prog.file_done = 0; j->prog.file_size = j->info.size;
    if (e) { *status = AF_ST_UNREADABLE; return e == AA_E_ABORT || e == AA_E_MEMORY ? e : AA_OK; }
    for (;;) {
        aa_u32 left;
        long n;
        aa_u8 *p;
        /* a small rest at the end of a block is not worth a record */
        if (j->used && j->bs - j->used < AF_RECHEAD + AF_DATAFIX + 256)
            if ((e = flush(j, AF_BLK_DATA)) != AA_OK) break;
        left = j->bs - j->used - AF_RECHEAD - AF_DATAFIX;
        p = j->raw + j->used;
        n = fs->read(fs->ctx, h, p + AF_RECHEAD + AF_DATAFIX, (long)left);
        if (n < 0) {
            if (n == AA_E_ABORT) { e = AA_E_ABORT; break; }
            *status = AF_ST_READERR; break;
        }
        if (!n) break;
        put64(rechead(p, AF_REC_DATA, j->num, AF_DATAFIX + (aa_u32)n), off);
        j->used += AF_RECHEAD + AF_DATAFIX + (aa_u32)n;
        off += (aa_u32)n;
        j->res->bytes += (aa_u32)n;
        j->prog.file_done = off;
        if ((e = poll(j)) != AA_OK) break;
    }
    fs->close(fs->ctx, h);
    *size = off;
    if (!e && !*status) {
        if (off != j->info.size || fs->info(fs->ctx, j->full, &j->after) != AA_OK ||
            j->after.date.days != j->info.date.days || j->after.date.mins != j->info.date.mins ||
            j->after.date.ticks != j->info.date.ticks) *status = AF_ST_CHANGED;
    }
    return e;
}

static int entry(struct job *j)
{
    struct aa_info *in = &j->info;
    aa_u32 pl = (aa_u32)strlen(j->rel), n = AF_ENTRYFIX + pl, ll = 0, off, status = AF_ST_OK;
    aa_u64 blkpos, size = 0;
    aa_u8 *b;
    int e;
    if (j->count) {
        j->num++;
        if (in->kind == AF_KIND_FILE) { j->res->files++; j->res->bytes += in->size; }
        else if (in->kind == AF_KIND_DIR) j->res->dirs++;
        else j->res->links++;
        return AA_OK;
    }
    if (in->kind == AF_KIND_LINK) {
        long k = j->fs->readlink(j->fs->ctx, j->full, j->link, sizeof j->link);
        if (k <= 0 || k > AF_LINKMAX) {
            note(j, AA_N_UNREADABLE, j->rel, 0); j->res->warnings++;
            return AA_OK;
        }
        ll = (aa_u32)k;
        n += 4 + ll;
    }
    if (in->comment_len) n += 4 + in->comment_len;
    if (in->has_owner) n += 8;
    if (in->has_mode) n += 6;
    if (j->num == AF_NONE - 1) return AA_E_LIMIT;
    if ((e = room(j, n, AF_BLK_DATA)) != AA_OK) return e;
    j->num++;
    blkpos = j->w.pos; off = j->used;
    b = rechead(j->raw + off, AF_REC_ENTRY, j->num, n);
    b[0] = in->kind; b[1] = in->enc;
    put16(b + 2, pl);
    put32(b + 4, in->prot);
    put32(b + 8, in->date.days); put32(b + 12, in->date.mins); put32(b + 16, in->date.ticks);
    put64(b + 20, in->kind == AF_KIND_FILE ? in->size : 0);
    memcpy(b + AF_ENTRYFIX, j->rel, pl);
    b += AF_ENTRYFIX + pl;
    if (ll) b = tlv(b, AF_TLV_LINK, j->link, ll);
    if (in->comment_len) b = tlv(b, AF_TLV_COMMENT, in->comment, in->comment_len);
    if (in->has_owner) { aa_u8 o[4]; put16(o, in->uid); put16(o + 2, in->gid); b = tlv(b, AF_TLV_OWNER, o, 4); }
    if (in->has_mode) { aa_u8 o[2]; put16(o, in->mode); b = tlv(b, AF_TLV_MODE, o, 2); }
    j->used += AF_RECHEAD + n;
    if (in->kind == AF_KIND_DIR) j->res->dirs++;
    else if (in->kind == AF_KIND_LINK) j->res->links++;
    else {
        j->res->files++;
        if ((e = content(j, &size, &status)) != AA_OK) return e;
        if ((e = room(j, AF_FILEENDLEN, AF_BLK_DATA)) != AA_OK) return e;
        b = rechead(j->raw + j->used, AF_REC_FILEEND, j->num, AF_FILEENDLEN);
        put64(b, size); put32(b + 8, status);
        j->used += AF_RECHEAD + AF_FILEENDLEN;
        if (status) {
            j->res->warnings++;
            note(j, status == AF_ST_CHANGED ? AA_N_CHANGED : status == AF_ST_READERR ?
                 AA_N_READERR : AA_N_UNREADABLE, j->rel, 0);
        }
    }
    return catalog(j, blkpos, off, status, size);
}

static int walk(struct job *j)
{
    struct aa_fs *fs = j->fs;
    const struct aa_backup_opt *o = j->o;
    int e, r;
    if ((e = fs->join(fs->ctx, j->full, AA_FULLPATH, o->src, "", AF_ENC_AMIGA)) != AA_OK) return e;
    if (fs->same(fs->ctx, o->src, o->dst)) return AA_E_PARAM;
    if ((e = fs->dir_open(fs->ctx, j->full, &j->dirs[0])) != AA_OK) return e;
    j->plen[0] = 0;
    j->depth = 1;
    while (j->depth) {
        int d = j->depth - 1;
        aa_u32 pl = j->plen[d], nl;
        j->rel[pl] = 0;
        j->prog.file_done = j->prog.file_size = 0;
        r = fs->dir_next(fs->ctx, j->dirs[d], j->name, &j->info);
        if (r <= 0) {
            if (r == AA_E_ABORT || r == AA_E_MEMORY) return r;
            if (r < 0) {
                if (pl) j->rel[pl - 1] = 0;
                note(j, AA_N_UNREADABLE, j->rel, 0); j->res->warnings++;
            }
            fs->dir_close(fs->ctx, j->dirs[d]);
            j->depth--;
            continue;
        }
        nl = (aa_u32)strlen(j->name);
        if (pl + nl <= AF_PATHMAX) memcpy(j->rel + pl, j->name, nl + 1);
        if (pl + nl > AF_PATHMAX || !aa_path_ok(j->rel, (long)(pl + nl))) {
            note(j, AA_N_BADNAME, j->name, 0); j->res->warnings++;
            continue;
        }
        if ((e = poll(j)) != AA_OK) return e;
        if (aa_ignore_match(o->ignore, j->rel, j->info.kind == AF_KIND_DIR, j->info.enc)) continue;
        if (!d && o->no_config && aa_path_equal(j->rel, "amiarca.cfg", AF_ENC_UTF8)) continue;
        if (j->info.kind == AA_KIND_DIRLINK) {
            note(j, AA_N_SKIPPED_LINK, j->rel, 0); j->res->warnings++;
            continue;
        }
        if (j->info.kind < AF_KIND_FILE || j->info.kind > AF_KIND_LINK) {
            note(j, AA_N_SKIPPED_OTHER, j->rel, 0); j->res->warnings++;
            continue;
        }
        if ((e = fs->join(fs->ctx, j->full, AA_FULLPATH, o->src, j->rel, j->info.enc)) != AA_OK) {
            note(j, AA_N_BADNAME, j->rel, 0); j->res->warnings++;
            continue;
        }
        if (j->info.kind == AF_KIND_DIR && fs->same(fs->ctx, j->full, o->dst)) {
            note(j, AA_N_SKIPPED_TARGET, j->rel, 0);
            continue;
        }
        if ((e = entry(j)) != AA_OK) return e;
        if (j->info.kind == AF_KIND_DIR) {
            if (pl + nl + 1 > AF_PATHMAX || (e = fs->dir_open(fs->ctx, j->full, &j->dirs[d + 1])) != AA_OK) {
                note(j, AA_N_UNREADABLE, j->rel, 0); j->res->warnings++;
                continue;
            }
            j->rel[pl + nl] = '/';
            j->plen[d + 1] = (aa_u16)(pl + nl + 1);
            j->depth++;
        }
    }
    j->rel[0] = 0;
    return AA_OK;
}

/* append the catalog from the temporary file, write the end block */
static int finish(struct job *j)
{
    struct aa_fs *fs = j->fs;
    struct aa_date now;
    aa_u64 catpos;
    aa_u32 ncat;
    int e, eof = 0;
    aa_u8 *b;
    if ((e = flush(j, AF_BLK_DATA)) != AA_OK || (e = catflush(j)) != AA_OK) return e;
    e = fs->close(fs->ctx, j->cat);
    j->cat = 0;
    if (e) return e;
    j->ndata = j->nblk;
    catpos = j->w.pos;
    if ((e = fs->open(fs->ctx, j->catpath, 0, &j->cat)) != AA_OK) { j->cat = 0; return e; }
    {
        aa_u32 fill = 0;
        while (!eof || fill) {
            aa_u32 off = 0, keep;
            while (!eof && fill < j->bs) {
                long n = fs->read(fs->ctx, j->cat, j->raw + fill, (long)(j->bs - fill));
                if (n < 0) return (int)n;
                if (!n) eof = 1;
                fill += (aa_u32)n;
            }
            if (!fill) break;
            /* only whole records in a block */
            while (fill - off >= AF_RECHEAD && get32(j->raw + off + 8) <= fill - off - AF_RECHEAD)
                off += AF_RECHEAD + get32(j->raw + off + 8);
            if (!off) return AA_E_READ;
            keep = fill - off;
            /* flush() leaves the raw data unchanged */
            j->used = off;
            if ((e = flush(j, AF_BLK_CATALOG)) != AA_OK || (e = poll(j)) != AA_OK) return e;
            memmove(j->raw, j->raw + off, keep);
            fill = keep;
        }
    }
    fs->close(fs->ctx, j->cat);
    j->cat = 0;
    ncat = j->nblk - j->ndata;
    if ((e = segw_reserve(&j->w, AF_BLKHEAD + AF_ENDSIZE)) != AA_OK) return e;
    b = j->raw;
    memset(b, 0, AF_ENDSIZE);
    put64(b, catpos);
    put64(b + 8, j->w.pos - catpos);
    put32(b + 16, ncat);
    put32(b + 20, j->ndata);
    put32(b + 24, j->num);
    put32(b + 28, j->w.n);
    put64(b + 32, j->w.pos + AF_BLKHEAD + AF_ENDSIZE);
    put64(b + 40, j->res->bytes);
    put32(b + 48, j->res->warnings);
    j->env->now(j->env->ctx, &now);
    put32(b + 52, now.days); put32(b + 56, now.mins); put32(b + 60, now.ticks);
    j->used = AF_ENDSIZE;
    if ((e = flush(j, AF_BLK_END)) != AA_OK) return e;
    return segw_close(&j->w, 1);
}

static int inforecord(struct job *j)
{
    static const char prog[] = AA_NAME " " AA_VERSION;
    aa_u8 d[12], *p;
    struct aa_date t;
    aa_u32 sl = (aa_u32)strlen(j->o->src), n;
    if (sl > AF_LINKMAX) sl = AF_LINKMAX;
    j->env->now(j->env->ctx, &t);
    put32(d, t.days); put32(d + 4, t.mins); put32(d + 8, t.ticks);
    n = 4 + (aa_u32)sizeof prog - 1 + 4 + sl + 4 + 12;
    p = rechead(j->raw, AF_REC_INFO, 0, n);
    p = tlv(p, AF_TLV_PROGRAM, prog, sizeof prog - 1);
    p = tlv(p, AF_TLV_SOURCE, j->o->src, sl);
    p = tlv(p, AF_TLV_DATE, d, 12);
    if (j->fs->fstype) {
        aa_u32 t = j->fs->fstype(j->fs->ctx, j->o->src);
        if (t) { put32(d, t); tlv(p, AF_TLV_FILESYSTEM, d, 4); n += 8; put32(j->raw + 8, n); }
    }
    j->used = AF_RECHEAD + n;
    return AA_OK;
}

static void in_the_way(struct job *j, const char *name)
{
    strncpy(j->res->exists, name, sizeof j->res->exists - 1);
}

/* 1 = the target holds no archive. A backup.sum whose segments were moved away stands
 * for nothing any more: it is replaced when the new archive has been verified. */
static int target_free(struct job *j)
{
    static const char magic[] = SUM_MAGIC "\n";
    struct aa_fs *fs = j->fs;
    char b[sizeof magic - 1];
    void *h;
    int r;
    if (fs->join(fs->ctx, j->full, AA_FULLPATH, j->o->dst, "", AF_ENC_AMIGA) ||
        fs->dir_open(fs->ctx, j->full, &h)) return 1;       /* writing will say what is wrong */
    while ((r = fs->dir_next(fs->ctx, h, j->name, &j->after)) > 0) {
        long n = (long)strlen(j->name);
        if ((n > 5 && aa_path_equal(j->name + n - 5, ".arca", AF_ENC_AMIGA)) ||
            (n > 4 && aa_path_equal(j->name + n - 4, ".aca", AF_ENC_AMIGA))) break;
    }
    fs->dir_close(fs->ctx, h);
    if (r > 0) { in_the_way(j, j->name); return 0; }
    if (fs->join(fs->ctx, j->full, AA_FULLPATH, j->o->dst, SUM_NAME, AF_ENC_AMIGA) ||
        fs->info(fs->ctx, j->full, &j->after) != AA_OK) return 1;
    in_the_way(j, SUM_NAME);
    if (fs->open(fs->ctx, j->full, 0, &h)) return 0;
    r = fs->read(fs->ctx, h, b, (long)sizeof b) == (long)sizeof b && !memcmp(b, magic, sizeof b);
    fs->close(fs->ctx, h);
    if (r) j->res->exists[0] = 0;
    return r;
}

/* after an error: leave nothing half finished behind */
static void cleanup(struct job *j, int failed)
{
    struct aa_fs *fs = j->fs;
    while (j->depth) fs->dir_close(fs->ctx, j->dirs[--j->depth]);
    if (j->cat) fs->close(fs->ctx, j->cat);
    if (j->catmade) fs->remove(fs->ctx, j->catpath);
    if (j->w.h) fs->close(fs->ctx, j->w.h);
    if (failed) {
        aa_u32 i;
        char name[24];
        for (i = 1; i <= j->w.n; i++)
            if (!segw_name(&j->w, i, name) &&
                !fs->join(fs->ctx, j->full, AA_FULLPATH, j->o->dst, name, AF_ENC_AMIGA))
                fs->remove(fs->ctx, j->full);
    }
}

int aa_count(struct aa_fs *fs, struct aa_env *env, const struct aa_backup_opt *o, struct aa_result *res)
{
    struct job *j = env->alloc(env->ctx, sizeof *j);
    int e;
    memset(res, 0, sizeof *res);
    if (!j) return AA_E_MEMORY;
    memset(j, 0, sizeof *j);
    j->fs = fs; j->env = env; j->o = o; j->res = res; j->count = 1;
    e = walk(j);
    cleanup(j, 0);
    env->free(env->ctx, j, sizeof *j);
    return e;
}

int aa_backup(struct aa_fs *fs, struct aa_env *env, const struct aa_backup_opt *o,
              struct aa_result *res)
{
    struct job *j;
    struct aa_info di;
    int e = AA_OK;
    aa_u64 id = 0;
    memset(res, 0, sizeof *res);
    if ((o->blocksize != 16384 && o->blocksize != 32768 && o->blocksize != 65536) ||
        o->segsize < AF_SEGMIN || o->segsize > (aa_u32)AF_SEGMAX ||
        (o->codec && !aa_codec_find(o->codec)) || o->level < 0 || o->level > 255) return AA_E_PARAM;
    if (!(j = env->alloc(env->ctx, sizeof *j))) return AA_E_MEMORY;
    memset(j, 0, sizeof *j);
    j->fs = fs; j->env = env; j->o = o; j->res = res;
    j->bs = o->blocksize;
    j->codec = o->codec ? aa_codec_find(o->codec) : 0;
    j->rawsize = (long)j->bs + AF_BLKHEAD;
    j->rawmem = env->alloc(env->ctx, j->rawsize);
    if (j->codec) {
        j->pksize = j->rawsize + (j->codec->ext ? AF_PLUGEXTRA : 0);
        j->pkmem = env->alloc(env->ctx, j->pksize);
        j->worksize = j->codec->pack_work((long)j->bs, o->level);
        if (j->codec->external && j->worksize < aa_codec_find(AF_LZ4)->pack_work((long)j->bs, 0))
            j->worksize = aa_codec_find(AF_LZ4)->pack_work((long)j->bs, 0);
        if (j->worksize) j->work = env->alloc(env->ctx, j->worksize);
    }
    if (!j->rawmem || (j->codec && (!j->pkmem || (j->worksize && !j->work)))) e = AA_E_MEMORY;
    if (!e) {
        j->raw = j->rawmem + AF_BLKHEAD;
        while (!id) id = env->random(env->ctx);
        j->w.fs = fs; j->w.dst = o->dst; j->w.name83 = o->name83;
        j->w.segsize = o->segsize; j->w.blocksize = j->bs;
        j->w.methods = 1u | (o->codec ? 1u << o->codec : 0) | (j->codec && j->codec->external && !(j->codec->ext && j->codec->ext->catalog) ? 1u << AF_LZ4 : 0);
        if (j->codec && j->codec->ext && (j->codec->ext->always || j->codec->ext->catalog)) j->w.features = AF_FEAT_PLUGIN;
        if (j->codec && o->codec_param && *o->codec_param) {
            aa_u8 d[4] = { ' ', ' ', ' ', ' ' };
            int i;
            for (i = 0; i < 4 && o->codec_param[i]; i++) d[i] = (aa_u8)o->codec_param[i];
            j->w.detail = get32(d);
        } else if (j->codec) j->w.detail = (aa_u32)o->level;
        res->methods = j->w.methods; res->detail = j->w.detail;
        j->w.id = id;
        if (!target_free(j)) e = AA_E_EXISTS;
    }
    if (!e && !o->no_verify) {          /* needed at the very end: complain now */
        e = fs->join(fs->ctx, j->catpath, AA_FULLPATH, o->dst, "backup.new", AF_ENC_AMIGA);
        if (!e && fs->info(fs->ctx, j->catpath, &di) == AA_OK) { e = AA_E_EXISTS; in_the_way(j, "backup.new"); }
    }
    if (!e) e = fs->join(fs->ctx, j->catpath, AA_FULLPATH, o->dst, TMPNAME, AF_ENC_AMIGA);
    if (!e) {
        /* left over from an abort: do not delete without asking */
        e = fs->info(fs->ctx, j->catpath, &di) == AA_OK ? AA_E_EXISTS :
            fs->open(fs->ctx, j->catpath, 1, &j->cat);
        if (e == AA_E_EXISTS) in_the_way(j, TMPNAME);
        if (e) j->cat = 0; else j->catmade = 1;
    }
    if (!e) e = inforecord(j);
    if (!e) e = walk(j);
    if (!e) e = finish(j);
    if (e == AA_E_EXISTS && !res->exists[0] && !segw_name(&j->w, j->w.n + 1, j->name)) in_the_way(j, j->name);
    cleanup(j, e != AA_OK);
    res->segments = j->w.n; res->packed = j->w.pos; res->id = id;
    res->has_end = e == AA_OK;
    if (j->work) env->free(env->ctx, j->work, j->worksize);
    if (j->pkmem) env->free(env->ctx, j->pkmem, j->pksize);
    if (j->rawmem) env->free(env->ctx, j->rawmem, j->rawsize);
    env->free(env->ctx, j, sizeof *j);
    if (!e && !o->no_verify) {
        struct aa_extract_opt x;
        struct aa_result v;
        memset(&x, 0, sizeof x);
        x.src = o->dst; x.id = id; x.write_info = 1;
        e = aa_extract(fs, env, &x, &v);
        res->verified = v.verified;
        res->defects = v.defects; res->damaged = v.damaged; res->lost = v.lost; res->failed = v.failed;
        if (!e && !v.verified) e = AA_E_READ;
    }
    return e;
}
