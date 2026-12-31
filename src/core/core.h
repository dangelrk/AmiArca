/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 * core.h -- internal helpers of the core.
 */
#ifndef AA_CORE_H
#define AA_CORE_H
#include <string.h>
#include "amiarca.h"

/* ---- big endian -------------------------------------------------------- */
static void put16(aa_u8 *p, aa_u32 v) { p[0] = (aa_u8)(v >> 8); p[1] = (aa_u8)v; }
static void put32(aa_u8 *p, aa_u32 v)
{ p[0] = (aa_u8)(v >> 24); p[1] = (aa_u8)(v >> 16); p[2] = (aa_u8)(v >> 8); p[3] = (aa_u8)v; }
static void put64(aa_u8 *p, aa_u64 v) { put32(p, (aa_u32)(v >> 32)); put32(p + 4, (aa_u32)v); }
static aa_u32 get16(const aa_u8 *p) { return ((aa_u32)p[0] << 8) | p[1]; }
static aa_u32 get32(const aa_u8 *p)
{ return ((aa_u32)p[0] << 24) | ((aa_u32)p[1] << 16) | ((aa_u32)p[2] << 8) | p[3]; }
static aa_u64 get64(const aa_u8 *p) { return ((aa_u64)get32(p) << 32) | get32(p + 4); }

/* ---- writing segments (segw.c) ------------------------------------------ */
struct segw {
    struct aa_fs *fs;
    const char *dst;
    int name83;
    aa_u32 segsize, blocksize, methods, detail;
    aa_u64 id, pos;             /* pos: length of the block stream so far */
    aa_u32 n;                   /* number of the last segment */
    aa_u32 used, crc;
    aa_u32 blk_total, blk_left; /* current block */
    void *h;
    char path[AA_FULLPATH];
};
int  segw_name(struct segw *w, aa_u32 n, char *name);
int  segw_block(struct segw *w, const aa_u8 *p, aa_u32 n, int isend);
int  segw_close(struct segw *w, int last);
/* make sure n bytes fit into one segment; w->n is final afterwards */
int  segw_reserve(struct segw *w, aa_u32 n);

/* ---- reading segments and blocks (reader.c) ----------------------------- */
struct seg {
    aa_u32 no, len, first;
    aa_u64 pos;
    aa_u8  last, footok, noted;
    char  *path;
    long   pathsize;
};
/* checksums next to the segments. Never .info: on the Amiga that is an icon, and the
 * Workbench hides it. Archives made before have SUM_OLD, it is only read. */
#define SUM_NAME  "backup.sum"
#define SUM_OLD   "backup.info"
#define SUM_MAGIC "AmiArca-Info 1"
struct aa_end {
    aa_u64 catpos, catlen, total, bytes;
    aa_u32 ncat, ndata, entries, segments, bad;
};
struct reader {
    struct aa_fs *fs;
    struct aa_env *env;
    struct aa_result *res;
    struct aa_progress prog;
    char dir[AA_FULLPATH];
    aa_u64 id;
    aa_u32 blocksize;
    struct seg *segs;
    aa_u32 nseg, capseg;
    aa_u32 methnoted;           /* unavailable methods already reported */
    aa_u8  gone[256];           /* bits: segments known to be missing, not asked for again */
    aa_u32 skipped;             /* the same for the last number above 2047 */
    int    nomore;              /* do not ask for segments again */
    /* open segment */
    void *h;
    long  cur;                  /* index or -1 */
    aa_u32 off;                 /* position in the payload */
    aa_u32 crcoff, crc;         /* the CRC covers the file up to here */
    void (*segdone)(void *ctx, const struct seg *s, aa_u32 size, aa_u32 crc);
    void *segctx;
    int  err;                   /* reason for a short read: AA_EOF, AA_E_READ, AA_E_NOTFOUND */
    /* current block */
    aa_u64 pos, blkpos;         /* next block, current block */
    aa_u8 *raw, *pk;
    void  *work;
    long   worksize, rawsize;
    aa_u8  type;
    aa_u32 num, rawlen;
    int    damage;              /* damage seen since last cleared */
    int    quiet;               /* do not report damage (again) */
    struct aa_end end;
};
int  rd_open(struct reader *r, struct aa_fs *fs, struct aa_env *env, const char *dir,
             aa_u64 id, struct aa_result *res);
void rd_close(struct reader *r);
int  rd_block(struct reader *r);        /* AA_OK, AA_EOF or abort/memory */
int  rd_end(struct reader *r);          /* look for the end block, sets r->end; 1 = found */
void rd_seek(struct reader *r, aa_u64 pos);
int  rd_poll(struct reader *r);

/* record in the current block */
struct rec { aa_u8 kind; aa_u32 num, len; const aa_u8 *body; };
int  rec_next(const aa_u8 *raw, aa_u32 rawlen, aa_u32 *off, struct rec *rc); /* 1, 0 end, -1 damaged */
/* decode an entry or catalog record; path needs AF_PATHMAX + 1 bytes */
struct entry {
    struct aa_info info;
    char  path[AF_PATHMAX + 1];
    char  link[AF_LINKMAX + 1];
    aa_u32 status, off;         /* catalog only */
    aa_u64 blkpos;
};
int  rec_entry(const struct rec *rc, struct entry *e);      /* 0 = invalid */
int  rec_catalog(const struct rec *rc, struct entry *e);

#endif
