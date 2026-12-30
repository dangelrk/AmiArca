/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * extract.c -- Pruefen, Entpacken, Auflisten. Schaeden beenden den Ablauf
 * nicht; am Ende ist jeder betroffene Eintrag einmal gemeldet.
 */
#include "core.h"
#include "version.h"

#define BITS_DEFAULT 65536u
#define BITS_MAX     8388608u

struct dirmeta { aa_u16 len; aa_u32 prot; struct aa_date date; aa_u8 enc; };

struct xj {
    struct aa_fs *fs;
    struct aa_env *env;
    const struct aa_extract_opt *o;
    struct aa_result *res;
    struct reader r;
    aa_u8 *bits;                /* erledigte (auch schon gemeldete) Eintraege */
    aa_u32 nbits;               /* Vielfaches von 8 */
    int  bitsfull;
    int  hasend;
    aa_u32 first, last;         /* nur diese Eintragsnummern bearbeiten */
    /* laufende Datei */
    int  active, skip, bad;
    aa_u32 num, seen;           /* seen: Blocknummer des letzten Satzes */
    void *out;
    aa_u64 expect;
    int  replace;
    aa_u32 nlinks, ncat;
    int  depth;
    struct dirmeta dirs[AF_DEPTHMAX + 1];
    char dirpath[AF_PATHMAX + 1];
    char parent[AF_PATHMAX + 1];        /* zuletzt geprueftes Verzeichnis */
    int  parentok;
    struct entry e, c;                  /* aktueller Eintrag, Katalogeintrag */
    struct aa_info tmpinfo, keepinfo;
    char full[AA_FULLPATH], tmp[AA_FULLPATH], old[AA_FULLPATH], alt[AF_PATHMAX + 16];
    aa_u8 zero[512];
    /* backup.info */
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
    /* ohne Endeblock ist die Zahl der Eintraege anfangs unbekannt */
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
    int i;
    if (!x->o->nselect) return 1;
    for (i = 0; i < x->o->nselect; i++)
        if (aa_path_under(e->path, x->o->select[i], e->info.enc)) return 1;
    return 0;
}

static int target(struct xj *x, char *out, const char *rel, int enc)
{
    return x->fs->join(x->fs->ctx, out, AA_FULLPATH, x->o->dst, rel, enc);
}

/* freier Name fuer eine Zwischendatei im Ordner von rel. Vorhandenes wird nie
 * angetastet, auch kein Rest eines frueheren Abbruchs. */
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
        if (!strcmp(x->alt, rel)) continue;
        if ((e = target(x, out, x->alt, enc)) != AA_OK) return e;
        e = x->fs->info(x->fs->ctx, out, &x->tmpinfo);
        if (e == AA_E_NOTFOUND) return AA_OK;
        if (e) return e;
    }
    return AA_E_EXISTS;
}

/* Ordner von rel pruefen und bei Bedarf anlegen. Liegt ein Link oder eine
 * Datei auf dem Weg, wird nichts geschrieben. Benutzt x->old und x->alt. */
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
    if (x->fs->set_info(x->fs->ctx, full, in, what)) note(x, AA_N_META, rel, 0);
    return AA_OK;
}

/* ---- Ordnerstapel: Datum und Schutz erst nach dem Inhalt ----------------- */
static void dirs_leave(struct xj *x, const char *path)
{
    while (x->depth) {
        struct dirmeta *d = &x->dirs[x->depth - 1];
        x->dirpath[d->len] = 0;
        if (path && !strncmp(path, x->dirpath, d->len) && path[d->len] == '/') return;
        memset(&x->tmpinfo, 0, sizeof x->tmpinfo);
        x->tmpinfo.kind = AF_KIND_DIR; x->tmpinfo.prot = d->prot; x->tmpinfo.date = d->date;
        if (!target(x, x->old, x->dirpath, d->enc))
            setmeta(x, x->old, &x->tmpinfo, AA_SET_DATE | AA_SET_PROT, x->dirpath);
        x->depth--;
    }
}

/* ---- laufende Datei ------------------------------------------------------- */
static int put(struct xj *x, const void *p, long n)
{
    long k = x->fs->write(x->fs->ctx, x->out, p, n);
    return k == n ? AA_OK : k < 0 ? (int)k : AA_E_WRITE;
}

static int fill(struct xj *x, aa_u64 to)
{
    int e;
    /* mehr als die fehlenden Bloecke hergeben, kann nicht verloren sein */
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
    int r = AA_OK, k;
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
                strcpy(x->alt + n, ".defekt");
                if (k) { x->alt[n + 7] = (char)('0' + k); x->alt[n + 8] = 0; }
                if (n + 8 > AF_PATHMAX || target(x, x->full, x->alt, e->info.enc)) break;
                if (fs->info(fs->ctx, x->full, &x->tmpinfo) == AA_OK) continue;
                if (fs->rename(fs->ctx, x->tmp, x->full)) break;
                setmeta(x, x->full, &e->info, AA_SET_COMMENT | AA_SET_DATE, e->path);
                note(x, AA_N_KEPT, x->alt, 0);
                return AA_OK;
            }
        }
        if (x->o->dst) fs->remove(fs->ctx, x->tmp);
        note(x, AA_N_DAMAGED, e->path, 0);
        return AA_OK;
    }
    if (x->o->dst) {
        if (x->replace) {
            /* vorhandene Datei erst aufgeben, wenn die neue steht */
            if ((r = beside(x, x->old, e->path, e->info.enc)) == AA_OK) {
                memset(&x->tmpinfo, 0, sizeof x->tmpinfo);
                x->tmpinfo.kind = AF_KIND_FILE;
                fs->set_info(fs->ctx, x->full, &x->tmpinfo, AA_SET_PROT);
                r = fs->rename(fs->ctx, x->full, x->old);
            }
        }
        if (!r && (r = fs->rename(fs->ctx, x->tmp, x->full)) != AA_OK && x->replace)
            fs->rename(fs->ctx, x->old, x->full);
        if (r) {
            fs->remove(fs->ctx, x->tmp);
            x->res->failed++;
            note(x, AA_N_CREATE, e->path, 0);
            return AA_OK;
        }
        if (x->replace) fs->remove(fs->ctx, x->old);
        setmeta(x, x->full, &e->info, AA_SET_COMMENT | AA_SET_DATE | AA_SET_PROT, e->path);
    }
    x->res->files++;
    x->res->bytes += x->expect;
    return AA_OK;
}

/* Ziel fuer x->e oeffnen; bei Problemen wird die Datei uebersprungen */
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
            d->enc = e->info.enc;
            strcpy(x->dirpath, e->path);
        }
    }
    x->res->dirs++;
    return AA_OK;
}

/* Eintrag num im Katalog suchen (nur nach Schaeden, darum langsam erlaubt).
 * Laesst den Leser auf dem Block stehen, der vorher geladen war. */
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
        /* der Eintrag selbst ging verloren */
        x->num = rc->num;
        if (isdone(x, rc->num) || !x->o->dst || !x->o->keep_damaged) return AA_OK;
        /* danach liegt derselbe Block wieder in r.raw */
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
        if (at < x->expect) return AA_OK;       /* kann nur gefaelscht sein */
        if (x->o->dst && x->o->keep_damaged && (e = fill(x, at)) != AA_OK) return e;
        if (at != x->expect && x->o->keep_damaged) return AA_OK;
    }
    if (x->o->dst && (!x->bad || x->o->keep_damaged) && (e = put(x, rc->body + AF_DATAFIX, n)) != AA_OK) return e;
    x->expect = at + (aa_u32)n;
    x->seen = x->r.num;
    x->r.prog.bytes += (aa_u32)n;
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
    if (!x->bad && x->o->dst && (st == AF_ST_READERR || st == AF_ST_UNREADABLE)) {
        /* das Archiv ist heil, aber schon das Backup hatte nur einen Teil */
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
        x->res->damaged--;          /* kein Schaden am Archiv */
        return e;
    }
    return file_close(x);
}

/* Saetze eines Datenblocks ab off; 1 = hinter x->last angekommen */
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
    if (k < 0) {        /* CRC stimmt, Aufbau nicht: kein ehrliches Archiv */
        x->res->defects++;
        note(x, AA_N_BLOCK, 0, x->r.num);
    }
    return AA_OK;
}

/* Datum des Ordners von rel merken bzw. wiederherstellen, wenn darin nach
 * dirs_leave() noch etwas angelegt wird */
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

/* x->c steht im Katalog, kam aber nicht vor. Ordner lassen sich trotzdem
 * herstellen, nur Kommentar und Besitzer fehlen dann. */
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
        if (isdone(x, rc.num)) continue;
        x->num = rc.num;
        if (!selected(x, &x->c)) done(x, rc.num);
        else if ((e = lost(x)) != AA_OK) return e;
    }
    if (k < 0) x->res->defects++;
    return AA_OK;
}

/* ganzes Archiv der Reihe nach */
static int run_all(struct xj *x)
{
    struct reader *r = &x->r;
    aa_u32 ndata = 0;
    int e, ended = 0;
    x->first = 1; x->last = AF_NONE - 1;
    rd_seek(r, 0);
    while ((e = rd_block(r)) == AA_OK) {
        if (r->type == AF_BLK_DATA) { ndata++; e = data_block(x, 0); }
        else {
            if (x->active) { x->bad |= !x->skip; e = file_close(x); }
            if (r->type == AF_BLK_CATALOG) { if (!e) e = cat_block(x); }
            else {
                ended = 1;
                if (!x->hasend) {               /* Segment nachgereicht */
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
        if ((x->ncat != r->end.ncat || ndata != r->end.ndata) && !x->res->defects) x->res->defects++;
    } else note(x, AA_N_NOCATALOG, 0, 0);
    return AA_OK;
}

/* Auswahl ueber den Katalog: zusammenhaengende Treffer in einem Rutsch */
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
        /* Anfang einer Strecke merken, Ende suchen */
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
            /* absteigende Nummern gibt es nur in gefaelschten Katalogen; ohne
             * die Pruefung liefe die Schleife unten nie weiter */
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
        /* zurueck in den Katalog: was fehlt, beim Namen nennen */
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
            x->parentok = 0;            /* koennte inzwischen ein Link sein */
            if (!need_parent(x, x->e.path, x->e.info.enc) && !target(x, x->full, x->e.path, x->e.info.enc)) {
                if (fs->info(fs->ctx, x->full, &x->tmpinfo) == AA_OK) {
                    x->res->skipped++; note(x, AA_N_EXISTS, x->e.path, 0); k = 1;
                } else {
                    parent_date(x, x->e.path, x->e.info.enc, &x->keepinfo, 0);
                    if (!fs->makelink(fs->ctx, x->full, x->e.link)) { x->res->links++; k = 1; }
                    parent_date(x, x->e.path, x->e.info.enc, &x->keepinfo, 1);
                }
            }
            if (!k) { x->res->failed++; note(x, AA_N_LINK_SKIPPED, x->e.path, 1); }
        }                       /* sonst: Verlust ist schon gemeldet */
        rd_seek(r, cb);
        e = rd_block(r);
    }
    if (e >= 0 && seen < x->nlinks) {   /* Segment inzwischen nicht mehr da */
        x->res->failed += x->nlinks - seen;
        note(x, AA_N_LINK_SKIPPED, 0, x->nlinks - seen);
    }
    return e < 0 ? e : AA_OK;
}

/* ---- backup.info ----------------------------------------------------------- */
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
    /* Tage seit 1.1.1978 in Jahr/Monat/Tag */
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
    line(x, "AmiArca-Info 1\nid=");
    p = hex(b, (aa_u32)(x->r.id >> 32)); p = hex(p, (aa_u32)x->r.id); strcpy(p, "\n");
    line(x, b);
    line(x, "program=" AA_NAME " " AA_VERSION "\ndate=");
    x->env->now(x->env->ctx, &d);
    datestr(b, &d); line(x, b); line(x, "\n");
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
        e = x->fs->join(x->fs->ctx, x->full, AA_FULLPATH, x->o->src, "backup.info", AF_ENC_AMIGA);
        if (!e && x->fs->info(x->fs->ctx, x->full, &x->tmpinfo) == AA_OK) x->fs->remove(x->fs->ctx, x->full);
        if (!e) e = x->fs->rename(x->fs->ctx, x->infopath, x->full);
        if (!e) { x->res->verified = 1; return AA_OK; }
    }
    x->fs->remove(x->fs->ctx, x->infopath);
    return e;
}

/* passt eine vorhandene backup.info zu diesem Archiv? */
static int info_check(struct xj *x)
{
    char ln[64], id[24], *p;
    aa_u8 b[256];
    void *h;
    long n, i;
    aa_u32 crc = 0, before = 0, fill = 0;
    int idok = 0, crcok = 0, first = 1, magic = 0;
    if (x->fs->join(x->fs->ctx, x->full, AA_FULLPATH, x->o->src, "backup.info", AF_ENC_AMIGA) ||
        x->fs->open(x->fs->ctx, x->full, 0, &h)) return 0;
    strcpy(id, "id="); p = hex(id + 3, (aa_u32)(x->r.id >> 32)); p = hex(p, (aa_u32)x->r.id); *p = 0;
    while ((n = x->fs->read(x->fs->ctx, h, b, sizeof b)) > 0)
        for (i = 0; i < n; i++) {
            crc = aa_crc32(crc, b + i, 1);
            if (b[i] != '\n') { if (fill < sizeof ln - 1) ln[fill++] = (char)b[i]; continue; }
            ln[fill] = 0; fill = 0;
            if (first) magic = !strcmp(ln, "AmiArca-Info 1");
            first = 0;
            if (!strcmp(ln, id)) idok = 1;
            if (!strncmp(ln, "crc=", 4)) { char c[12]; *hex(c, before) = 0; crcok = !strcmp(ln + 4, c); }
            before = crc;
        }
    x->fs->close(x->fs->ctx, h);
    return magic && idok && crcok;
}

/* ---- Einstieg --------------------------------------------------------------- */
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
    if (x->bits) env->free(env->ctx, x->bits, (long)(x->nbits / 8 + 1));
    rd_close(&x->r);
    env->free(env->ctx, x, sizeof *x);
    return e;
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
        int cat = rd_end(&x->r);
        if (cat < 0) { rd_close(&x->r); env->free(env->ctx, x, sizeof *x); return cat; }
        res->has_end = (aa_u8)cat;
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
    }
    rd_close(&x->r);
    env->free(env->ctx, x, sizeof *x);
    return e;
}
