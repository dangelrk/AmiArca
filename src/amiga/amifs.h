/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * amifs.h -- file system layer for AmigaOS 2.04 and newer. Rules: see
 * docs/architecture.md, "Rules for the Amiga file system layer".
 */
#ifndef AA_AMIFS_H
#define AA_AMIFS_H
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include "amiarca.h"

#define AMI_NAMEMAX 107         /* fib_FileName */

struct amifs {
    /* settings */
    int  limit;                 /* > 0: shorten longer names; 0: leave them alone */
    int  forceread;             /* lift a forbidden r bit while opening */
    const char *source;         /* backup: count long names below this folder */
    ULONG longnames;            /* ... more than 30 characters */
    void (*renamed)(const char *from, const char *to);  /* archive path, new full path */
    void (*unrestored)(const char *path);   /* r bit could not be put back */
    /* internal */
    BPTR home, cur;             /* cur: lock on the folder in dir */
    struct FileInfoBlock *fib;
    ULONG bname[66];            /* BCPL string, longword aligned */
    int  utf8, mapped;
    struct seen *seen;          /* files restored in this run */
    int  forgetful;             /* no memory to remember them: create no more */
    char comp[4 * AF_NAMEMAX];
    char dir[AA_FULLPATH], mapfrom[AF_PATHMAX + 1], mapto[AA_FULLPATH];
};

struct amifs *amifs_new(struct aa_fs *fs);
void amifs_free(struct amifs *c);
void amifs_forget(struct amifs *c);   /* before every restore */
/* give up the lock on the current folder, e.g. before disks are changed */
void amifs_leave(struct amifs *c);
/* complete path for something the user typed; it need not exist */
int  amifs_absolute(struct amifs *c, const char *in, char *out, long cap);
/* 1 = path begins with an assign to several drawers; only the first is used */
int  amifs_multi(const char *path);
/* create the folder and all folders above it */
int  amifs_mkdirs(struct aa_fs *fs, const char *path);
/* longest name (up to want) that the folder really stores; 0 = unknown */
int  amifs_measure(struct amifs *c, const char *folder, int want);
/* one part of an archive path as it will be stored; length, *changed = 1 if different */
/* what the folder does not store: AMI_NO_... */
#define AMI_NO_COMMENT  1
#define AMI_NO_PROT     2
#define AMI_NO_DATE     4
int  amifs_missing(struct amifs *c, const char *folder);
int  amifs_name(const char *s, int n, int enc, int limit, char *out, int *changed);

/* codecs.c */
void amicodec_load(int id);     /* loader for aa_codec_loader() */
void amicodec_free(void);
int  amicodec_check_xpk(const char *module);    /* 1 = usable */
extern int amicodec_error;      /* last XPK error */

#endif
