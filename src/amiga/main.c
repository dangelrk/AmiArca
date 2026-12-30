/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * main.c -- AmiArca for the Shell: BACKUP, RESTORE, VERIFY, LIST.
 * No stdio, only dos.library.
 */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/rdargs.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "amifs.h"
#include "version.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

/* The vbcc startup code switches to a stack of this size before main() */
unsigned long __stack = 16384;

const char version_tag[] = "$VER: " AA_NAME " " AA_VERSION " (" AA_DATE ")";

enum { RC_OK = 0, RC_WARN = 5, RC_ERROR = 10, RC_FAIL = 20 };
#define NT 512

static struct aa_fs fs;
static struct amifs *afs;
static BPTR out, report;
static int quiet, asking, tty, progress_on, silent, stopped;
static int over_all = -1, lossy;        /* lossy: target stores less than AmigaDOS */
static LONG shown;
static ULONG memused, mempeak, renames;
static char *path1, *path2;             /* AA_FULLPATH each */
static char text[AA_FULLPATH + 8];      /* for name_text() */

/* ---- output --------------------------------------------------------------------- */
#define say1 clear_progress(), FPrintf

static void clear_progress(void)
{
    if (progress_on) { FPuts(out, (STRPTR)"\r\x9bK"); progress_on = 0; }
}

static int differs(const char *a, const char *b) { return !aa_path_equal(a, b, AF_ENC_AMIGA); }

static int is_utf8(const char *s)
{
    int high = 0;
    while (*s) {
        unsigned char ch = (unsigned char)*s++;
        int more = ch < 0x80 ? 0 : ch >= 0xC2 && ch < 0xE0 ? 1 : ch >= 0xE0 && ch < 0xF0 ? 2 : ch >= 0xF0 && ch < 0xF5 ? 3 : -1;
        if (more < 0) return 0;
        if (more) high = 1;
        while (more--) if (((unsigned char)*s++ & 0xC0) != 0x80) return 0;
    }
    return high;
}

/* Names come from strangers: no control characters may reach the console. */
static const char *name_text(const char *s)
{
    int u = is_utf8(s), o = 0;
    while (*s && o < (int)sizeof text - 1) {
        unsigned ch = (unsigned char)*s++;
        if (u && ch >= 0x80) {
            int more = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : 1;
            ch &= 0x3F >> more;
            while (more--) ch = ch << 6 | ((unsigned char)*s++ & 63);
        }
        text[o++] = (char)(ch < 32 || (ch >= 127 && ch < 160) || ch > 255 ? '?' : ch);
    }
    text[o] = 0;
    return text;
}

static void both(const char *fmt, ULONG a, ULONG b)
{
    ULONG v[2];
    v[0] = a; v[1] = b;
    clear_progress();
    VFPrintf(out, (STRPTR)fmt, (APTR)v);
    if (report) VFPrintf(report, (STRPTR)fmt, (APTR)v);
}

static char *big(char *b, aa_u64 v)     /* b: 24 bytes */
{
    char *p = b + 23;
    *p = 0;
    do { *--p = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
    return p;
}

static void note(void *c, int code, const char *path, aa_u32 num)
{
    const char *t = 0;
    (void)c;
    if (silent) return;
    switch (code) {
    case AA_N_UNREADABLE:     t = "not readable"; break;
    case AA_N_READERR:        t = "read error, saved incomplete"; break;
    case AA_N_CHANGED:        t = "changed while being read"; break;
    case AA_N_BADNAME:        t = "name not allowed, skipped"; break;
    case AA_N_SKIPPED_LINK:   t = "link to a folder, skipped"; break;
    case AA_N_SKIPPED_TARGET: t = "target folder, skipped"; break;
    case AA_N_SKIPPED_OTHER:  t = "neither file nor folder, skipped"; break;
    case AA_N_FOREIGN:        return;
    case AA_N_DAMAGED:        t = "DAMAGED, not restored"; break;
    case AA_N_KEPT:           t = "DAMAGED, readable parts kept as"; break;
    case AA_N_LOST:           t = "MISSING"; break;
    case AA_N_INCOMPLETE_SRC: t = "was not readable during backup"; break;
    case AA_N_EXISTS:         t = "exists, skipped"; break;
    case AA_N_LEFTOVER:       t = "old version could not be deleted"; break;
    case AA_N_CREATE:         t = "could not be created"; break;
    case AA_N_META:           t = "comment, owner, date or protection not completely restored"; break;
    case AA_N_LINK_SKIPPED:   t = "soft link not created"; break;
    case AA_N_REJECTED:       t = "invalid entry rejected"; break;
    case AA_N_SEGMENT_CRC:    both("segment %lu is damaged", num, 0); break;
    case AA_N_SEGMENT_READ:   both("segment %lu: read error", num, 0); break;
    case AA_N_SEGMENT_HEAD:   both("segment %lu: header damaged, contents still used", num, 0); break;
    case AA_N_SEGMENT_DUPLICATE: both("segment %lu exists twice, ignored", num, 0); break;
    case AA_N_SEGMENT_MISSING: both("segment %lu is missing\n", num, 0); return;
    case AA_N_BLOCK:
        if (num == AF_NONE) both("damaged block\n", 0, 0); else both("block %lu is damaged\n", num, 0);
        return;
    case AA_N_METHOD:
        both(num == AF_XPK ? "this archive needs xpkmaster.library\n" : num == AF_POWERPACKER ?
             "this archive needs powerpacker.library\n" : "compression method %lu is not available in this program\n", num, 0);
        return;
    case AA_N_NOCATALOG:      both("catalog missing: the list of missing files may be incomplete\n", 0, 0); return;
    case AA_N_NOEND:          both("end of the archive is missing\n", 0, 0); return;
    default: return;
    }
    if (t) both("%s", (ULONG)t, 0);
    if (path) both(": %s\n", (ULONG)name_text(path), 0); else both("\n", 0, 0);
}

static void renamed(const char *from, const char *to)
{
    renames++;
    both("name changed for this file system: %s\n", (ULONG)name_text(from), 0);
    both("    -> %s\n", (ULONG)name_text(to), 0);
}
static void unrestored(const char *path)
{
    both("WARNING: read protection could not be put back: %s\n", (ULONG)name_text(path), 0);
}

static int poll(void *c, const struct aa_progress *p)
{
    struct DateStamp d;
    (void)c;
    if (CheckSignal(SIGBREAKF_CTRL_C)) stopped = 1;
    if (stopped) return 1;
    if (quiet || !tty) return 0;
    DateStamp(&d);
    if (d.ds_Tick / 50 == shown) return 0;
    shown = d.ds_Tick / 50;
    FPrintf(out, "\r\x9bK%lu entries, %lu KB, segment %lu", p->entries, (ULONG)(p->bytes >> 10), p->segment);
    Flush(out);
    progress_on = 1;
    return 0;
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

static int ask(void *c, int what, const char *path, aa_u32 num, char *buf, long cap)
{
    char b[256];
    (void)c;
    if (silent) return AA_NO;
    if (what == AA_ASK_OVERWRITE) {
        if (over_all >= 0) return over_all;
        if (!asking) return AA_NO;
        for (;;) {
            say1(out, "%s exists. Replace? [y]es, [n]o, [a]ll, [s]kip all: ", name_text(path));
            if (!read_line(b, sizeof b)) return over_all = AA_NO;
            switch (*b | 32) {
            case 'y': return AA_YES;
            case 'n': return AA_NO;
            case 'a': return over_all = AA_YES;
            case 's': return over_all = AA_NO;
            }
        }
    }
    if (!asking) return AA_NO;
    say1(out, "Segment %lu is missing. Folder where it is (Return = continue without it): ", num);
    amifs_leave(afs);                   /* the disk may be changed now */
    if (!read_line(b, sizeof b) || !*b) return AA_NO;
    return amifs_absolute(afs, b, buf, cap) ? AA_NO : AA_YES;
}

/* ---- environment ------------------------------------------------------------------- */
static void *mem(void *c, long n)
{
    void *p = AllocMem(n, MEMF_ANY);
    (void)c;
    if (p && (memused += (ULONG)n) > mempeak) mempeak = memused;
    return p;
}
static void unmem(void *c, void *p, long n) { (void)c; if (p) { FreeMem(p, n); memused -= (ULONG)n; } }

static void now(void *c, struct aa_date *d)
{
    struct DateStamp t;
    (void)c;
    DateStamp(&t);
    d->days = (ULONG)t.ds_Days; d->mins = (ULONG)t.ds_Minute; d->ticks = (ULONG)t.ds_Tick;
}

/* An A500 without a clock always starts at the same date, so the date alone
 * is not enough. */
static aa_u64 random_id(void *c)
{
    static ULONG count;
    struct { struct DateStamp d; ULONG v[8]; } s;
    struct MsgPort *mp = CreateMsgPort();
    struct timerequest *tr = (struct timerequest *)CreateIORequest(mp, sizeof *tr);
    ULONG a, b;
    (void)c;
    memset(&s, 0, sizeof s);
    DateStamp(&s.d);
    if (tr && !OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)tr, 0)) {
        tr->tr_node.io_Command = TR_GETSYSTIME;
        DoIO((struct IORequest *)tr);
        s.v[0] = tr->tr_time.tv_secs; s.v[1] = tr->tr_time.tv_micro;
        CloseDevice((struct IORequest *)tr);
    }
    DeleteIORequest((struct IORequest *)tr);
    DeleteMsgPort(mp);
    s.v[2] = SysBase->IdleCount; s.v[3] = SysBase->DispCount;
    s.v[4] = AvailMem(MEMF_ANY); s.v[5] = (ULONG)FindTask(0); s.v[6] = ++count;
    a = aa_crc32(0, &s, sizeof s);
    s.v[7] = a * 0x9E3779B1UL + s.v[1];
    b = aa_crc32(a ^ s.v[7], &s, sizeof s);
    return (aa_u64)a << 32 | b;
}
static struct aa_env env = { 0, mem, unmem, poll, note, ask, now, random_id };

static const char *errtext(int e)
{
    switch (e) {
    case AA_E_MEMORY: return "not enough memory";
    case AA_E_READ: return "read error";
    case AA_E_WRITE: return "write error";
    case AA_E_FULL: return "target is full";
    case AA_E_ABORT: return "aborted";
    case AA_E_NOTFOUND: return "file or folder not found";
    case AA_E_EXISTS: return "the target folder already holds an archive or leftovers of one";
    case AA_E_VERSION: return "archive needs a newer version of this program";
    case AA_E_NOARCHIVE: return "no AmiArca archive found";
    case AA_E_AMBIGUOUS: return "several archives in this folder; name one of the segment files instead";
    case AA_E_PARAM: return "invalid settings (is the target the source folder itself?)";
    case AA_E_PATH: return "path too long or not allowed";
    case AA_E_LIMIT: return "too many entries or segments; choose a larger segment size";
    case AA_E_UNSUPPORTED: return "not possible here, or the archive uses unknown features";
    }
    return "unknown error";
}
static int failed(int e) { both(AA_NAME ": %s\n", (ULONG)errtext(e), 0); return RC_FAIL; }
static int complain(const char *t) { both(AA_NAME ": %s\n", (ULONG)t, 0); return RC_FAIL; }

/* ---- commands --------------------------------------------------------------------------- */
static int usage(int rc)
{
    /* in pieces: dos.library formats at most a few hundred bytes at once */
    static const char *const t[] = {
AA_NAME " " AA_VERSION " (" AA_DATE ")\n\n",
"ARCHIVE is the drawer with the segment files or any one of these files.\n\n",
"  " AA_NAME " BACKUP source target [options]\n",
"  " AA_NAME " RESTORE archive target [path ...] [options]\n",
"  " AA_NAME " VERIFY archive\n",
"  " AA_NAME " LIST archive\n\nBACKUP:\n",
"  PACK STORE|FAST|THOROUGH    LZ4 compression, default FAST\n",
"  PACK PP [LEVEL 0-4]         powerpacker.library (Amiga only)\n",
"  PACK NUKE [LEVEL 1-100]     any XPK module by its four letters (Amiga only)\n",
"  SEGSIZE n|nk|nm|dd|720|1440 size of the segments, default 100m\n",
"  BLOCKSIZE 16|32|64          KB, default 64\n",
"  EXCLUDE pattern ...         leave out, syntax as in .gitignore\n",
"  CONFIG file                 exclusion file instead of amiarca.cfg in the source\n",
"  INCLUDECONFIG               also save amiarca.cfg\n",
"  SHORTNAMES                  segments named ARCA0001.ACA\n",
"  FORCEREAD                   lift read protection while reading a file\n",
"  NOVERIFY                    do not read the archive back afterwards\n\nRESTORE:\n",
"  OVERWRITE | SKIP            existing files: replace or keep; default: ask\n",
"  KEEPDAMAGED                 keep readable parts of damaged files as NAME.damaged\n",
"  LONGNAMES SHORTEN|SKIP|STOP names too long for the target; default: ask\n\n",
"All: REPORT file, NOASK, QUIET, STATS\n",
"Return codes: 0 ok, 5 warnings, 10 damaged or incomplete, 20 failed\n" };
    int i;
    for (i = 0; i < (int)(sizeof t / sizeof *t); i++) FPuts(out, (STRPTR)t[i]);
    return rc;
}

static void header(const struct aa_result *r)
{
    char t[40];
    aa_compression_text(t, r->methods, r->detail);
    FPrintf(out, "Archive %08lx%08lx, ", (ULONG)(r->id >> 32), (ULONG)r->id);
    FPrintf(out, "%lu segment%s, compression: %s\n", r->segments, r->segments == 1 ? "" : "s", t);
}

static int locate(const char *arg, char *dir, aa_u64 *id)
{
    void *h;
    int e;
    *id = 0;
    if ((e = amifs_absolute(afs, arg, dir, AA_FULLPATH)) != AA_OK) return e;
    if (!fs.dir_open(fs.ctx, dir, &h)) { fs.dir_close(fs.ctx, h); return AA_OK; }
    e = aa_identify(&fs, dir, id);
    if (!e) {
        char *s = dir + strlen(dir);
        while (s[-1] != ':' && s[-1] != '/') s--;
        if (s[-1] == '/') s--;
        *s = 0;
    }
    return e;
}

static void show(void *c, const struct aa_listed *e)
{
    static const char bit[] = "hsparwed";
    char p[9], b[24], date[LEN_DATSTRING], clock[LEN_DATSTRING];
    const char *size;
    struct DateTime t;
    int i;
    (void)c;
    for (i = 0; i < 8; i++) p[i] = ((e->info.prot >> (7 - i)) & 1) == (i < 4) ? bit[i] : '-';
    p[8] = 0;
    memset(&t, 0, sizeof t);
    t.dat_Stamp.ds_Days = (LONG)e->info.date.days; t.dat_Stamp.ds_Minute = (LONG)e->info.date.mins;
    t.dat_Stamp.ds_Tick = (LONG)e->info.date.ticks;
    t.dat_Format = FORMAT_DOS; t.dat_StrDate = (STRPTR)date; t.dat_StrTime = (STRPTR)clock;
    if (e->info.date.days > 36000 || !DateToStr(&t)) { strcpy(date, "<invalid>"); clock[0] = 0; }
    size = e->info.kind == AF_KIND_FILE ? big(b, e->info.size) : e->info.kind == AF_KIND_DIR ? "Dir" : "Link";
    FPrintf(out, "%10s %s %-9s %s  ", size, p, date, clock);
    FPuts(out, (STRPTR)name_text(e->path));
    FPuts(out, (STRPTR)(!e->status ? "\n" : e->status == AF_ST_CHANGED ? "  [changed during backup]\n" : "  [incomplete]\n"));
}

static int cmd_list(const char *arg)
{
    aa_u64 id;
    struct aa_result r;
    char b[24];
    int e = locate(arg, path1, &id);
    if (!e) e = aa_list(&fs, &env, path1, id, show, 0, &r);
    if (stopped) e = AA_E_ABORT;
    if (e) return failed(e);
    clear_progress();
    FPrintf(out, "%lu files, %lu drawers, %lu links, ", r.files, r.dirs, r.links);
    FPrintf(out, "%s bytes\n", big(b, r.bytes));
    header(&r);
    if (r.fstype) { char t[40]; aa_fstype_text(t, r.fstype); FPrintf(out, "Saved from: %s\n", t); }
    return r.has_end && !r.defects ? RC_OK : RC_ERROR;
}

/* ---- restore ------------------------------------------------------------------------------ */
struct namecheck { const struct aa_extract_opt *o; int limit, longest; ULONG count; int print; };

static void check_names(void *v, const struct aa_listed *e)
{
    struct namecheck *n = v;
    const char *s = e->path;
    int i, k = 0, ch, over = 0;
    for (i = 0; i < n->o->nselect; i++) if (aa_path_under(e->path, n->o->select[i], e->info.enc)) break;
    if (n->o->nselect && i == n->o->nselect) return;
    while (*s) {
        for (i = 0; s[i] && s[i] != '/'; i++) ;
        k = amifs_name(s, i, e->info.enc, 0, afs->comp, &ch);
        if (k > n->longest) n->longest = k;
        over = k > n->limit;            /* in the end: only the last part, else counted before */
        s += i;
        if (*s) s++;
    }
    if (n->limit && over && ++n->count <= 20 && n->print) both("  %s\n", (ULONG)name_text(e->path), 0);
}

/* Before anything is written: does the target store all names completely?
 * AA_OK = go on */
static int names_fit(struct aa_extract_opt *o, const char *how, int *rc)
{
    struct namecheck n;
    struct aa_result r;
    char b[16];
    int e, k;
    memset(&n, 0, sizeof n);
    n.o = o;
    silent = 1;                         /* damage is reported by the restore itself */
    e = aa_list(&fs, &env, o->src, o->id, check_names, &n, &r);
    silent = 0;
    if (e == AA_E_MEMORY || e == AA_E_ABORT || stopped) { *rc = failed(stopped ? AA_E_ABORT : e); return 1; }
    if (e || !n.longest) return AA_OK;  /* the restore will say what is wrong */
    if (r.fstype) {
        aa_u32 there = fs.fstype(fs.ctx, o->dst);
        if (there && there != r.fstype) {
            char t[40];
            aa_fstype_text(t, r.fstype);
            both("Note: this archive was saved from %s, ", (ULONG)t, 0);
            aa_fstype_text(t, there);
            both("the target is %s.\n", (ULONG)t, 0);
        }
    }
    k = amifs_missing(afs, o->dst);
    if (k) {
        both("WARNING: the target does not store:", 0, 0);
        if (k & AMI_NO_PROT) both(" protection bits (script, executable ...)", 0, 0);
        if (k & AMI_NO_COMMENT) both(k & AMI_NO_PROT ? ", comments" : " comments", 0, 0);
        if (k & AMI_NO_DATE) both(k & ~AMI_NO_DATE ? ", exact dates" : " exact dates", 0, 0);
        both("\n", 0, 0);
        lossy = 1;
    }
    n.limit = amifs_measure(afs, o->dst, n.longest);
    if (!n.limit || n.limit >= n.longest) return AA_OK;
    both("The target only stores names of up to %lu characters. Longer ones:\n", (ULONG)n.limit, 0);
    n.print = 1;
    silent = 1;
    aa_list(&fs, &env, o->src, o->id, check_names, &n, &r);
    silent = 0;
    if (n.count > 20) both("  ... and %lu more\n", n.count - 20, 0);
    if (!how) {
        if (!asking) { *rc = complain("nothing was restored; choose LONGNAMES SHORTEN or LONGNAMES SKIP"); return 1; }
        for (;;) {
            say1(out, "[s]horten them (a list follows), [l]eave them out, [c]ancel: ");
            if (!read_line(b, sizeof b)) *b = 'c';
            how = (*b | 32) == 's' ? "SHORTEN" : (*b | 32) == 'l' ? "SKIP" : (*b | 32) == 'c' ? "STOP" : 0;
            if (how) break;
        }
    }
    if (!differs(how, "STOP")) { *rc = complain("nothing was restored"); return 1; }
    if (!differs(how, "SHORTEN")) {
        if (n.limit < 24) { *rc = complain("names that short cannot be made unique; use another target or LONGNAMES SKIP"); return 1; }
        afs->limit = n.limit;
    }
    return AA_OK;
}

static int cmd_extract(const char *arg, const char *to, struct aa_extract_opt *o, const char *how)
{
    struct aa_result r;
    char b[24];
    int rc, e = locate(arg, path1, &o->id);
    o->src = path1;
    if (e) return failed(e);
    if (to) {
        if ((e = amifs_absolute(afs, to, path2, AA_FULLPATH)) != AA_OK) return failed(e);
        o->dst = path2;
        if (fs.same(fs.ctx, path2, "SYS:")) {
            both("WARNING: the target is the running system. Files in use cannot be replaced;\n"
                 "starting from another disk is safer.\n", 0, 0);
            if (asking) {
                say1(out, "Continue? [y]es, [n]o: ");
                if (!read_line(b, sizeof b) || (*b | 32) != 'y') return complain("nothing was restored");
            }
        }
        if ((e = amifs_mkdirs(&fs, path2)) != AA_OK) return failed(e);
        if (names_fit(o, how, &rc)) return rc;
    }
    if ((e = aa_extract(&fs, &env, o, &r)) != AA_OK) return failed(e);
    clear_progress();
    header(&r);
    FPrintf(out, "%lu files, %lu drawers, %lu links, ", r.files, r.dirs, r.links);
    FPrintf(out, "%s bytes %s\n", big(b, r.bytes), to ? "restored" : "intact");
    if (r.skipped) FPrintf(out, "%lu skipped\n", r.skipped);
    if (renames) FPrintf(out, "%lu restored under a changed name\n", renames);
    if (r.failed) FPrintf(out, "%lu could not be created\n", r.failed);
    if (r.damaged) FPrintf(out, "%lu DAMAGED\n", r.damaged);
    if (r.lost) FPrintf(out, "%lu MISSING\n", r.lost);
    if (o->nselect && !r.files && !r.dirs && !r.links && !r.skipped && !r.failed && !r.damaged && !r.lost) {
        complain("no entry matches the given paths");
        return RC_ERROR;
    }
    if (!AA_CLEAN(&r)) {
        FPuts(out, (STRPTR)"The archive is damaged or incomplete, or something could not be written.\n");
        return RC_ERROR;
    }
    if (!to) FPuts(out, (STRPTR)"Archive is intact.\n");
    return r.warnings || r.skipped || renames || lossy ? RC_WARN : RC_OK;
}

/* ---- backup ------------------------------------------------------------------------------------ */
static ULONG parse_size(const char *s)
{
    aa_u64 v = 0;
    if (!differs(s, "dd")) return 840000;
    if (!strcmp(s, "720")) return 720000;
    if (!strcmp(s, "1440")) return 1440000;
    if (*s < '0' || *s > '9') return 0;
    while (*s >= '0' && *s <= '9' && v < 0x80000000u) v = v * 10 + (ULONG)(*s++ - '0');
    if ((*s | 32) == 'k') { v <<= 10; s++; }
    else if ((*s | 32) == 'm') { v <<= 20; s++; }
    return *s || v < (ULONG)AF_SEGMIN || v > (ULONG)AF_SEGMAX ? 0 : (ULONG)v;
}

static int choose_pack(struct aa_backup_opt *o, const char *pack, const LONG *level, char *module)
{
    int i;
    o->codec = AF_LZ4;
    if (pack && differs(pack, "FAST")) {
        if (!differs(pack, "THOROUGH")) o->level = 1;
        else if (!differs(pack, "STORE")) o->codec = AF_STORE;
        else if (!differs(pack, "PP") || !differs(pack, "POWERPACKER")) {
            o->codec = AF_POWERPACKER;
            o->level = level ? (int)*level : 2;
            if (o->level < 0 || o->level > 4) return complain("PP has the levels 0 to 4");
            amicodec_load(AF_POWERPACKER);
            if (!aa_codec_find(AF_POWERPACKER)) return complain("cannot open powerpacker.library V35");
        } else if (strlen(pack) == 4) {
            for (i = 0; i < 4; i++) module[i] = (char)aa_fold((unsigned char)pack[i], AF_ENC_AMIGA);
            module[4] = 0;
            o->codec = AF_XPK; o->codec_param = module;
            o->level = level ? (int)*level : 0;
            if (o->level < 0 || o->level > 100) return complain("XPK has the levels 1 to 100");
            if (!amicodec_check_xpk(module)) return complain("this XPK module or xpkmaster.library is not available");
        } else return complain("unknown value for PACK");
        if (o->codec >= AF_XPK)
            both("Note: this archive can only be unpacked on an Amiga with %s.\n",
                 (ULONG)(o->codec == AF_XPK ? "xpkmaster.library and this module" : "powerpacker.library"), 0);
    }
    if (level && o->codec < AF_XPK) return complain("LEVEL is only for PP and XPK modules");
    return RC_OK;
}

static int cmd_backup(const char *from, const char *to, struct aa_backup_opt *o, char **exclude, const char *config)
{
    static struct aa_ignore rules;
    struct aa_result r;
    char b[24];
    void *h;
    int e = amifs_absolute(afs, from, path1, AA_FULLPATH);
    if (!e) e = amifs_absolute(afs, to, path2, AA_FULLPATH);
    if (!e && (e = fs.dir_open(fs.ctx, path1, &h)) == AA_OK) fs.dir_close(fs.ctx, h);
    if (e) return failed(e);
    o->src = path1; o->dst = path2;
    aa_ignore_init(&rules);
    {
        char *p = mem(0, AA_FULLPATH);
        if (!p) return failed(AA_E_MEMORY);
        e = config ? amifs_absolute(afs, config, p, AA_FULLPATH) : fs.join(fs.ctx, p, AA_FULLPATH, path1, "amiarca.cfg", AF_ENC_AMIGA);
        if (!e) {
            e = aa_ignore_load(&rules, &env, &fs, p);
            if (!e) { if (!quiet) both("Exclusion rules from %s\n", (ULONG)name_text(p), 0); }
            else if (e == AA_E_NOTFOUND && !config) e = AA_OK;
        }
        unmem(0, p, AA_FULLPATH);
    }
    while (!e && exclude && *exclude) { e = aa_ignore_line(&rules, &env, *exclude, (long)strlen(*exclude)); exclude++; }
    if (!e) e = amifs_mkdirs(&fs, path2);
    if (!e) {
        o->ignore = &rules;
        afs->source = path1;
        e = aa_backup(&fs, &env, o, &r);
        if (e && r.has_end) complain("the archive was written but could not be verified");
    }
    aa_ignore_free(&rules, &env);
    if (e) return failed(e);
    clear_progress();
    header(&r);
    FPrintf(out, "%lu files, %lu drawers, %lu links, ", r.files, r.dirs, r.links);
    FPrintf(out, "%s bytes, ", big(b, r.bytes));
    FPrintf(out, "packed %s\n", big(b, r.packed));
    FPuts(out, (STRPTR)(r.verified ? "Archive verified.\n" : "Archive not verified.\n"));
    if (afs->longnames) FPrintf(out, "%lu names are longer than 30 characters and do not fit every file system.\n", afs->longnames);
    if (r.warnings) both("%lu entries not or not completely saved\n", r.warnings, 0);
    return r.warnings ? RC_WARN : RC_OK;
}

/* ---- arguments ------------------------------------------------------------------------------------- */
/* AmigaDOS paths are ISO-8859-1, archives from a PC hold UTF-8: select both */
static int selections(char **files, struct aa_extract_opt *x, const char ***list, long *size)
{
    int n = 0, i;
    const char **q;
    while (files[n]) n++;
    *size = (long)(2 * n * sizeof *q);
    if (!(q = mem(0, *size))) return AA_E_MEMORY;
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

#define COMMON ",REPORT/K,NOASK/S,QUIET/S,STATS/S"
enum { B_FROM, B_TO, B_PACK, B_LEVEL, B_SEGSIZE, B_BLOCKSIZE, B_EXCLUDE, B_CONFIG, B_INCLUDECONFIG,
       B_SHORTNAMES, B_NOVERIFY, B_FORCEREAD, B_COMMON };
enum { X_ARCHIVE, X_TO, X_FILES, X_OVERWRITE, X_SKIP, X_KEEPDAMAGED, X_LONGNAMES, X_COMMON };
enum { C_BACKUP, C_RESTORE, C_VERIFY, C_LIST, COMMANDS };
static const char *const command[COMMANDS] = { "BACKUP", "RESTORE", "VERIFY", "LIST" };
static const char *const template[COMMANDS] = {
    "FROM/A,TO/A,PACK/K,LEVEL/K/N,SEGSIZE/K,BLOCKSIZE/K/N,EXCLUDE/K/M,CONFIG/K,INCLUDECONFIG/S,"
        "SHORTNAMES/S,NOVERIFY/S,FORCEREAD/S" COMMON,
    "ARCHIVE/A,TO/A,FILES/M,OVERWRITE/S,SKIP/S,KEEPDAMAGED/S,LONGNAMES/K" COMMON,
    "ARCHIVE/A" COMMON, "ARCHIVE/A" COMMON };
static const UBYTE common[COMMANDS] = { B_COMMON, X_COMMON, 1, 1 };

static int run(int cmd, LONG *a)
{
    const char *rep = (const char *)a[common[cmd]];
    int rc = RC_FAIL;
    if (a[common[cmd] + 1]) asking = 0;
    if (a[common[cmd] + 2]) quiet = 1;
    if (rep && !(report = Open((STRPTR)rep, MODE_NEWFILE))) return complain("cannot write the report");
    if (cmd == C_BACKUP) {
        struct aa_backup_opt o;
        char module[8];
        LONG bs = a[B_BLOCKSIZE] ? *(LONG *)a[B_BLOCKSIZE] : 64;
        memset(&o, 0, sizeof o);
        o.segsize = a[B_SEGSIZE] ? parse_size((char *)a[B_SEGSIZE]) : 100UL * 1024 * 1024;
        o.blocksize = (ULONG)bs * 1024;
        o.save_config = a[B_INCLUDECONFIG] != 0; o.name83 = a[B_SHORTNAMES] != 0; o.no_verify = a[B_NOVERIFY] != 0;
        afs->forceread = a[B_FORCEREAD] != 0;
        if (!o.segsize) return complain("invalid segment size");
        if (bs != 16 && bs != 32 && bs != 64) return complain("BLOCKSIZE must be 16, 32 or 64");
        if (choose_pack(&o, (char *)a[B_PACK], (LONG *)a[B_LEVEL], module)) return RC_FAIL;
        return cmd_backup((char *)a[B_FROM], (char *)a[B_TO], &o, (char **)a[B_EXCLUDE], (char *)a[B_CONFIG]);
    }
    if (cmd == C_LIST) return cmd_list((char *)a[X_ARCHIVE]);
    {
        struct aa_extract_opt x;
        const char **list = 0, *how = 0;
        long size = 0;
        int i;
        memset(&x, 0, sizeof x);
        if (cmd == C_VERIFY) return cmd_extract((char *)a[X_ARCHIVE], 0, &x, 0);
        if (a[X_OVERWRITE] && a[X_SKIP]) return complain("OVERWRITE and SKIP exclude each other");
        x.overwrite = a[X_OVERWRITE] ? AA_OVER_REPLACE : a[X_SKIP] ? AA_OVER_SKIP : AA_OVER_ASK;
        x.keep_damaged = a[X_KEEPDAMAGED] != 0;
        how = (const char *)a[X_LONGNAMES];
        if (how && differs(how, "SHORTEN") && differs(how, "SKIP") && differs(how, "STOP"))
            return complain("LONGNAMES must be SHORTEN, SKIP or STOP");
        if (a[X_FILES] && *(char **)a[X_FILES]) {
            i = selections((char **)a[X_FILES], &x, &list, &size);
            if (i) return failed(i);
        }
        rc = cmd_extract((char *)a[X_ARCHIVE], (char *)a[X_TO], &x, how);
        for (i = 0; i < x.nselect; i++) {       /* the UTF-8 versions are ours */
            char **f = (char **)a[X_FILES];
            while (*f && *f != list[i]) f++;
            if (!*f) FreeVec((APTR)list[i]);
        }
        if (list) unmem(0, list, size);
    }
    return rc;
}

int main(int argc, char **argv)
{
    struct Task *me = FindTask(0);
    struct RDArgs *rd = 0, *ra = 0;
    LONG args[20];
    const char *line = (const char *)GetArgStr();
    char word[12], *buf = 0;
    UBYTE *low = (UBYTE *)me->tc_SPLower + 64;
    APTR window = ((struct Process *)me)->pr_WindowPtr;
    long n;
    int cmd, i, rc = RC_FAIL, stats = 0;
    (void)argv;
    if (!argc) return RC_FAIL;          /* started from Workbench: the GUI is phase 5 */
    out = Output();
    tty = IsInteractive(out);
    asking = tty && IsInteractive(Input());
    while (*line == ' ' || *line == '\t') line++;
    for (i = 0; line[i] > ' ' && i < 11; i++) word[i] = line[i];
    word[i] = 0;
    if (!i || !strcmp(word, "?") || !differs(word, "HELP")) return usage(RC_OK);
    if (!differs(word, "VERSION")) { FPrintf(out, "%s\n", version_tag + 6); return RC_OK; }
    for (cmd = 0; cmd < COMMANDS && differs(word, command[cmd]); cmd++) ;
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
        if (!ra) {
            PrintFault(IoErr(), (STRPTR)AA_NAME);
            FPrintf(out, "%s %s\n", command[cmd], template[cmd]);
        }
    }
    if (ra) {
        stats = args[common[cmd] + 3] != 0;
        path1 = AllocMem(2 * AA_FULLPATH, MEMF_ANY);
        afs = amifs_new(&fs);
        if (path1 && afs) {
            path2 = path1 + AA_FULLPATH;
            afs->renamed = renamed; afs->unrestored = unrestored;
            aa_codec_loader(amicodec_load);
            if (args[common[cmd] + 1]) ((struct Process *)me)->pr_WindowPtr = (APTR)-1;    /* no requesters */
            rc = run(cmd, args);
            ((struct Process *)me)->pr_WindowPtr = window;
        } else rc = failed(AA_E_MEMORY);
        clear_progress();
        amifs_free(afs);
        amicodec_free();
        if (path1) FreeMem(path1, 2 * AA_FULLPATH);
        FreeArgs(ra);
        if (report && !Close(report)) rc = complain("the report is incomplete");
    }
    if (rd) FreeDosObject(DOS_RDARGS, rd);
    if (buf) FreeVec(buf);
    if (stats) {
        for (n = 0; low[n] == 0x5C; n++) ;
        FPrintf(out, "memory: at most %lu bytes", mempeak + sizeof *afs + 2 * AA_FULLPATH);
        FPrintf(out, ", still in use %lu", memused);
        FPrintf(out, "; stack: %lu of %lu bytes\n", (ULONG)((UBYTE *)me->tc_SPUpper - low - n), (ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower);
    }
    if (stopped && rc < RC_FAIL) rc = RC_FAIL;
    return rc;
}
