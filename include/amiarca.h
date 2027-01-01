/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * amiarca.h -- interface of the portable archive core. The core never calls
 * the operating system; files, memory and questions go through aa_fs and
 * aa_env (see docs/architecture.md).
 */
#ifndef AMIARCA_H
#define AMIARCA_H

#include "archive_format.h"

typedef unsigned char      aa_u8;
typedef unsigned short     aa_u16;
typedef unsigned int       aa_u32;      /* 32 bits on vbcc/m68k and all hosts */
typedef unsigned long long aa_u64;

#define AA_FULLPATH (AF_PATHMAX + 512)

enum {
    AA_OK = 0,
    AA_EOF = 1,             /* not an error: nothing left */
    AA_E_MEMORY = -1,
    AA_E_READ = -2,
    AA_E_WRITE = -3,
    AA_E_FULL = -4,         /* target full */
    AA_E_ABORT = -5,
    AA_E_NOTFOUND = -6,
    AA_E_EXISTS = -7,
    AA_E_VERSION = -8,      /* unknown format version */
    AA_E_NOARCHIVE = -9,
    AA_E_AMBIGUOUS = -10,   /* several archives in the folder */
    AA_E_PARAM = -11,
    AA_E_PATH = -12,        /* path too long or not allowed */
    AA_E_LIMIT = -13,       /* limit of the format reached */
    AA_E_UNSUPPORTED = -14,
    AA_E_PLUGIN = -15       /* backup: the plugin could not process a block */
};

struct aa_date { aa_u32 days, mins, ticks; };

/* in addition to AF_KIND_*: only reported by the file system */
#define AA_KIND_DIRLINK 100     /* hard link to a folder: skipped */
#define AA_KIND_OTHER   101     /* devices etc. */

struct aa_info {
    aa_u64 size;
    aa_u32 prot;
    struct aa_date date;
    aa_u16 uid, gid;
    aa_u16 mode;                /* Unix permissions, only if has_mode */
    aa_u8  kind, enc, has_owner, has_mode, comment_len;
    char   comment[AF_COMMENTMAX + 1];
};

/* what set_info should set */
#define AA_SET_COMMENT 1        /* and the owner */
#define AA_SET_DATE    2
#define AA_SET_PROT    4

/* Contract for set_info: works whatever the current protection is, and sets
 * the protection bits last. prot is stored unchanged with all 32 bits; note
 * that a SET r, w, e or d bit means "not allowed". A name or path that the
 * system cannot store must give an error; it must never be cut off. */

/* All functions return AA_OK or an error < 0 unless stated otherwise. Paths
 * are complete system paths built with join(). */
struct aa_fs {
    void *ctx;
    /* rel: archive path with '/', encoding enc; "" = base itself */
    int  (*join)(void *ctx, char *out, long cap, const char *base, const char *rel, int enc);
    int  (*dir_open)(void *ctx, const char *path, void **h);
    int  (*dir_next)(void *ctx, void *h, char *name, struct aa_info *info); /* 1, 0 = end, <0 */
    void (*dir_close)(void *ctx, void *h);
    int  (*open)(void *ctx, const char *path, int create, void **h);
    long (*read)(void *ctx, void *h, void *buf, long n);         /* bytes, 0 = end, <0 */
    long (*write)(void *ctx, void *h, const void *buf, long n);  /* n or <0 */
    int  (*seek)(void *ctx, void *h, aa_u64 pos);
    int  (*close)(void *ctx, void *h);          /* also reports late write errors */
    int  (*info)(void *ctx, const char *path, struct aa_info *info); /* does not follow links */
    int  (*mkdir)(void *ctx, const char *path);
    int  (*rename)(void *ctx, const char *from, const char *to);    /* never replaces */
    int  (*remove)(void *ctx, const char *path);
    int  (*set_info)(void *ctx, const char *path, const struct aa_info *info, int what);
    int  (*readlink)(void *ctx, const char *path, char *buf, long cap);  /* length or <0 */
    int  (*makelink)(void *ctx, const char *path, const char *target);
    int  (*same)(void *ctx, const char *a, const char *b);      /* 1 = the same object */
    aa_u32 (*fstype)(void *ctx, const char *path);      /* DosType, 0 = unknown; may be missing */
};

/* Notes that do not end the job */
enum {
    AA_N_UNREADABLE = 1,    /* backup: file/folder not readable */
    AA_N_READERR,           /* backup: read error, file incomplete */
    AA_N_CHANGED,           /* backup: file changed while being read */
    AA_N_BADNAME,           /* name not allowed or too long */
    AA_N_SKIPPED_LINK,      /* hard link to a folder skipped */
    AA_N_SKIPPED_TARGET,    /* target folder is inside the source */
    AA_N_SKIPPED_OTHER,
    AA_N_SEGMENT_MISSING,   /* num = segment */
    AA_N_SEGMENT_CRC,       /* num = segment */
    AA_N_SEGMENT_DUPLICATE,
    AA_N_SEGMENT_HEAD,      /* header damaged, position recovered; num = segment */
    AA_N_SEGMENT_READ,      /* read error, num = segment */
    AA_N_FOREIGN,           /* foreign archive in the folder */
    AA_N_BLOCK,             /* damaged block, num = number or AF_NONE */
    AA_N_METHOD,            /* method num is not available here */
    AA_N_DAMAGED,           /* file damaged, not restored */
    AA_N_KEPT,              /* file damaged, remains kept */
    AA_N_LOST,              /* file/folder missing completely */
    AA_N_INCOMPLETE_SRC,    /* was already incomplete at backup time, num = AF_ST_... */
    AA_N_NOCATALOG,         /* catalog missing: list of losses incomplete */
    AA_N_NOEND,             /* no end block: archive incomplete */
    AA_N_EXISTS,            /* existing file skipped */
    AA_N_LEFTOVER,          /* replaced file could not be deleted, now has this name */
    AA_N_CREATE,            /* file/folder could not be created */
    AA_N_META,              /* metadata not (completely) set, or lost */
    AA_N_LINK_SKIPPED,      /* soft link not created */
    AA_N_REJECTED,          /* dangerous or invalid entry */
    AA_N_OLDNAME,           /* replacing failed half way: the existing file now has this name */
    AA_N_NOMATCH            /* selected path is not in the archive */
};

enum { AA_ASK_OVERWRITE = 1, AA_ASK_SEGMENT, AA_ASK_MORE };
enum { AA_NO = 0, AA_YES = 1, AA_NOMORE = 2 };

struct aa_progress {
    const char *path;       /* current archive path */
    aa_u64 bytes;           /* raw data processed */
    aa_u32 entries, segment;
    aa_u64 packed, packed_of;   /* backup: archive so far, and the raw data in it; else 0 */
    aa_u64 file_done, file_size;        /* of the file path */
    int    slow;                /* a block is packed next, that may take seconds: show this now */
};

struct aa_env {
    void *ctx;
    void *(*alloc)(void *ctx, long n);
    void (*free)(void *ctx, void *p, long n);
    int  (*poll)(void *ctx, const struct aa_progress *p);       /* != 0: abort */
    void (*note)(void *ctx, int code, const char *path, aa_u32 num);
    /* AA_ASK_OVERWRITE: path exists. AA_ASK_SEGMENT: segment num is missing;
     * AA_ASK_MORE: segment num may exist, the end of the archive is unknown.
     * With AA_YES buf holds the folder where it can be found now, AA_NO: this one
     * is not available, AA_NOMORE: do not ask for segments again. path: the
     * folder of the archive. */
    int  (*ask)(void *ctx, int what, const char *path, aa_u32 num, char *buf, long cap);
    void (*now)(void *ctx, struct aa_date *d);
    aa_u64 (*random)(void *ctx);
};

/* ---- checksum, compression --------------------------------------------- */
aa_u32 aa_crc32(aa_u32 crc, const void *p, long n);     /* start with crc = 0 */

#define AA_UNPACK_OTHER (-2L)

/* What a plugin needs beyond the others */
struct aa_codec_ext {
    aa_u8 always;               /* never store a block raw: the backup fails instead */
    aa_u8 catalog;              /* the catalog goes through this method, too */
    long  expand;               /* with always: packed may be this much longer than raw */
    /* called before every block. archive: lower half of the archive ID. *crc is the CRC32 of
     * the raw data: pack() may replace what is stored, unpack() must put the real one back.
     * Valid until it returns. */
    void (*block)(aa_u32 num, int type, aa_u32 archive, aa_u32 *crc);
};

/* A compression method. Built-in ones are in codec.c; external ones (XPK or
 * powerpacker.library on the Amiga) are added with aa_codec_register(). */
struct aa_codec {
    aa_u8       id;             /* number in the block header */
    aa_u8       external;       /* stored data starts with its own CRC32,
                                   checked before unpack() is called */
    const char *name;
    const char *const *levels;  /* names of the levels, ends with 0; may be 0 */
    long        slack;          /* unpack() may write this far beyond cap */
    long (*pack_work)(long blocksize, int level);
    long (*unpack_work)(long blocksize);
    /* packed length, 0 = does not fit into cap. param: extra setting of the
     * method, for XPK the module ("NUKE"), else 0 */
    long (*pack)(const aa_u8 *src, long n, aa_u8 *dst, long cap, void *work,
                 int level, const char *param);
    /* raw length, -1 = damaged, AA_UNPACK_OTHER = intact, but not possible with
     * this program; never writes beyond cap + slack */
    long (*unpack)(const aa_u8 *src, long n, aa_u8 *dst, long cap, void *work);
    const struct aa_codec_ext *ext;     /* 0 = nothing special */
};
const struct aa_codec *aa_codec_find(int id);           /* 0 = not available */
const struct aa_codec *aa_codec_at(int index);          /* 0 = end */
int  aa_codec_register(const struct aa_codec *c);       /* c must stay valid */
void aa_codec_unregister(int id);
/* Called once per archive for each method it uses that is not registered yet;
 * may register it. So libraries are only opened when they are needed. */
void aa_codec_loader(void (*load)(int id));
void aa_codec_need(aa_u32 methods);
/* "store", "lz4 fast", "xpk NUKE" ... from the segment header; out: 40 bytes */
void aa_compression_text(char *out, aa_u32 methods, aa_u32 detail);
/* "FFS (DOS\3)", "PFS (PFS\3)" ...; out: 40 bytes */
void aa_fstype_text(char *out, aa_u32 type);

/* ---- paths and exclusion rules ----------------------------------------- */
int aa_path_ok(const char *p, long len);
int aa_fold(int c, int enc);                            /* upper case */
int aa_path_equal(const char *a, const char *b, int enc);
/* 1 if p equals sel or lies below it */
int aa_path_under(const char *p, const char *sel, int enc);

struct aa_rule { struct aa_rule *next; aa_u8 negate, dironly, anchored; long size; char pat[1]; };
struct aa_ignore { struct aa_rule *first, *last; };
void aa_ignore_init(struct aa_ignore *ig);
int  aa_ignore_line(struct aa_ignore *ig, struct aa_env *env, const char *line, long len);
int  aa_ignore_load(struct aa_ignore *ig, struct aa_env *env, struct aa_fs *fs, const char *path);
int  aa_ignore_match(const struct aa_ignore *ig, const char *path, int isdir, int enc);
void aa_ignore_free(struct aa_ignore *ig, struct aa_env *env);

/* ---- jobs ---------------------------------------------------------------- */
struct aa_backup_opt {
    const char *src, *dst;      /* folders; dst must exist */
    aa_u32 segsize, blocksize;
    int codec, level;
    const char *codec_param;
    int name83;                 /* ARCA0001.ACA instead of backup_0001.arca */
    int no_config;              /* leave out amiarca.cfg of the root folder */
    int no_verify;
    const struct aa_ignore *ignore;
};

struct aa_result {
    aa_u32 files, dirs, links;
    aa_u64 bytes;               /* file contents */
    aa_u64 packed;              /* length of the block stream */
    aa_u32 segments;
    aa_u32 warnings;            /* entries not (completely) saved, paths not found */
    aa_u32 meta;                /* comment, date or protection not set */
    aa_u32 damaged, lost;       /* reading: damaged and missing entries */
    aa_u32 failed;              /* could not be created, rejected */
    aa_u32 skipped;             /* existing, skipped */
    aa_u32 defects;             /* damaged blocks and segments */
    aa_u32 unusable;            /* how many of the defects are intact blocks that this program could
                                   not unpack: module or plugin missing, wrong password */
    aa_u8  has_end;             /* end block present */
    aa_u8  verified;            /* backup.sum written or matching */
    aa_u64 id;
    aa_u32 methods, detail;     /* from the segment headers, see aa_compression_text() */
    aa_u32 fstype;              /* aa_list: file system of the source, 0 = unknown */
    char   exists[64];          /* aa_backup, AA_E_EXISTS: the file in the way, may be cut */
};
#define AA_CLEAN(r) (!(r)->damaged && !(r)->lost && !(r)->failed && !(r)->defects && (r)->has_end)

int aa_backup(struct aa_fs *fs, struct aa_env *env, const struct aa_backup_opt *o,
              struct aa_result *res);

/* What would aa_backup() save? Fills files, dirs, links and bytes, for a progress
 * bar. Nothing is written, nothing reported. */
int aa_count(struct aa_fs *fs, struct aa_env *env, const struct aa_backup_opt *o,
             struct aa_result *res);

enum { AA_OVER_ASK = 0, AA_OVER_SKIP, AA_OVER_REPLACE };
struct aa_extract_opt {
    const char *src;            /* folder with the segments */
    aa_u64 id;                  /* 0 = the only archive there */
    const char *dst;            /* 0 = verify only */
    int overwrite, keep_damaged;
    int write_info;             /* verify only: create backup.sum */
    const char *const *select;  /* archive paths, 0 = everything */
    int nselect;
    const char *select_alt;     /* 0 or: [i] != 0 = other spelling of select[i - 1] */
};
int aa_extract(struct aa_fs *fs, struct aa_env *env, const struct aa_extract_opt *o,
               struct aa_result *res);

/* Archive ID of one segment file, so that any part can be named to open the
 * archive. AA_OK with *id = 0: header damaged, search the folder instead. */
int aa_identify(struct aa_fs *fs, const char *path, aa_u64 *id);

struct aa_listed {
    const char *path;
    struct aa_info info;        /* without comment */
    aa_u32 status;
};
int aa_list(struct aa_fs *fs, struct aa_env *env, const char *src, aa_u64 id,
            void (*show)(void *ctx, const struct aa_listed *e), void *ctx, struct aa_result *res);

#endif
