/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * hostfs.h -- file access for macOS, Linux and Windows.
 */
#ifndef HOSTFS_H
#define HOSTFS_H
#include <stdio.h>
#include "amiarca.h"

struct hostfs {
    int   windows_names;        /* replace what Windows cannot store */
    FILE *meta;                 /* Amiga metadata as text, or 0 */
    void (*renamed)(const char *from, const char *to);   /* name had to be changed */
    size_t rootlen;             /* length of the target folder, for meta */
    /* internal */
    char *mapfrom, *mapto;
    aa_u64 *seen;
    size_t nseen, capseen;
};
void hostfs_init(struct aa_fs *fs, struct hostfs *h);
void hostfs_free(struct hostfs *h);

/* ISO-8859-1 to UTF-8; out needs 2 * strlen + 1 bytes */
void latin1_utf8(char *out, const char *in);
int  utf8_valid(const char *s);
/* first character that ISO-8859-1 does not have, 0 = none */
unsigned long utf8_not_latin1(const char *s);
void utf8_compose(char *s);     /* macOS only, see hostfs.c */
char *host_absolute(const char *path);          /* to be freed */
int  host_isdir(const char *path);
int  host_mkdirs(const char *path);
/* folder part of a path; "." if there is none */
void host_dirname(char *out, const char *path, size_t cap);
FILE *host_fopen(const char *path, const char *mode);
#endif
