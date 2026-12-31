/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * memfs.h -- file system in memory for the tests, with configurable errors.
 * Counts open handles and requested memory.
 */
#ifndef MEMFS_H
#define MEMFS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "amiarca.h"

struct node {
    struct node *next;
    char *path;
    aa_u8 *data;
    long size, cap;
    struct aa_info info;
    char *link;
    long badfrom;       /* read error from here on, -1 = none */
    long badto;
    int noopen, grow;
};
struct hnd { struct node *n; long pos; int dir, create; };

static struct node *nodes;
static int handles;
static long membytes, mempeak;
static long ops, failop = -1;           /* call number failop fails */
static int failcode;
static long allocs, failalloc = -1;
static long diskfree = -1;              /* -1 = unlimited */

static struct node *mfind(const char *p)
{ struct node *n; for (n = nodes; n; n = n->next) if (!strcmp(n->path, p)) return n; return 0; }

static struct node *madd(const char *p, int kind, const void *d, long size)
{
    struct node *n = calloc(1, sizeof *n), **q = &nodes;
    n->path = malloc(strlen(p) + 1); strcpy(n->path, p);
    n->info.kind = (aa_u8)kind; n->info.date.days = 17000; n->badfrom = n->badto = -1;
    if (size) { n->data = malloc((size_t)size); memcpy(n->data, d, (size_t)size); }
    n->size = n->cap = size;
    while (*q) q = &(*q)->next;
    *q = n;
    return n;
}
static void mdel(struct node *x)
{
    struct node **q = &nodes;
    while (*q != x) q = &(*q)->next;
    *q = x->next; free(x->path); free(x->data); free(x->link); free(x);
}
/* deletes prefix and everything below */
static void mclear(const char *prefix)
{
    struct node *n = nodes, *t; size_t l = strlen(prefix);
    for (; n; n = t) { t = n->next; if (!strncmp(n->path, prefix, l) && (!l || !n->path[l] || n->path[l] == '/')) mdel(n); }
}
static int mcount(const char *dir)
{ struct node *n; int c = 0; size_t l = strlen(dir); for (n = nodes; n; n = n->next) if (!strncmp(n->path, dir, l) && n->path[l] == '/') c++; return c; }

static size_t namemax = 255;            /* longest name the target can store */
static int longname(const char *p) { const char *s = strrchr(p, '/'); return strlen(s ? s + 1 : p) > namemax; }
static long failfrom=-1; static int whole; static int setfail;
static int tick(void) { if(failfrom>=0&&ops>=failfrom){ops++;return failcode;} return ops++ == failop ? failcode : 0; }

/* like a real file system: changes in a folder set its date */
static void touch(const char *p)
{
    struct node *n; char *d = malloc(strlen(p) + 1), *s;
    strcpy(d, p); s = strrchr(d, '/');
    if (s) { *s = 0; if ((n = mfind(d)) != 0) n->info.date.mins = 1439; }
    free(d);
}

static int f_join(void *c, char *o, long cap, const char *b, const char *r, int enc)
{
    (void)c; (void)enc;
    if ((long)(strlen(b) + strlen(r) + 2) > cap) return AA_E_PATH;
    strcpy(o, b); if (*r) { strcat(o, "/"); strcat(o, r); }
    return AA_OK;
}
static struct hnd *mkh(struct node *n) { struct hnd *h = calloc(1, sizeof *h); h->n = n; handles++; return h; }
static int f_dir_open(void *c, const char *p, void **h)
{
    struct node *n = mfind(p); struct hnd *x; int e = tick(); (void)c;
    if (e) return e;
    if (!n || n->info.kind != AF_KIND_DIR) return AA_E_NOTFOUND;
    if (n->noopen) return AA_E_READ;
    x = mkh(n); x->dir = 1; *h = x; return AA_OK;
}
static int f_dir_next(void *c, void *hv, char *name, struct aa_info *in)
{
    struct hnd *h = hv; struct node *n; long i = 0; size_t l = strlen(h->n->path); int e = tick(); (void)c;
    if (e) return e;
    for (n = nodes; n; n = n->next) {
        if (strncmp(n->path, h->n->path, l) || n->path[l] != '/' || strchr(n->path + l + 1, '/')) continue;
        if (i++ < h->pos) continue;
        h->pos++;
        strcpy(name, n->path + l + 1);
        *in = n->info; in->size = (aa_u64)n->size;
        return 1;
    }
    return 0;
}
static void f_dir_close(void *c, void *h) { (void)c; handles--; free(h); }
static int f_open(void *c, const char *p, int create, void **h)
{
    struct node *n = mfind(p); struct hnd *x; int e = tick(); (void)c;
    if (e) return e;
    if (create) {
        char *d = malloc(strlen(p) + 1), *s;
        struct node *dn;
        strcpy(d, p); s = strrchr(d, '/'); if (s) *s = 0;
        dn = mfind(d); free(d);
        if (n) { printf("core overwrites %s\n", p); exit(20); }
        if (!dn || dn->info.kind != AF_KIND_DIR) { printf("core writes outside a folder: %s\n", p); exit(20); }
        n = madd(p, AF_KIND_FILE, 0, 0); touch(p);
    }
    if (!n) return AA_E_NOTFOUND;
    if (n->noopen || n->info.kind != AF_KIND_FILE) return AA_E_READ;
    x = mkh(n); x->create = create; *h = x;
    return AA_OK;
}
static long f_read(void *c, void *hv, void *b, long k)
{
    struct hnd *h = hv; struct node *n = h->n; int e = tick(); (void)c;
    if (e) return e;
    if (k > n->size - h->pos) k = n->size - h->pos;
    if (k < 0) k = 0;
    if (n->badfrom >= 0 && h->pos < n->badto && h->pos + k > n->badfrom) {
        if (whole) return AA_E_READ;
        k = n->badfrom - h->pos;
        if (k <= 0) return AA_E_READ;
    }
    if (k) memcpy(b, n->data + h->pos, (size_t)k);
    h->pos += k;
    if (n->grow && n->size < 200000L) { n->grow = 0; n->info.date.ticks++; }
    return k;
}
static long f_write(void *c, void *hv, const void *b, long k)
{
    struct hnd *h = hv; struct node *n = h->n; int e = tick(); (void)c;
    if (e) return e;
    if (diskfree >= 0) { if (diskfree < k) return AA_E_FULL; diskfree -= k; }
    if (n->size + k > n->cap) {
        n->cap = n->cap + n->cap / 2 + k;
        n->data = realloc(n->data, (size_t)n->cap);
        if (!n->data) { printf("out of memory in the test\n"); exit(20); }
    }
    memcpy(n->data + n->size, b, (size_t)k); n->size += k; h->pos = n->size;
    return k;
}
static int f_seek(void *c, void *hv, aa_u64 p)
{ struct hnd *h = hv; int e = tick(); (void)c; if (e) return e; if (p > (aa_u64)h->n->size) return AA_E_READ; h->pos = (long)p; return AA_OK; }
static int f_close(void *c, void *h) { int e = ((struct hnd *)h)->create ? tick() : 0; (void)c; handles--; free(h); return e; }
static int f_info(void *c, const char *p, struct aa_info *in)
{ struct node *n = mfind(p); int e = tick(); (void)c; if (e) return e; if (!n) return AA_E_NOTFOUND; *in = n->info; in->size = (aa_u64)n->size; return AA_OK; }
static int f_mkdir(void *c, const char *p)
{ int e = tick(); (void)c; if (e) return e; if (mfind(p)) return AA_E_EXISTS; if (longname(p)) return AA_E_PATH; madd(p, AF_KIND_DIR, 0, 0); touch(p); return AA_OK; }
static int f_rename(void *c, const char *a, const char *b)
{
    struct node *n = mfind(a); int e = tick(); (void)c;
    if (e) return e;
    if (!n) return AA_E_NOTFOUND;
    if (mfind(b)) return AA_E_EXISTS;
    if (longname(b)) return AA_E_PATH;
    free(n->path); n->path = malloc(strlen(b) + 1); strcpy(n->path, b); touch(b);
    return AA_OK;
}
/* as on the Amiga: a set d bit forbids deleting */
static int f_remove(void *c, const char *p)
{ struct node *n = mfind(p); (void)c; if (!n) return AA_E_NOTFOUND; if (n->info.prot & 1) return AA_E_WRITE; mdel(n); touch(p); return AA_OK; }
static int f_set_info(void *c, const char *p, const struct aa_info *in, int what)
{
    struct node *n = mfind(p); int e = tick(); (void)c;
    if (setfail) return AA_E_WRITE;
    if (e) return e;
    if (!n) return AA_E_NOTFOUND;
    if (what & AA_SET_COMMENT) {
        strcpy(n->info.comment, in->comment); n->info.comment_len = in->comment_len;
        n->info.has_owner = in->has_owner; n->info.uid = in->uid; n->info.gid = in->gid;
    }
    if (what & AA_SET_DATE) n->info.date = in->date;
    if (what & AA_SET_PROT) n->info.prot = in->prot;
    return AA_OK;
}
static int f_readlink(void *c, const char *p, char *b, long cap)
{ struct node *n = mfind(p); int e = tick(); (void)c; if (e) return e; if (!n || !n->link || (long)strlen(n->link) >= cap) return AA_E_READ; strcpy(b, n->link); return (int)strlen(b); }
static int f_makelink(void *c, const char *p, const char *t)
{
    struct node *n; int e = tick(); (void)c;
    if (e) return e;
    if (mfind(p)) return AA_E_EXISTS;
    n = madd(p, AF_KIND_LINK, 0, 0); n->link = malloc(strlen(t) + 1); strcpy(n->link, t); touch(p); return AA_OK;
}
static int f_same(void *c, const char *a, const char *b) { (void)c; return !strcmp(a, b); }
static struct aa_fs mfs = { 0, f_join, f_dir_open, f_dir_next, f_dir_close, f_open, f_read, f_write, f_seek,
    f_close, f_info, f_mkdir, f_rename, f_remove, f_set_info, f_readlink, f_makelink, f_same, 0 };

/* ---- environment ---- */
#define NOTES 40
static int notes[NOTES];
static int echo;
static int answer;                      /* for AA_ASK_OVERWRITE */
static aa_u32 asked[99], shelf, lostseg; static int nask;     /* segments asked for; folders disk1 ... disk(shelf) */
static const char *deliver;             /* folder for AA_ASK_SEGMENT */
static long polls, abortat = -1;
static aa_u64 rndid;
/* which paths were reported as lost? */
static int marked(int code) { return code == AA_N_DAMAGED || code == AA_N_KEPT || code == AA_N_LOST; }
static char *reported;
static long replen, repcap;

static void *e_alloc(void *c, long n)
{ (void)c; if (allocs++ == failalloc) return 0; membytes += n; if (membytes > mempeak) mempeak = membytes; return malloc((size_t)n); }
static void e_free(void *c, void *p, long n) { (void)c; membytes -= n; free(p); }
static int e_poll(void *c, const struct aa_progress *p) { (void)c; (void)p; return polls++ == abortat; }
static void e_note(void *c, int code, const char *path, aa_u32 num)
{
    (void)c;
    if (code > 0 && code < NOTES) notes[code]++;
    if (echo) printf("  note %d %s %lu\n", code, path ? path : "-", (unsigned long)num);
    if (marked(code) && path) {
        long n = (long)strlen(path) + 1;
        if (code == AA_N_KEPT) { char *q = strstr(path, ".damaged"); if (q) n = (long)(q - path) + 1; }
        if (replen + n > repcap) { repcap = repcap * 2 + n + 256; reported = realloc(reported, (size_t)repcap); }
        memcpy(reported + replen, path, (size_t)(n - 1)); reported[replen + n - 1] = 0; replen += n;
    }
}
static int isreported(const char *p)
{ long i; int c = 0; for (i = 0; i < replen; i += (long)strlen(reported + i) + 1) if (!strcmp(reported + i, p)) c++; return c; }
static int e_ask(void *c, int what, const char *p, aa_u32 n, char *b, long cap)
{
    (void)c; (void)p; (void)n; (void)cap;
    if (what == AA_ASK_OVERWRITE) return answer;
    if (nask < 99) asked[nask++] = n;
    if (shelf) {                        /* one folder per segment, as on floppy disks */
        if (n == lostseg) return AA_NO;
        if (n > shelf) return AA_NOMORE;
        sprintf(b, "disk%lu", (unsigned long)n); return AA_YES;
    }
    if (!deliver) return AA_NOMORE;
    strcpy(b, deliver); deliver = 0; return AA_YES;
}
static void e_now(void *c, struct aa_date *d) { (void)c; d->days = 17895; d->mins = 1080; d->ticks = 0; }
static aa_u64 e_random(void *c) { (void)c; return rndid ? rndid : ((aa_u64)0x01234567u << 32 | 0x89ABCDEFu); }
static struct aa_env menv = { 0, e_alloc, e_free, e_poll, e_note, e_ask, e_now, e_random };
static void reset(void) { memset(notes, 0, sizeof notes); replen = 0; }
#endif
