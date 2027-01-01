/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * cli.c -- AmiArcaCLI, the program for the Shell: BACKUP, RESTORE, VERIFY, LIST, PLUGINS.
 * The window is a program of its own (gui.c). No stdio, only dos.library.
 */
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "job.h"
#include "version.h"

#define PROG AA_NAME "CLI"
#define TITLE PROG " " AA_VERSION " (" AA_DATE ")"

/* The vbcc startup code switches to a stack of this size before main() */
unsigned long __stack = 16384;

const char version_tag[] = "$VER: " TITLE;

static BPTR out, report;
static int badreport;
static int quiet, tty, progress_on;
static LONG shown;

/* ---- struct ui for the Shell ---------------------------------------------------------- */
static void clear_progress(void)
{
    if (progress_on) { FPuts(out, (STRPTR)"\r\x9bK"); progress_on = 0; }
}
static void sh_text(const char *s)
{
    clear_progress();
    FPuts(out, (STRPTR)s);
    if (report && FPuts(report, (STRPTR)s)) badreport = 1;
}
static int sh_stopped(void) { return CheckSignal(SIGBREAKF_CTRL_C) != 0; }
static void sh_progress(const struct aa_progress *p, const struct job_stat *s)
{
    struct DateStamp d;
    if (quiet || !tty) return;
    DateStamp(&d);
    if (d.ds_Tick / 50 == shown) return;
    shown = d.ds_Tick / 50;
    FPrintf(out, "\r\x9bK%s: %lu entries, %lu KB, %lu KB/s, segment %lu", s->what, p->entries, (ULONG)(p->bytes >> 10), s->rate, p->segment);
    if (p->packed_of) FPrintf(out, ", packed to %lu%%", job_percent(s->packed, s->raw));
    Flush(out);
    progress_on = 1;
}
static int read_line(char *b, long cap)
{
    long n;
    Flush(out);
    if (!FGets(Input(), (STRPTR)b, cap - 1)) return 0;
    n = (long)strlen(b);
    if (n && b[n - 1] == '\n') b[n - 1] = 0;
    return 1;
}
static int sh_replace(const char *path)
{
    char b[16];
    for (;;) {
        clear_progress();
        FPrintf(out, "%s exists. Replace? [y]es, [n]o, [a]ll, [s]kip all: ", path);
        if (!read_line(b, sizeof b)) return UI_NONE;
        switch (*b | 32) {
        case 'y': return UI_YES;
        case 'n': return UI_NO;
        case 'a': return UI_ALL;
        case 's': return UI_NONE;
        }
    }
}
static int sh_segment(ULONG num, int more, const char *dir, char *buf, long cap)
{
    (void)dir;
    clear_progress();
    FPrintf(out, more ? "Is there a segment %lu?" : "Segment %lu is missing.", num);
    FPuts(out, (STRPTR)" Drawer where it is (Return = not available, - = no more segments): ");
    if (!read_line(buf, cap) || !strcmp(buf, "-")) return UI_NONE;
    return *buf ? UI_YES : UI_NO;
}
static int sh_names(void)
{
    char b[16];
    for (;;) {
        FPuts(out, (STRPTR)"[s]horten them (a list follows), [l]eave them out, [c]ancel: ");
        if (!read_line(b, sizeof b)) return 'c';
        *b |= 32;
        if (*b == 's' || *b == 'l' || *b == 'c') return *b;
    }
}
static int sh_confirm(const char *q)
{
    char b[16];
    FPrintf(out, "%s [y]es, [n]o: ", q);
    return read_line(b, sizeof b) && (*b | 32) == 'y';
}
/* raw keys, so that nothing but stars appears */
static int sh_secret(const char *q, char *b)
{
    int n = 0, esc = 0, ok = 0;
    UBYTE c;
    clear_progress();
    FPrintf(out, "%s ", q);
    Flush(out);
    if (!SetMode(Input(), 1)) { FPuts(out, (STRPTR)"\nThis console cannot hide it. Please use PASSFILE.\n"); return 0; }
    while (Read(Input(), &c, 1) == 1) {
        if (esc) { if (c >= 64 && c != '[') esc = 0; continue; }        /* cursor keys and the like */
        if (c == 0x9B || c == 27) { esc = 1; continue; }
        if (c == 3 || c == 28) { Signal(FindTask(0), SIGBREAKF_CTRL_C); break; }        /* no longer done by the console */
        if (c == 13 || c == 10) { ok = 1; break; }
        if (c == 8 || c == 127) { if (n) { n--; FPuts(out, (STRPTR)"\b \b"); } }
        else if (c >= 32 && n < 255) { b[n++] = (char)c; FPuts(out, (STRPTR)"*"); }
        Flush(out);
    }
    SetMode(Input(), 0);
    FPuts(out, (STRPTR)"\n");
    Flush(out);
    if (!ok) n = 0;
    b[n] = 0;
    return n;
}
static struct ui shell = { sh_text, sh_progress, sh_stopped, 0, 0, sh_replace, sh_segment, sh_names, sh_confirm, sh_secret };

static int usage(int rc)
{
    /* in pieces: dos.library formats at most a few hundred bytes at once */
    static const char *const t[] = {
TITLE "\n\n",
"ARCHIVE is the drawer with the segment files or any one of these files.\n\n",
"  " PROG " BACKUP source target [options]\n",
"  " PROG " RESTORE archive target [path ...] [options]\n",
"  " PROG " VERIFY archive\n",
"  " PROG " LIST archive\n",
"  " PROG " PLUGINS\n\nBACKUP:\n",
"  PACK STORE|FAST|BEST        LZ4 compression; FAST is the default on a 68000\n",
"  PACK ARCA [LEVEL 1-3]       much smaller than BEST and faster; 1 fast (default from 68020 on), 2 normal, 3 best\n",
"  PACK PP [LEVEL 0-4]         powerpacker.library (Amiga only)\n",
"  PACK NUKE [LEVEL 1-100]     any XPK module by its four letters (Amiga only)\n",
"  PLUGIN id [LEVEL n]         instead of PACK: a plugin, see " PROG " PLUGINS\n",
"  SEGSIZE n|nk|nm|dd|720|1440 size of the segments, default 100m\n",
"  BLOCKSIZE 16|32|64          KB, default 64\n",
"  EXCLUDE pattern ...         leave out, syntax as in .gitignore;\n"
"                              inside quotes write ** for *\n",
"  CONFIG file                 exclusion file instead of amiarca.cfg in the source\n",
"  EXCLUDECONFIG               do not save amiarca.cfg itself\n",
"  SHORTNAMES                  segments named ARCA0001.ACA\n",
"  SKIPPROTECTED               leave out read-protected files instead of lifting\n"
"                              the protection while they are read\n",
"  NOVERIFY                    do not read the archive back afterwards\n\nRESTORE:\n",
"  OVERWRITE | SKIP            existing files: replace or keep; default: ask\n",
"  KEEPDAMAGED                 keep readable parts of damaged files as NAME.damaged\n",
"  LONGNAMES SHORTEN|SKIP|STOP names too long for the target; default: ask\n\n",
"All: REPORT file, NOASK, QUIET, STATS\n",
"     PASSFILE file            password for a plugin: the first line; default: ask\n",
"Return codes: 0 ok, 5 warnings, 10 damaged or incomplete, 20 failed\n" };
    int i;
    for (i = 0; i < (int)(sizeof t / sizeof *t); i++) FPuts(out, (STRPTR)t[i]);
    return rc;
}

/* ---- arguments -------------------------------------------------------------------------- */
/* AmigaDOS paths are ISO-8859-1, archives from a PC hold UTF-8: select both */
static int selections(char **files, struct aa_extract_opt *x, const char ***list, long *size)
{
    int n = 0, i;
    const char **q;
    while (files[n]) n++;
    *size = (long)(2 * n * sizeof *q);
    if (!(q = AllocVec(*size + 2 * n, MEMF_ANY | MEMF_CLEAR))) return AA_E_MEMORY;
    x->select_alt = (char *)q + *size;
    *list = q;
    x->nselect = 0;
    for (i = 0; i < n; i++) {
        char *s = files[i], *d;
        long k = (long)strlen(s), high = 0, j;
        while (k > 1 && s[k - 1] == '/') s[--k] = 0;
        q[x->nselect++] = s;
        for (j = 0; j < k; j++) if (s[j] & 0x80) high++;
        if (!high) continue;
        if (!(d = AllocVec(k + high + 1, MEMF_ANY))) return AA_E_MEMORY;
        ((char *)x->select_alt)[x->nselect] = 1;
        q[x->nselect++] = d;
        for (; *s; s++) {
            unsigned char ch = (unsigned char)*s;
            if (ch < 0x80) *d++ = (char)ch;
            else { *d++ = (char)(0xC0 | ch >> 6); *d++ = (char)(0x80 | (ch & 63)); }
        }
        *d = 0;
    }
    x->select = q;
    return AA_OK;
}

#define COMMON ",REPORT/K,NOASK/S,QUIET/S,STATS/S,PASSFILE/K"
enum { B_FROM, B_TO, B_PACK, B_LEVEL, B_SEGSIZE, B_BLOCKSIZE, B_EXCLUDE, B_CONFIG, B_EXCLUDECONFIG,
       B_SHORTNAMES, B_NOVERIFY, B_SKIPPROTECTED, B_PLUGIN, B_COMMON };
enum { X_ARCHIVE, X_TO, X_FILES, X_OVERWRITE, X_SKIP, X_KEEPDAMAGED, X_LONGNAMES, X_COMMON };
enum { C_BACKUP, C_RESTORE, C_VERIFY, C_LIST, COMMANDS };
static const char *const command[COMMANDS] = { "BACKUP", "RESTORE", "VERIFY", "LIST" };
static const char *const template[COMMANDS] = {
    "FROM/A,TO/A,PACK/K,LEVEL/K/N,SEGSIZE/K,BLOCKSIZE/K/N,EXCLUDE/K/M,CONFIG/K,EXCLUDECONFIG/S,"
        "SHORTNAMES/S,NOVERIFY/S,SKIPPROTECTED/S,PLUGIN/K" COMMON,
    "ARCHIVE/A,TO/A,FILES/M,OVERWRITE/S,SKIP/S,KEEPDAMAGED/S,LONGNAMES/K" COMMON,
    "ARCHIVE/A" COMMON, "ARCHIVE/A" COMMON };
static const UBYTE common[COMMANDS] = { B_COMMON, X_COMMON, 1, 1 };

static int run(int cmd, LONG *a)
{
    const char *rep = (const char *)a[common[cmd]];
    int rc = RC_FAIL;
    if (a[common[cmd] + 1]) shell.asking = 0;
    if (a[common[cmd] + 2]) quiet = job_quiet = 1;
    job_passfile = (const char *)a[common[cmd] + 4];
    if (rep && !(report = Open((STRPTR)rep, MODE_NEWFILE))) return complain("cannot write the report");
    if (cmd == C_BACKUP) {
        struct aa_backup_opt o;
        char module[8];
        LONG bs = a[B_BLOCKSIZE] ? *(LONG *)a[B_BLOCKSIZE] : 64;
        memset(&o, 0, sizeof o);
        o.segsize = a[B_SEGSIZE] ? job_size((char *)a[B_SEGSIZE]) : 100UL * 1024 * 1024;
        o.blocksize = (ULONG)bs * 1024;
        o.no_config = a[B_EXCLUDECONFIG] != 0; o.name83 = a[B_SHORTNAMES] != 0; o.no_verify = a[B_NOVERIFY] != 0;
        afs->forceread = !a[B_SKIPPROTECTED];
        if (!o.segsize) return complain("invalid segment size");
        if (bs != 16 && bs != 32 && bs != 64) return complain("BLOCKSIZE must be 16, 32 or 64");
        if (a[B_PLUGIN] && a[B_PACK]) return complain("PACK and PLUGIN exclude each other");
        if (job_passfile && !a[B_PLUGIN]) return complain("PASSFILE needs PLUGIN, nothing else encrypts");
        if (a[B_PLUGIN] ? job_plugin(&o, (char *)a[B_PLUGIN], (LONG *)a[B_LEVEL]) :
            job_pack(&o, (char *)a[B_PACK], (LONG *)a[B_LEVEL], module)) return RC_FAIL;
        return job_backup((char *)a[B_FROM], (char *)a[B_TO], &o, (char **)a[B_EXCLUDE], (char *)a[B_CONFIG]);
    }
    if (cmd == C_LIST) return job_list((char *)a[X_ARCHIVE]);
    {
        struct aa_extract_opt x;
        const char **list = 0, *how = 0;
        long size = 0;
        int i = 0;
        memset(&x, 0, sizeof x);
        if (cmd == C_VERIFY) return job_extract((char *)a[X_ARCHIVE], 0, &x, 0);
        if (a[X_OVERWRITE] && a[X_SKIP]) return complain("OVERWRITE and SKIP exclude each other");
        x.overwrite = a[X_OVERWRITE] ? AA_OVER_REPLACE : a[X_SKIP] ? AA_OVER_SKIP : AA_OVER_ASK;
        x.keep_damaged = a[X_KEEPDAMAGED] != 0;
        how = (const char *)a[X_LONGNAMES];
        if (how && !job_same(how, "SHORTEN") && !job_same(how, "SKIP") && !job_same(how, "STOP"))
            return complain("LONGNAMES must be SHORTEN, SKIP or STOP");
        if (a[X_FILES] && *(char **)a[X_FILES]) {
            i = selections((char **)a[X_FILES], &x, &list, &size);
        }
        rc = i ? failed(i) : job_extract((char *)a[X_ARCHIVE], (char *)a[X_TO], &x, how);
        for (i = 0; i < x.nselect; i++) {       /* the UTF-8 versions are ours */
            char **f = (char **)a[X_FILES];
            while (*f && *f != list[i]) f++;
            if (!*f) FreeVec((APTR)list[i]);
        }
        if (list) FreeVec((APTR)list);
    }
    return rc;
}

int main(int argc, char **argv)
{
    struct Task *me = FindTask(0);
    struct RDArgs *rd = 0, *ra = 0;
    LONG args[24];
    const char *line = (const char *)GetArgStr();
    char word[12], *buf = 0;
    UBYTE *low = (UBYTE *)me->tc_SPLower + 64;
    APTR window = ((struct Process *)me)->pr_WindowPtr;
    long n;
    int cmd, i, rc = RC_FAIL, stats = 0;
    (void)argv;
    if (!argc) return RC_FAIL;          /* started from the Workbench: no Shell to talk to */
    out = Output();
    tty = IsInteractive(out);
    shell.asking = tty && IsInteractive(Input());
    while (*line == ' ' || *line == '\t') line++;
    for (i = 0; line[i] > ' ' && i < 11; i++) word[i] = line[i];
    word[i] = 0;
    if (!i) return usage(RC_OK);
    if (!strcmp(word, "?") || job_same(word, "HELP")) return usage(RC_OK);
    if (job_same(word, "VERSION")) { FPrintf(out, "%s\n", version_tag + 6); return RC_OK; }
    if (job_same(word, "KEYMAP")) {
        char f[256];
        line += i;
        while (*line == ' ' || *line == '\t' || *line == '"') line++;
        for (n = 0; n < 255 && line[n] && line[n] != '\n' && line[n] != '"'; n++) f[n] = line[n];
        while (n && f[n - 1] == ' ') n--;
        f[n] = 0;
        return keymap(f);
    }
    if (job_same(word, "SAMEDRIVE")) return same_drive();
    if (job_same(word, "PLUGINS")) {
        if (!job_begin(&shell)) return RC_FAIL;
        job_plugins();
        job_end();
        return RC_OK;
    }
    for (cmd = 0; cmd < COMMANDS && !job_same(word, command[cmd]); cmd++) ;
    if (cmd == COMMANDS) return usage(RC_FAIL);
    /* everything below this function: how deep does the stack get? */
    for (n = (UBYTE *)&n - low - 512; n > 0; n--) low[n - 1] = 0x5C;

    memset(args, 0, sizeof args);
    line += i;
    n = (long)strlen(line) + 2;
    if ((buf = AllocVec(n, MEMF_ANY)) != 0 && (rd = AllocDosObject(DOS_RDARGS, 0)) != 0) {
        strcpy(buf, line);
        if (!strchr(buf, '\n')) strcat(buf, "\n");
        rd->RDA_Source.CS_Buffer = (STRPTR)buf;
        rd->RDA_Source.CS_Length = (LONG)strlen(buf);
        rd->RDA_Flags = RDAF_NOPROMPT;
        ra = ReadArgs((STRPTR)template[cmd], args, rd);
        /* The command line still waits in the buffer of Input(), where it would answer
         * the first question */
        if (shell.asking) Flush(Input());
        if (!ra) {
            PrintFault(IoErr(), (STRPTR)PROG);
            FPrintf(out, "%s %s\n", command[cmd], template[cmd]);
        }
    }
    if (ra) {
        stats = args[common[cmd] + 3] != 0;
        if (job_begin(&shell)) {
            if (args[common[cmd] + 1]) ((struct Process *)me)->pr_WindowPtr = (APTR)-1;    /* no requesters */
            if (!args[common[cmd] + 2]) FPuts(out, (STRPTR)TITLE "\n");
            rc = run(cmd, args);
            ((struct Process *)me)->pr_WindowPtr = window;
            clear_progress();
            job_end();
        } else rc = PrintFault(ERROR_NO_FREE_STORE, (STRPTR)PROG) ? RC_FAIL : RC_FAIL;
        FreeArgs(ra);
        if (report && (!Close(report) || badreport)) { FPuts(out, (STRPTR)"The report is incomplete.\n"); rc = RC_FAIL; }
    }
    if (rd) FreeDosObject(DOS_RDARGS, rd);
    if (buf) FreeVec(buf);
    if (stats) {
        for (n = 0; low[n] == 0x5C; n++) ;
        FPrintf(out, "memory: at most %lu bytes", job_memory(0));
        FPrintf(out, ", still in use %lu", job_memory(1));
        FPrintf(out, "; stack: %lu of %lu bytes\n", (ULONG)((UBYTE *)me->tc_SPUpper - low - n), (ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower);
    }
    return rc;
}
