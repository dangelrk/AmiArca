/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * job.h -- backup, restore, verify and list with all messages, shared by the
 * Shell program (cli.c) and the window (gui.c). They only supply a struct ui.
 */
#ifndef AA_JOB_H
#define AA_JOB_H
#include "amifs.h"

enum { RC_OK = 0, RC_WARN = 5, RC_ERROR = 10, RC_FAIL = 20 };
enum { UI_NO, UI_YES, UI_ALL, UI_NONE };

struct job_stat {
    const char *what;                   /* "Counting", "Saving", "Testing", ... */
    aa_u64 total;                       /* bytes to do, 0 = unknown */
    ULONG secs, rate, left;             /* since what began; KB per second; seconds to go, 0 = unknown */
    ULONG problems;                     /* reported so far */
    aa_u64 raw, packed;                 /* compression: raw KB became packed KB; 0 = unknown */
    ULONG parts;                        /* segments of the archive, 0 = not known yet */
};

struct ui {
    void (*text)(const char *s);        /* piece of a message; lines end with \n */
    void (*progress)(const struct aa_progress *p, const struct job_stat *s);
    int  (*stopped)(void);
    int  total;                         /* find out the size before BACKUP and VERIFY */
    int  asking;                        /* 0: the five functions below are not called */
    int  (*replace)(const char *path);  /* UI_... */
    /* more: nobody knows whether it exists; dir: folder of the archive. UI_YES: folder
     * in buf, UI_NO: this one is not available, UI_NONE: no more segments */
    int  (*segment)(ULONG num, int more, const char *dir, char *buf, long cap);
    int  (*names)(void);                /* too long: 's'horten, 'l'eave out, 'c'ancel */
    int  (*confirm)(const char *question);
    /* a password, not visible while it is typed; buf: 256 bytes. Length, 0 = none */
    int  (*secret)(const char *question, char *buf);
};

extern struct amifs *afs;
extern int job_quiet;                   /* no hint about exclusion rules */

/* before and after every job; 0 = not enough memory */
int  job_begin(const struct ui *u);
void job_end(void);
ULONG job_percent(aa_u64 part, aa_u64 all);     /* rounded */
ULONG job_problems(void);               /* in the last job */
ULONG job_memory(int now);              /* bytes used by the core: at most, or now */

int  job_backup(const char *from, const char *to, struct aa_backup_opt *o, char **exclude, const char *config);
int  job_extract(const char *archive, const char *to, struct aa_extract_opt *o, const char *longnames);
int  job_list(const char *archive);

/* PACK value into o; module: 8 bytes; level 0 = not given. RC_OK or RC_FAIL */
int  job_fastcpu(void);          /* 68020 or better: Arca is the default instead of LZ4 */
int  job_pack(struct aa_backup_opt *o, const char *pack, const LONG *level, char *module);
/* plugin in o, asks for a password if it wants one; level 0 = not given. RC_OK or RC_FAIL */
int  job_plugin(struct aa_backup_opt *o, const char *id, const LONG *level);
int  job_plugins(void);                 /* list them; needs job_begin() */
#define LEVELTEXT 7                     /* more does not fit into the gadget of the window */
/* Names of the levels, each at most LEVELTEXT characters, without job_begin(). Number, -1 = the plugin
 * cannot be used and job_why says why */
int  job_levels(const char *id, char (*out)[16], int max, int *preset);
extern const char *job_why;
/* "Run length (password)", without job_begin(); valid until the next call */
const char *job_about(const char *id, int max);        /* max = characters of the name, up to 40 */
extern const char *job_passfile;        /* the first line is the password; 0 = ask */
ULONG job_size(const char *s);          /* segment size, 0 = invalid */
int  job_same(const char *a, const char *b);    /* case does not matter */

void say(const char *fmt, ...);         /* RawDoFmt; only %s %l. arguments */
int  complain(const char *t);           /* returns RC_FAIL */
int  failed(int e);
const char *name_text(const char *s);   /* without control characters, UTF-8 converted */
void format(char *out, const char *fmt, ...);

int  keymap(const char *file);          /* bootdisk.c; "" = print the name */
int  same_drive(void);
#endif
