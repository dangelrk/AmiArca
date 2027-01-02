/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * amifs.c -- file system layer for AmigaOS.
 *
 * dos.library hands names to the file system as BCPL strings of at most 255
 * characters. A path may be much longer, so go() walks to the folder with
 * locks, makes it the current directory and returns the bare name. The lock is
 * kept, because the next call mostly concerns the same folder.
 */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dostags.h>
#include <dos/filehandler.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "amifs.h"

extern struct DosLibrary *DOSBase;

struct handle { BPTR fh; ULONG prot; char *path; long size; };     /* path: r bit to be put back */
struct dirh { BPTR lock; struct FileInfoBlock *fib; };

enum { E_READING, E_WRITING, E_CREATING };

static int err(LONG io, int what)
{
    switch (io) {
    case ERROR_OBJECT_NOT_FOUND: case ERROR_DIR_NOT_FOUND: case ERROR_DEVICE_NOT_MOUNTED: return AA_E_NOTFOUND;
    case ERROR_OBJECT_EXISTS: return AA_E_EXISTS;
    case ERROR_DISK_FULL: return AA_E_FULL;
    case ERROR_NO_FREE_STORE: return AA_E_MEMORY;
    case ERROR_BREAK: return AA_E_ABORT;
    case ERROR_INVALID_COMPONENT_NAME: return AA_E_PATH;
    }
    if (what == E_READING) return AA_E_READ;
    if (what == E_WRITING || io == ERROR_DISK_WRITE_PROTECTED || io == ERROR_DISK_NOT_VALIDATED ||
        io == ERROR_NO_DISK || io == ERROR_NOT_A_DOS_DISK) return AA_E_WRITE;
    return AA_E_UNSUPPORTED;    /* only this object is affected, the job goes on */
}

/* ---- current folder -------------------------------------------------------- */
void amifs_leave(struct amifs *c)
{
    if (c->cur) {
        CurrentDir(c->home);
        UnLock(c->cur);
        c->cur = 0;
    }
    c->dir[0] = 0;
}

/* FFS cuts names when looking them up, too: a name of 39 characters finds the
 * object that has its first 30 as a name. Hard links may report the name of
 * their target, so only a real beginning counts. */
static int cut(const struct FileInfoBlock *f, const char *name)
{
    const char *n = (const char *)f->fib_FileName;
    long k = (long)strlen(n), i;
    if (k < 30 || (long)strlen(name) <= k) return 0;
    for (i = 0; i < k; i++)
        if (aa_fold((unsigned char)n[i], AF_ENC_AMIGA) != aa_fold((unsigned char)name[i], AF_ENC_AMIGA)) return 0;
    return 1;
}

static int go(struct amifs *c, const char *path, const char **leaf)
{
    const char *s = path + strlen(path);
    long n, pos = 0, k;
    char *b = (char *)c->bname;
    while (s > path && s[-1] != '/' && s[-1] != ':') s--;
    *leaf = s;
    if (strlen(s) > 255) return AA_E_PATH;
    n = (long)(s - path);
    if (n && s[-1] == '/') n--;
    if (!n || n >= AA_FULLPATH) return AA_E_PATH;
    if (c->cur) {
        k = (long)strlen(c->dir);
        if (k == n && !memcmp(c->dir, path, (size_t)n)) return AA_OK;
        /* one or more levels down: no need to start at the volume again */
        if (k < n && !memcmp(c->dir, path, (size_t)k) && (path[k] == '/' || path[k - 1] == ':'))
            pos = k + (path[k] == '/');
        else amifs_leave(c);
    }
    while (pos < n) {
        BPTR l;
        /* One part at a time. The ram-handler of OS 3.2 returns a lock on the
         * wrong folder if a single name of about 220 characters is passed. */
        for (k = 0; pos + k < n && path[pos + k] != '/' && path[pos + k] != ':'; k++) ;
        if (path[pos + k] == ':' || !k) k++;            /* volume; "/" = folder above */
        if (k > 250) { amifs_leave(c); return AA_E_PATH; }
        memcpy(b, path + pos, (size_t)k); b[k] = 0;
        l = Lock((STRPTR)b, SHARED_LOCK);
        if (!l) { int e = err(IoErr(), E_READING); amifs_leave(c); return e; }
        if (k > 30 && b[k - 1] != ':') {
            int e = !Examine(l, c->fib) ? AA_E_READ : cut(c->fib, b) ? AA_E_PATH : AA_OK;
            if (e) { UnLock(l); amifs_leave(c); return e; }
        }
        if (c->cur) { CurrentDir(l); UnLock(c->cur); }
        else c->home = CurrentDir(l);
        c->cur = l;
        pos += k;
        if (path[pos] == '/' && path[pos - 1] != ':' && path[pos - 1] != '/') pos++;
    }
    memcpy(c->dir, path, (size_t)n); c->dir[n] = 0;
    return AA_OK;
}

/* Lock without following a soft link: the packet goes directly to the file
 * system, dos.library would resolve the link. */
static BPTR rawlock(struct amifs *c, const char *leaf, LONG *io)
{
    BPTR l;
    if (!*leaf) l = DupLock(c->cur);
    else {
        UBYTE *b = (UBYTE *)c->bname;
        long n = (long)strlen(leaf);
        b[0] = (UBYTE)n;
        memcpy(b + 1, leaf, (size_t)n);
        l = DoPkt(((struct FileLock *)BADDR(c->cur))->fl_Task, ACTION_LOCATE_OBJECT,
                  c->cur, MKBADDR(b), SHARED_LOCK, 0, 0);
        if (!l) {
            *io = IoErr();
            if (*io == ERROR_OBJECT_NOT_FOUND || *io == ERROR_DIR_NOT_FOUND || *io == ERROR_IS_SOFT_LINK) return 0;
            l = Lock((STRPTR)leaf, SHARED_LOCK);        /* with "please insert volume" */
        }
    }
    *io = l ? 0 : IoErr();
    return l;
}

static void convert(const struct FileInfoBlock *f, struct aa_info *in)
{
    LONG t = f->fib_DirEntryType;
    memset(in, 0, sizeof *in);
    in->kind = t == ST_SOFTLINK ? AF_KIND_LINK : t == ST_LINKDIR ? AA_KIND_DIRLINK :
               t == ST_PIPEFILE ? AA_KIND_OTHER : t > 0 ? AF_KIND_DIR : AF_KIND_FILE;
    in->enc = AF_ENC_AMIGA;
    if (in->kind == AF_KIND_FILE) in->size = (ULONG)f->fib_Size;
    in->prot = (ULONG)f->fib_Protection;
    in->date.days = (ULONG)f->fib_Date.ds_Days;
    in->date.mins = (ULONG)f->fib_Date.ds_Minute;
    in->date.ticks = (ULONG)f->fib_Date.ds_Tick;
    in->uid = f->fib_OwnerUID; in->gid = f->fib_OwnerGID;
    in->has_owner = in->uid || in->gid;
    while (in->comment_len < 79 && f->fib_Comment[in->comment_len]) {
        in->comment[in->comment_len] = f->fib_Comment[in->comment_len];
        in->comment_len++;
    }
}

/* examine what the file system finds under leaf in the current folder; result in
 * c->fib. The name may be a shorter one: see look() */
static int look_any(struct amifs *c, const char *leaf)
{
    LONG io;
    BPTR l = rawlock(c, leaf, &io);
    int e = AA_OK;
    if (!l) {
        if (io != ERROR_IS_SOFT_LINK) return err(io, E_READING);
        memset(c->fib, 0, sizeof *c->fib);
        c->fib->fib_DirEntryType = ST_SOFTLINK;
        return AA_OK;
    }
    if (!Examine(l, c->fib)) e = err(IoErr(), E_READING);
    UnLock(l);
    return e;
}

static int look(struct amifs *c, const char *leaf)
{
    int e = look_any(c, leaf);
    return e ? e : cut(c->fib, leaf) ? AA_E_NOTFOUND : AA_OK;
}

/* does the object in c->fib have this name? Case does not matter to AmigaDOS */
static int samename(struct amifs *c, const char *leaf)
{
    const char *f = (const char *)c->fib->fib_FileName;
    while (*f && aa_fold((unsigned char)*f, AF_ENC_AMIGA) == aa_fold((unsigned char)*leaf, AF_ENC_AMIGA)) { f++; leaf++; }
    return !*f && !*leaf;
}

/* ---- names ------------------------------------------------------------------ */
int amifs_name(const char *s, int n, int enc, int limit, char *out, int *changed)
{
    int i = 0, o = 0, odd = 0, stem, ext;
    while (i < n) {
        unsigned ch = (unsigned char)s[i++];
        if (enc == AF_ENC_UTF8 && ch >= 0x80) {
            int more = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : 1;
            ch &= 0x3F >> more;
            while (more-- && i < n) ch = ch << 6 | ((unsigned char)s[i++] & 63);
            if (ch < 0xA0 || ch > 0xFF) { ch = '_'; odd = 1; }
        }
        out[o++] = (char)ch;
    }
    *changed = 0;
    if (!odd && (!limit || o <= limit)) return o;
    /* Unique: checksum of the original. An icon keeps belonging to a shortened
     * object, so ".info" does not count, and every short name leaves room for it.
     * If only the name with ".info" is too long, the object keeps its name. */
    *changed = 1;
    if (!limit) limit = AMI_NAMEMAX;
    stem = o; ext = o;
    if (o > 5 && !strncmp(out + o - 5, ".info", 5)) { stem -= 5; ext -= 5; n -= 5; }
    else {
        for (i = o - 1; i > 0 && o - i <= 8; i--) if (out[i] == '.') { stem = i; break; }
    }
    {
        char tail[24];
        aa_u32 crc = aa_crc32(0, s, n);
        int t = 0, room;
        tail[t++] = '~';
        for (i = 28; i >= 0; i -= 4) tail[t++] = "0123456789ABCDEF"[crc >> i & 15];
        for (i = stem; i < ext; i++) tail[t++] = out[i];
        room = limit - 5 - t;
        if (room < 0) room = 0;
        if (stem > room) stem = room;
        if (ext < o) { tail[t] = 0; strcpy(tail + t, ".info"); t += 5; }
        memcpy(out + stem, tail, (size_t)t);
        return stem + t;
    }
}

static int f_join(void *v, char *out, long cap, const char *base, const char *rel, int enc)
{
    struct amifs *c = v;
    long o = (long)strlen(base);
    const char *s = rel;
    int ch = 0, k, n;
    if (o >= cap) return AA_E_PATH;
    memcpy(out, base, (size_t)o);
    if (*rel && o && out[o - 1] != ':' && out[o - 1] != '/') out[o++] = '/';
    while (*s) {
        for (n = 0; s[n] && s[n] != '/'; n++) ;
        k = amifs_name(s, n, enc, c->limit, c->comp, &ch);
        if (o + k + 2 > cap) return AA_E_PATH;
        memcpy(out + o, c->comp, (size_t)k); o += k;
        s += n;
        if (*s) { out[o++] = '/'; s++; }
        else if (c->source == base && k > 30) c->longnames++;
    }
    if (o >= cap) return AA_E_PATH;
    out[o] = 0;
    c->utf8 = enc == AF_ENC_UTF8;
    if (ch) {           /* the last part: report it once it has really been created */
        c->mapped = 1;
        strcpy(c->mapfrom, rel); strcpy(c->mapto, out);
    }
    return AA_OK;
}

static void tell(struct amifs *c, const char *path)
{
    if (c->mapped && !strcmp(c->mapto, path)) {
        if (c->renamed) c->renamed(c->mapfrom, path);
        c->mapped = 0;
    }
}

/* ---- files restored in this run ------------------------------------------------
 * An archive from a PC may contain "Readme" and "README". The second one must
 * not replace the first one. fib_DiskKey cannot tell: PFS3 puts the address of the
 * lock there, which the next file gets again. So the name counts, as two checksums:
 * one is stored, the other one is the place in the table. Tables are never moved
 * to a larger one, a further one is added. */
struct seen { struct seen *next; ULONG cap, used, key[1]; };

static void hash(ULONG *h, int ch)
{
    h[0] = (h[0] ^ (ULONG)ch) * 0x01000193UL;
    h[1] = (h[1] << 5 | h[1] >> 27) + (ULONG)ch * 0x9E3779B1UL;
}

/* key of the object in c->fib, found as leaf in the current folder. Its real name
 * counts: where a and A are two files, both may be there. Hard links may report the
 * name of their target. */
static void seen_key(struct amifs *c, const char *leaf, ULONG *h)
{
    const char *s;
    h[0] = 0x811C9DC5UL; h[1] = 0;
    for (s = c->dir; *s; s++) hash(h, aa_fold((unsigned char)*s, AF_ENC_AMIGA));
    hash(h, 1);
    for (s = samename(c, leaf) ? (const char *)c->fib->fib_FileName : leaf; *s; s++) hash(h, (unsigned char)*s);
    h[1] ^= h[1] >> 15; h[1] *= 0x85EBCA6BUL; h[1] ^= h[1] >> 13;
    if (!h[0]) h[0] = 1;
}
static ULONG *slot(struct seen *t, const ULONG *h)
{
    ULONG i = h[1] & (t->cap - 1);
    while (t->key[i] && t->key[i] != h[0]) i = (i + 1) & (t->cap - 1);
    return &t->key[i];
}
static int is_seen(struct amifs *c, const char *leaf)
{
    struct seen *t;
    ULONG h[2];
    if (!c->seen) return 0;
    seen_key(c, leaf, h);
    for (t = c->seen; t; t = t->next) if (*slot(t, h)) return 1;
    return 0;
}
static long seen_size(ULONG cap) { return (long)(sizeof(struct seen) + (cap - 1) * sizeof(ULONG)); }
static int add_seen(struct amifs *c, const char *leaf)
{
    struct seen *t = c->seen;
    ULONG h[2], *p;
    if (is_seen(c, leaf)) return AA_OK;
    if (!t || t->used * 4 >= t->cap * 3) {
        ULONG n = t ? t->cap * 2 : 512;
        while (!(t = AllocMem(seen_size(n), MEMF_ANY | MEMF_CLEAR)))
            if ((n >>= 1) < 128) return AA_E_MEMORY;
        t->cap = n; t->next = c->seen; c->seen = t;
    }
    seen_key(c, leaf, h);
    p = slot(t, h);
    if (!*p) { *p = h[0]; t->used++; }
    return AA_OK;
}

/* ---- folders ---------------------------------------------------------------- */
static void f_dir_close(void *v, void *h)
{
    struct dirh *d = h;
    (void)v;
    if (d->fib) FreeDosObject(DOS_FIB, d->fib);
    if (d->lock) UnLock(d->lock);
    FreeMem(d, sizeof *d);
}

static int f_dir_open(void *v, const char *path, void **h)
{
    struct amifs *c = v;
    const char *leaf;
    struct dirh *d;
    int e = go(c, path, &leaf);
    if (e) return e;
    if (!(d = AllocMem(sizeof *d, MEMF_ANY | MEMF_CLEAR))) return AA_E_MEMORY;
    if (!(d->fib = AllocDosObject(DOS_FIB, 0))) e = AA_E_MEMORY;
    else if (!(d->lock = Lock((STRPTR)leaf, SHARED_LOCK)) || !Examine(d->lock, d->fib)) e = err(IoErr(), E_READING);
    else if (d->fib->fib_DirEntryType < 0 || cut(d->fib, leaf)) e = AA_E_NOTFOUND;
    if (e) { f_dir_close(v, d); return e; }
    *h = d;
    return AA_OK;
}

static int f_dir_next(void *v, void *h, char *name, struct aa_info *info)
{
    struct dirh *d = h;
    (void)v;
    if (!ExNext(d->lock, d->fib)) {
        LONG io = IoErr();
        return io == ERROR_NO_MORE_ENTRIES ? 0 : err(io, E_READING);
    }
    convert(d->fib, info);
    strcpy(name, (char *)d->fib->fib_FileName);
    return 1;
}

static int f_mkdir(void *v, const char *path)
{
    struct amifs *c = v;
    const char *leaf;
    BPTR l;
    int e = go(c, path, &leaf);
    if (e) return e;
    if (!(l = CreateDir((STRPTR)leaf))) return err(IoErr(), E_CREATING);
    e = Examine(l, c->fib) ? AA_OK : AA_E_READ;
    UnLock(l);
    if (!e && !samename(c, leaf)) {     /* cut off by the file system */
        DeleteFile((STRPTR)leaf);
        return AA_E_PATH;
    }
    if (!e) tell(c, path);
    return e;
}

/* ---- files -------------------------------------------------------------------- */
static int f_close(void *v, void *h)
{
    struct handle *x = h;
    struct amifs *c = v;
    int e = AA_OK;
    if (x->fh && !Close(x->fh)) e = err(IoErr(), E_WRITING);
    if (x->path) {
        const char *leaf;
        if ((go(c, x->path, &leaf) || !SetProtection((STRPTR)leaf, (LONG)x->prot)) && c->unrestored) c->unrestored(x->path);
        FreeMem(x->path, x->size);
    }
    FreeMem(x, sizeof *x);
    return e;
}

static int f_open(void *v, const char *path, int create, void **h)
{
    struct amifs *c = v;
    const char *leaf;
    struct handle *x;
    LONG io;
    int e = go(c, path, &leaf);
    if (e) return e;
    if (create) {
        if (c->forgetful) return AA_E_MEMORY;
        e = look(c, leaf);
        if (e != AA_E_NOTFOUND) return e ? e : AA_E_EXISTS;
        e = AA_OK;
    }
    if (!(x = AllocMem(sizeof *x, MEMF_ANY | MEMF_CLEAR))) return AA_E_MEMORY;
    if (create) {
        x->fh = Open((STRPTR)leaf, MODE_NEWFILE);
        io = x->fh ? 0 : IoErr();
        /* cut off by the file system? A lock is not possible while it is open */
        if (x->fh && ExamineFH(x->fh, c->fib) && !samename(c, leaf)) {
            Close(x->fh); x->fh = 0;
            DeleteFile((STRPTR)leaf);
            io = ERROR_INVALID_COMPONENT_NAME;
        }
    } else {
        ULONG prot = 0;
        UBYTE one;
        if ((e = look(c, leaf)) != AA_OK) { f_close(v, x); return e; }
        prot = (ULONG)c->fib->fib_Protection;
        x->fh = Open((STRPTR)leaf, MODE_OLDFILE);
        io = x->fh ? 0 : IoErr();
        if (prot & FIBF_READ) {
            /* Some file systems refuse Open(), FFS only refuses Read(), and
             * others do not care about the bit at all: try it. */
            if (x->fh && c->fib->fib_Size) {
                if (Read(x->fh, &one, 1) < 0) io = IoErr();
                else if (Seek(x->fh, 0, OFFSET_BEGINNING) < 0) io = IoErr();
            }
            if (io && x->fh) { Close(x->fh); x->fh = 0; }
            if (io == ERROR_READ_PROTECTED && c->forceread) {
                x->prot = prot; x->size = (long)strlen(path) + 1;
                if (!(x->path = AllocMem(x->size, MEMF_ANY))) { f_close(v, x); return AA_E_MEMORY; }
                strcpy(x->path, path);
                if (SetProtection((STRPTR)leaf, (LONG)(prot & ~(ULONG)FIBF_READ))) {
                    x->fh = Open((STRPTR)leaf, MODE_OLDFILE);
                    io = x->fh ? 0 : IoErr();
                } else { FreeMem(x->path, x->size); x->path = 0; }
            }
        }
    }
    if (!x->fh) { f_close(v, x); return err(io, create ? E_CREATING : E_READING); }
    *h = x;
    return AA_OK;
}

static long f_read(void *v, void *h, void *b, long n)
{
    LONG k = Read(((struct handle *)h)->fh, b, n);
    (void)v;
    return k < 0 ? err(IoErr(), E_READING) == AA_E_ABORT ? AA_E_ABORT : AA_E_READ : k;
}
static long f_write(void *v, void *h, const void *b, long n)
{
    LONG k = Write(((struct handle *)h)->fh, (APTR)b, n);
    (void)v;
    return k == n ? n : k < 0 ? err(IoErr(), E_WRITING) : AA_E_FULL;
}
static int f_seek(void *v, void *h, aa_u64 pos)
{
    (void)v;
    if (pos > 0x7FFFFFFFu) return AA_E_READ;
    return Seek(((struct handle *)h)->fh, (LONG)pos, OFFSET_BEGINNING) < 0 ? AA_E_READ : AA_OK;
}

/* ---- single objects -------------------------------------------------------------- */
static int f_info(void *v, const char *path, struct aa_info *in)
{
    struct amifs *c = v;
    const char *leaf;
    int e = go(c, path, &leaf);
    if (!e) e = look(c, leaf);
    if (e) return e;
    convert(c->fib, in);
    if (in->kind == AF_KIND_FILE && is_seen(c, leaf)) in->kind = AA_KIND_OTHER;
    return AA_OK;
}

static int f_rename(void *v, const char *from, const char *to)
{
    struct amifs *c = v;
    const char *a = from + strlen(from), *b;
    int e;
    while (a > from && a[-1] != '/' && a[-1] != ':') a--;
    if ((e = go(c, to, &b)) != AA_OK) return e;
    if (a - from != b - to || memcmp(from, to, (size_t)(a - from))) return AA_E_PARAM;   /* same folder only */
    if (!Rename((STRPTR)a, (STRPTR)b)) return err(IoErr(), E_CREATING);
    if ((e = look_any(c, b)) != AA_OK || !samename(c, b)) {         /* cut off by the file system */
        Rename((STRPTR)b, (STRPTR)a);
        return e ? e : AA_E_PATH;
    }
    /* names from a PC or from a file system that tells a and A apart may be the same
     * here: remember what is new, so that it is never taken for an old file */
    /* No memory for that: the file is complete and stays, but f_open() creates no
     * further one. An error here would look as if nothing had been renamed. */
    if (c->fib->fib_DirEntryType < 0 && add_seen(c, b)) c->forgetful = 1;
    tell(c, to);
    return AA_OK;
}

static int f_remove(void *v, const char *path)
{
    struct amifs *c = v;
    const char *leaf;
    int e = go(c, path, &leaf);
    if (!e && strlen(leaf) > 30) e = look(c, leaf);
    if (e) return e;
    return DeleteFile((STRPTR)leaf) ? AA_OK : err(IoErr(), E_CREATING);
}

static int f_set_info(void *v, const char *path, const struct aa_info *in, int what)
{
    struct amifs *c = v;
    const char *leaf;
    char cm[80];
    ULONG prot;
    int e = go(c, path, &leaf), bad = 0, pass;
    if (!e) e = look(c, leaf);
    if (e) return e;
    if (c->fib->fib_DirEntryType == ST_SOFTLINK) return AA_E_UNSUPPORTED;
    prot = (ULONG)c->fib->fib_Protection;
    if (what & AA_SET_PROT) prot = in->prot;
    /* a protected object may refuse its comment or date: second pass without
     * protection, which comes last anyway */
    for (pass = 0; pass < 2; pass++) {
        bad = 0;
        if (what & AA_SET_COMMENT) {
            if (in->comment_len) {
                int n = in->comment_len > 79 ? 79 : in->comment_len;
                memcpy(cm, in->comment, (size_t)n); cm[n] = 0;
                if (!SetComment((STRPTR)leaf, (STRPTR)cm)) bad = 1;
            }
            if (in->has_owner && (DOSBase->dl_lib.lib_Version < 39 ||
                !SetOwner((STRPTR)leaf, (LONG)((ULONG)in->uid << 16 | in->gid)))) bad = 1;
        }
        if (what & AA_SET_DATE) {
            struct DateStamp d;
            d.ds_Days = (LONG)in->date.days; d.ds_Minute = (LONG)in->date.mins; d.ds_Tick = (LONG)in->date.ticks;
            if (!SetFileDate((STRPTR)leaf, &d)) bad = 1;
        }
        if (!bad || !c->fib->fib_Protection || pass) break;
        if (!SetProtection((STRPTR)leaf, 0)) break;
        c->fib->fib_Protection = 0;
    }
    if (prot != (ULONG)c->fib->fib_Protection && !SetProtection((STRPTR)leaf, (LONG)prot)) bad = 1;
    if (what & AA_SET_COMMENT && in->comment_len > 79) bad = 1;  /* longer than AmigaDOS can store */
    return bad ? AA_E_UNSUPPORTED : AA_OK;
}

static int f_readlink(void *v, const char *path, char *buf, long cap)
{
    struct amifs *c = v;
    const char *leaf;
    int e = go(c, path, &leaf);
    if (e) return e;
    memset(buf, 0, (size_t)cap);
    if (ReadLink(((struct FileLock *)BADDR(c->cur))->fl_Task, c->cur, (STRPTR)leaf, (STRPTR)buf, (ULONG)cap) < 0 ||
        buf[cap - 1]) return AA_E_READ;
    return (int)strlen(buf);
}

static int f_makelink(void *v, const char *path, const char *target)
{
    struct amifs *c = v;
    const char *leaf;
    int e = go(c, path, &leaf);
    if (e) return e;
    if (c->utf8) {                      /* from a PC: "../x" is "/x" here */
        char *o = c->mapto;
        long k = 0;
        c->mapped = 0;
        if (*target == '/') return AA_E_UNSUPPORTED;
        while (*target) {
            int n = 0, ch = 0;
            while (target[n] && target[n] != '/') n++;
            if (k + n + 2 > AA_FULLPATH || n > 255) return AA_E_UNSUPPORTED;
            if (n == 2 && target[0] == '.' && target[1] == '.') o[k++] = '/';
            else if (n && !(n == 1 && *target == '.')) {
                n = amifs_name(target, n, AF_ENC_UTF8, c->limit, c->comp, &ch);
                memcpy(o + k, c->comp, (size_t)n); k += n;
                for (n = 0; target[n] && target[n] != '/'; n++) ;
                if (target[n]) o[k++] = '/';
            }
            target += n;
            if (*target) target++;
        }
        o[k] = 0;
        if (!k || strchr(o, ':')) return AA_E_UNSUPPORTED;
        target = o;
    }
    if (!MakeLink((STRPTR)leaf, (LONG)target, LINK_SOFT)) {
        LONG io = IoErr();
        return io == ERROR_ACTION_NOT_KNOWN ? AA_E_UNSUPPORTED : err(io, E_WRITING);
    }
    tell(c, path);
    return AA_OK;
}

static int f_same(void *v, const char *a, const char *b)
{
    struct amifs *c = v;
    const char *leaf;
    BPTR x, y = 0;
    int r = 0;
    if (go(c, a, &leaf) || !(x = Lock((STRPTR)leaf, SHARED_LOCK))) return 0;
    if (!go(c, b, &leaf)) y = Lock((STRPTR)leaf, SHARED_LOCK);
    if (y) { r = SameLock(x, y) == LOCK_SAME; UnLock(y); }
    UnLock(x);
    return r;
}

/* ---- helpers for the main program --------------------------------------------- */
/* DosType of the partition; for DOS\\x the type the disk was formatted with */
static aa_u32 f_fstype(void *v, const char *path)
{
    struct amifs *c = v;
    const char *leaf;
    BPTR l;
    aa_u32 type = 0;
    struct InfoData *id;
    struct DosList *dl;
    if (go(c, path, &leaf) || !(l = Lock((STRPTR)leaf, SHARED_LOCK))) return 0;
    if ((id = AllocMem(sizeof *id, MEMF_ANY | MEMF_CLEAR)) != 0) {
        if (Info(l, id)) type = (aa_u32)id->id_DiskType;
        FreeMem(id, sizeof *id);
    }
    dl = LockDosList(LDF_DEVICES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_DEVICES)) != 0) {
        ULONG s = (ULONG)dl->dol_misc.dol_handler.dol_Startup;
        if (dl->dol_Task != ((struct FileLock *)BADDR(l))->fl_Task) continue;
        if (!strncmp((char *)BADDR(dl->dol_Name) + 1, "RAM", 3) && *(UBYTE *)BADDR(dl->dol_Name) == 3) type = 0x52414D00;
        else if (s > 64 && !(s & 0xC0000000)) {      /* a small number is a unit, not a pointer */
            struct FileSysStartupMsg *m = BADDR(s);
            if (TypeOfMem(m) && m->fssm_Environ && TypeOfMem(BADDR(m->fssm_Environ))) {
                ULONG *e = BADDR(m->fssm_Environ);
                if (e[0] >= DE_DOSTYPE && e[0] < 64 && e[DE_DOSTYPE] >> 8 != 0x444F53) type = e[DE_DOSTYPE];
            }
        }
        break;
    }
    UnLockDosList(LDF_DEVICES | LDF_READ);
    UnLock(l);
    return type;
}

int amifs_missing(struct amifs *c, const char *folder)
{
    static const char *const names[] = { "amiarca.t98", "amiarca.t99" };
    struct aa_info in, got;
    char *p;
    void *h;
    int i, r = 0;
    if (!(p = AllocMem(AA_FULLPATH, MEMF_ANY))) return 0;
    for (i = 0; i < 2; i++)
        if (!f_join(c, p, AA_FULLPATH, folder, names[i], AF_ENC_AMIGA) && !f_open(c, p, 1, &h)) {
            f_close(c, h);
            memset(&in, 0, sizeof in);
            strcpy(in.comment, "AmiArca"); in.comment_len = 7;
            in.prot = 0x72;             /* s p a, not executable */
            in.date.days = 9000; in.date.mins = 601;
            f_set_info(c, p, &in, AA_SET_COMMENT | AA_SET_DATE | AA_SET_PROT);
            if (!f_info(c, p, &got)) {
                if (got.comment_len != 7) r |= AMI_NO_COMMENT;
                if ((got.prot & 0xFF) != in.prot) r |= AMI_NO_PROT;
                if (got.date.days != in.date.days || got.date.mins != in.date.mins) r |= AMI_NO_DATE;
            }
            memset(&in, 0, sizeof in);
            f_set_info(c, p, &in, AA_SET_PROT);
            f_remove(c, p);
            break;
        }
    FreeMem(p, AA_FULLPATH);
    return r;
}

struct amifs *amifs_new(struct aa_fs *fs)
{
    struct amifs *c = AllocMem(sizeof *c, MEMF_ANY | MEMF_CLEAR);
    if (!c) return 0;
    if (!(c->fib = AllocDosObject(DOS_FIB, 0))) { FreeMem(c, sizeof *c); return 0; }
    fs->ctx = c;
    fs->join = f_join; fs->dir_open = f_dir_open; fs->dir_next = f_dir_next; fs->dir_close = f_dir_close;
    fs->open = f_open; fs->read = f_read; fs->write = f_write; fs->seek = f_seek; fs->close = f_close;
    fs->info = f_info; fs->mkdir = f_mkdir; fs->rename = f_rename; fs->remove = f_remove;
    fs->set_info = f_set_info; fs->readlink = f_readlink; fs->makelink = f_makelink; fs->same = f_same;
    fs->fstype = f_fstype;
    return c;
}

/* Before every restore: what was restored earlier is old now */
void amifs_forget(struct amifs *c)
{
    struct seen *t;
    c->forgetful = 0;
    while ((t = c->seen) != 0) { c->seen = t->next; FreeMem(t, seen_size(t->cap)); }
}

void amifs_free(struct amifs *c)
{
    if (!c) return;
    amifs_leave(c);
    amifs_forget(c);
    FreeDosObject(DOS_FIB, c->fib);
    FreeMem(c, sizeof *c);
}

int amifs_absolute(struct amifs *c, const char *in, char *out, long cap)
{
    BPTR l;
    long n;
    amifs_leave(c);     /* relative to the folder of the Shell, not to the one used last */
    if (!strchr(in, ':') || *in == ':') {
        /* relative: name of the current folder plus the rest */
        l = Lock((STRPTR)(*in == ':' ? ":" : ""), SHARED_LOCK);
        if (!l) return err(IoErr(), E_READING);
        n = NameFromLock(l, (STRPTR)out, cap);
        UnLock(l);
        if (!n) return AA_E_PATH;
        if (*in == ':') in++;
        while (*in == '/') {            /* each one means the folder above */
            char *s = out + strlen(out);
            if (s[-1] == ':') return AA_E_NOTFOUND;
            while (s[-1] != '/' && s[-1] != ':') s--;
            if (s[-1] == '/') s--;
            *s = 0;
            in++;
        }
        n = (long)strlen(out);
        if (*in && out[n - 1] != ':') { if (n + 1 >= cap) return AA_E_PATH; out[n++] = '/'; out[n] = 0; }
    } else n = 0;
    if (n + (long)strlen(in) >= cap) return AA_E_PATH;
    strcpy(out + n, in);
    n = (long)strlen(out);
    if (n > 1 && out[n - 1] == '/' && out[n - 2] != '/' && out[n - 2] != ':') out[n - 1] = 0;
    return AA_OK;
}

int amifs_multi(const char *path)
{
    char name[108];
    long n = 0;
    struct DosList *d;
    int yes;
    while (path[n] && path[n] != ':' && n < 107) { name[n] = path[n]; n++; }
    if (path[n] != ':' || !n) return 0;
    name[n] = 0;
    d = LockDosList(LDF_ASSIGNS | LDF_READ);
    d = FindDosEntry(d, (STRPTR)name, LDF_ASSIGNS);
    yes = d && d->dol_Type == DLT_DIRECTORY && d->dol_misc.dol_assign.dol_List;
    UnLockDosList(LDF_ASSIGNS | LDF_READ);
    return yes;
}

int amifs_mkdirs(struct aa_fs *fs, const char *path)
{
    struct amifs *c = fs->ctx;
    long n = (long)strlen(path), i;
    char *p;
    int e = AA_OK;
    if (!(p = AllocMem(n + 1, MEMF_ANY))) return AA_E_MEMORY;
    for (i = 0; !e && i <= n; i++) {
        const char *leaf;
        BPTR l;
        if (path[i] && path[i] != '/') continue;
        if (!i || path[i - 1] == ':') continue;
        memcpy(p, path, (size_t)i); p[i] = 0;
        if ((e = go(c, p, &leaf)) != AA_OK) break;
        if ((l = Lock((STRPTR)leaf, SHARED_LOCK)) != 0) {       /* may be a link here: the user named it */
            if (!Examine(l, c->fib) || c->fib->fib_DirEntryType < 0) e = AA_E_NOTFOUND;
            else if (cut(c->fib, leaf)) e = AA_E_PATH;
            UnLock(l);
        } else e = f_mkdir(c, p);
    }
    FreeMem(p, n + 1);
    return e;
}

int amifs_measure(struct amifs *c, const char *folder, int want)
{
    int lo = 0, hi = want > AMI_NAMEMAX ? AMI_NAMEMAX : want, len = hi, n;
    long k = (long)strlen(folder);
    char *p;
    if (k + AMI_NAMEMAX + 2 > AA_FULLPATH || !(p = AllocMem(AA_FULLPATH, MEMF_ANY))) return 0;
    strcpy(p, folder);
    if (k && p[k - 1] != ':' && p[k - 1] != '/') p[k++] = '/';
    while (len > 0 && lo < hi) {
        const char *leaf;
        BPTR fh;
        memset(p + k, 'q', (size_t)len); p[k + len] = 0;
        memcpy(p + k, "amiarca", (size_t)(len < 7 ? len : 7));
        if (go(c, p, &leaf) || look(c, leaf) != AA_E_NOTFOUND) { lo = 0; break; }
        n = 0;
        if ((fh = Open((STRPTR)leaf, MODE_NEWFILE)) != 0) {
            Close(fh);
            if (!look_any(c, leaf)) n = (int)strlen((char *)c->fib->fib_FileName);
            DeleteFile((STRPTR)leaf);
        } else if (IoErr() == ERROR_DISK_FULL || IoErr() == ERROR_DISK_WRITE_PROTECTED) { lo = 0; break; }
        if (n >= len) lo = len;
        else { hi = len - 1; if (n > lo) { lo = n; break; } }   /* cut off: this is the limit */
        len = (lo + hi + 1) / 2;
    }
    FreeMem(p, AA_FULLPATH);
    return lo;
}
