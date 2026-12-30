/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 * core.h -- interne Hilfen des Kerns.
 */
#ifndef AA_CORE_H
#define AA_CORE_H
#include <string.h>
#include "amiarca.h"

/* ---- Big-Endian -------------------------------------------------------- */
static void put16(aa_u8 *p, aa_u32 v) { p[0] = (aa_u8)(v >> 8); p[1] = (aa_u8)v; }
static void put32(aa_u8 *p, aa_u32 v)
{ p[0] = (aa_u8)(v >> 24); p[1] = (aa_u8)(v >> 16); p[2] = (aa_u8)(v >> 8); p[3] = (aa_u8)v; }
static void put64(aa_u8 *p, aa_u64 v) { put32(p, (aa_u32)(v >> 32)); put32(p + 4, (aa_u32)v); }
static aa_u32 get16(const aa_u8 *p) { return ((aa_u32)p[0] << 8) | p[1]; }
static aa_u32 get32(const aa_u8 *p)
{ return ((aa_u32)p[0] << 24) | ((aa_u32)p[1] << 16) | ((aa_u32)p[2] << 8) | p[3]; }
static aa_u64 get64(const aa_u8 *p) { return ((aa_u64)get32(p) << 32) | get32(p + 4); }

/* ---- Segmente schreiben (segw.c) ---------------------------------------- */
struct segw {
    struct aa_fs *fs;
    const char *dst;
    int name83;
    aa_u32 segsize, blocksize, methods;
    aa_u64 id, pos;             /* pos: Laenge des Blockstroms bisher */
    aa_u32 n;                   /* Nummer des letzten Segments */
    aa_u32 used, crc;
    aa_u32 blk_total, blk_left; /* laufender Block */
    void *h;
    char path[AA_FULLPATH];
};
int  segw_name(struct segw *w, aa_u32 n, char *name);
int  segw_block(struct segw *w, const aa_u8 *p, aa_u32 n, int isend);
int  segw_close(struct segw *w, int last);
/* sorgt dafuer, dass n Byte in ein Segment passen; danach steht w->n fest */
int  segw_reserve(struct segw *w, aa_u32 n);

/* ---- Segmente und Bloecke lesen (reader.c) ------------------------------ */
struct seg {
    aa_u32 no, len, first;
    aa_u64 pos;
    aa_u8  last, footok, noted;
    char  *path;
    long   pathsize;
};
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
    aa_u32 skipped;             /* zuletzt vergeblich verlangtes Segment */
    /* offenes Segment */
    void *h;
    long  cur;                  /* Index oder -1 */
    aa_u32 off;                 /* Stelle in den Nutzdaten */
    aa_u32 crcoff, crc;         /* CRC reicht bis zu dieser Stelle der Datei */
    void (*segdone)(void *ctx, const struct seg *s, aa_u32 size, aa_u32 crc);
    void *segctx;
    int  err;                   /* Grund fuer kurzes Lesen: AA_EOF, AA_E_READ, AA_E_NOTFOUND */
    /* aktueller Block */
    aa_u64 pos, blkpos;         /* naechster, aktueller Block */
    aa_u8 *raw, *pk;
    void  *work;
    long   worksize;
    aa_u8  type;
    aa_u32 num, rawlen;
    int    damage;              /* seit dem letzten Loeschen Schaden bemerkt */
    int    quiet;               /* Schaeden nicht (nochmals) melden */
    struct aa_end end;
};
int  rd_open(struct reader *r, struct aa_fs *fs, struct aa_env *env, const char *dir,
             aa_u64 id, struct aa_result *res);
void rd_close(struct reader *r);
int  rd_block(struct reader *r);        /* AA_OK, AA_EOF oder Abbruch/Speicher */
int  rd_end(struct reader *r);          /* Endeblock suchen, setzt r->end; 1 = da */
void rd_seek(struct reader *r, aa_u64 pos);
int  rd_poll(struct reader *r);

/* Satz im aktuellen Block */
struct rec { aa_u8 kind; aa_u32 num, len; const aa_u8 *body; };
int  rec_next(const aa_u8 *raw, aa_u32 rawlen, aa_u32 *off, struct rec *rc); /* 1, 0 Ende, -1 defekt */
/* Eintrag bzw. Katalogsatz auswerten; path braucht AF_PATHMAX + 1 Byte */
struct entry {
    struct aa_info info;
    char  path[AF_PATHMAX + 1];
    char  link[AF_PATHMAX + 1];
    aa_u32 status, off;         /* nur Katalog */
    aa_u64 blkpos;
};
int  rec_entry(const struct rec *rc, struct entry *e);      /* 0 = ungueltig */
int  rec_catalog(const struct rec *rc, struct entry *e);

#endif
