/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * job.c -- the jobs with all their messages, independent of Shell or window.
 */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdarg.h>
#include <string.h>
#include "job.h"
#include "plugload.h"
#include "version.h"

extern struct ExecBase *SysBase;

struct amifs *afs;
int job_quiet;
static struct job_stat st;
static struct aa_fs fs;
static const struct ui *ui;
static int silent, stopped, over_all, lossy;    /* lossy: target stores less than AmigaDOS */
static ULONG memused, mempeak, renames;
static aa_u64 before;                   /* bytes at the last call of poll() */
static ULONG lastpart;                  /* segment, likewise */
static char *path1, *path2;             /* AA_FULLPATH each */
static char text[AA_FULLPATH + 8];      /* for name_text() */
static char lineout[AA_FULLPATH + 200]; /* for say() */

int job_same(const char *a, const char *b) { return aa_path_equal(a, b, AF_ENC_AMIGA); }

/* ---- messages -------------------------------------------------------------------- */
static const UWORD putch[] = { 0x16C0, 0x4E75 };        /* move.b d0,(a3)+; rts */
void format(char *out, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    RawDoFmt((STRPTR)fmt, (APTR)a, (void (*)())putch, out);
    va_end(a);
}
void say(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    RawDoFmt((STRPTR)fmt, (APTR)a, (void (*)())putch, lineout);
    va_end(a);
    ui->text(lineout);
}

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
const char *name_text(const char *s)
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

static char *big(char *b, aa_u64 v)     /* b: 24 bytes */
{
    char *p = b + 23;
    *p = 0;
    do { *--p = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
    return p;
}

static void note(void *c, int code, const char *path, aa_u32 num)
{
    if (code != AA_N_FOREIGN && code != AA_N_EXISTS && code != AA_N_SKIPPED_TARGET && code != AA_N_KEPT && !silent) st.problems++;
    if (code == AA_N_LEFTOVER) lossy = 1;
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
    case AA_N_INCOMPLETE_SRC: t = num == AF_ST_CHANGED ? "was changed during backup" : "was not readable during backup"; break;
    case AA_N_OLDNAME:        t = "could not be replaced; the existing file is now called"; break;
    case AA_N_NOMATCH:        t = "not in the archive"; break;
    case AA_N_EXISTS:         t = "exists, skipped"; break;
    case AA_N_LEFTOVER:       t = "old version could not be deleted"; break;
    case AA_N_CREATE:         t = "could not be created"; break;
    case AA_N_META:           t = "comment, owner, date or protection not completely restored"; break;
    case AA_N_LINK_SKIPPED:   t = "soft link not created"; break;
    case AA_N_REJECTED:       t = "invalid entry rejected"; break;
    case AA_N_SEGMENT_CRC:    say("segment %lu is damaged", num); break;
    case AA_N_SEGMENT_READ:   say("segment %lu: read error", num); break;
    case AA_N_SEGMENT_HEAD:   say("segment %lu: header damaged, contents still used", num); break;
    case AA_N_SEGMENT_DUPLICATE: say("segment %lu exists twice, ignored", num); break;
    case AA_N_SEGMENT_MISSING: say("segment %lu is missing\n", num); return;
    case AA_N_BLOCK:
        if (num == AF_NONE) say("damaged block\n"); else say("block %lu is damaged\n", num);
        return;
    case AA_N_METHOD:
        if (num == AF_PLUGIN) { say("%s\n", (ULONG)name_text(plugin_problem())); return; }
        say(num == AF_XPK ? "this archive needs xpkmaster.library\n" : num == AF_POWERPACKER ?
             "this archive needs powerpacker.library\n" : "compression method %lu is not available in this program\n", num);
        return;
    case AA_N_NOCATALOG:      say("catalog missing: the list of missing files may be incomplete\n"); return;
    case AA_N_NOEND:          say("end of the archive is missing\n"); return;
    default: return;
    }
    if (t) say("%s", t);
    if (path) say(": %s\n", (ULONG)name_text(path)); else say("\n");
}

static void renamed(const char *from, const char *to)
{
    renames++;
    say("name changed for this file system: %s\n", (ULONG)name_text(from));
    say("    -> %s\n", (ULONG)name_text(to));
}
static void unrestored(const char *path)
{
    lossy = 1; st.problems++;
    say("WARNING: read protection could not be put back: %s\n", (ULONG)name_text(path));
}

static ULONG began, first, donekb;      /* ticks: this part, the whole job */

static ULONG ticks(void)
{
    struct DateStamp d;
    DateStamp(&d);
    return (ULONG)(d.ds_Days % 1000) * 4320000 + (ULONG)d.ds_Minute * 3000 + (ULONG)d.ds_Tick;
}
static void part(const char *what, aa_u64 size)
{
    st.what = what; st.total = size;
    before = 0; donekb = 0;
    began = ticks();
}
static void measure(aa_u64 bytes)
{
    ULONG t = ticks(), kb = (ULONG)(bytes >> 10), all = (ULONG)(st.total >> 10);
    t = t > began ? t - began : 0;      /* somebody may have set the clock */
    donekb = kb;
    st.secs = t / 50;
    st.rate = t >= 50 ? kb < 80000000 ? kb * 50 / t : kb / st.secs : 0;
    st.left = st.rate && all > kb ? (all - kb) / st.rate + 1 : 0;
}
static int poll(void *c, const struct aa_progress *p)
{
    (void)c;
    if (stopped || (stopped = ui->stopped()) != 0) return 1;
    if (silent) return 0;
    /* a backup is followed by reading everything again: now the size is known */
    if (p->bytes < before) { part("Testing", before); st.parts = lastpart; }
    before = p->bytes; lastpart = p->segment;
    if (p->packed_of) { st.raw = p->packed_of; st.packed = p->packed; }
    measure(p->bytes);
    ui->progress(p, &st);
    return 0;
}
static void timing(void)
{
    ULONG t = ticks(), kb = donekb;
    t = t > first ? (t - first) / 50 : 0;
    say("Time: %lu:%02lu", t / 60, t % 60);
    if (kb && st.rate) say(" (%s: %lu KB per second)", st.what, st.rate);
    say("\n");
}
ULONG job_percent(aa_u64 part, aa_u64 all)
{
    while (all > 0xFFFFF) { all >>= 1; part >>= 1; }
    return all ? ((ULONG)part * 100 + (ULONG)all / 2) / (ULONG)all : 0;
}
ULONG job_problems(void) { return st.problems; }

static int ask(void *c, int what, const char *path, aa_u32 num, char *buf, long cap)
{
    char b[256];
    (void)c;
    if (silent) return what == AA_ASK_OVERWRITE ? AA_NO : AA_NOMORE;
    if (what == AA_ASK_OVERWRITE) {
        int k;
        if (over_all >= 0) return over_all;
        if (!ui->asking) return AA_NO;
        k = ui->replace(name_text(path));
        if (k == UI_ALL || k == UI_NONE) over_all = k == UI_ALL;
        return k == UI_ALL || k == UI_YES ? AA_YES : AA_NO;
    }
    if (!ui->asking) return AA_NOMORE;
    for (;;) {
        int k;
        amifs_leave(afs);               /* the disk may be changed now */
        k = ui->segment(num, what == AA_ASK_MORE, path, b, sizeof b);
        if (k == UI_NONE) return AA_NOMORE;
        if (k == UI_NO || !*b) return AA_NO;
        if (!amifs_absolute(afs, b, buf, cap)) return AA_YES;
        complain("no such drawer");
    }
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
    d->days = t.ds_Days; d->mins = t.ds_Minute; d->ticks = t.ds_Tick;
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

/* ---- plugins ------------------------------------------------------------------------ */
const char *job_passfile, *job_why;

static aap_s32 plugrandom(void *b, aap_u32 n)
{
    UBYTE *d = b;
    while (n) {
        aa_u64 r = random_id(0);
        int i;
        for (i = 0; i < 8 && n; i++, n--) { *d++ = (UBYTE)r; r >>= 8; }
    }
    return 0;                           /* an Amiga has nothing nobody could guess */
}

static int secret(const char *id, int fresh, int again, char *buf, const char **why)
{
    static char twice[600];             /* or the beginning of the file */
    char q[60];
    int n = 0, differ = 0;
    if (job_passfile) {
        BPTR f;
        LONG k;
        if (again) return 0;            /* it will not get better */
        amifs_leave(afs);               /* the path starts in the drawer of the user */
        if (!(f = Open((STRPTR)job_passfile, MODE_OLDFILE))) { *why = "the password file cannot be opened"; return 0; }
        k = Read(f, twice, sizeof twice);
        Close(f);
        if (k < 0) *why = "the password file cannot be read";
        else n = plugin_password(buf, twice, k, why);
        memset(twice, 0, sizeof twice);
        return n;
    }
    while (ui->asking && !stopped) {
        format(q, differ ? "These were different. Password for %s:" : again ? "Wrong password. Plugin %s:" : "Password for the plugin %s:", (ULONG)id);
        n = ui->secret(q, buf);
        if (!n || !fresh) break;
        if (!ui->secret("The same again:", twice)) { n = 0; break; }
        if (!strcmp(buf, twice)) break;
        differ = 1;
    }
    memset(twice, 0, sizeof twice);
    return n;
}
static const struct plugin_os plugin_functions = { plugload, plugunload, plugcpu, plugrandom, secret };
static void load_codec(int id) { amicodec_load(id); plugin_codec(id); }

const char *job_about(const char *id, int max)
{
    static char b[64];
    const struct aap_plugin *p;
    char name[5];
    plugin_init(&env, &plugin_functions);
    strcpy(b, "cannot be used");
    if (plugin_id(name, id) && (p = plugin_look(name)) != 0) {
        const char *s = name_text(p->name);
        strncpy(b, s, max); b[max] = 0;
        if (p->flags & AAP_SECRET) strcat(b, " (password)");
    }
    plugin_free();
    return b;
}
int job_levels(const char *id, char (*out)[16], int max, int *preset)
{
    static char why[160];
    const struct aap_plugin *p;
    char name[5];
    int i, n = -1;
    plugin_init(&env, &plugin_functions);
    if (!plugin_id(name, id)) { job_why = "The name of a plugin has four letters or digits."; return -1; }
    if ((p = plugin_look(name)) != 0) {
        n = plugin_levels(p);
        if (n > max) n = max;
        *preset = (int)p->deflevel < n ? (int)p->deflevel : 0;
        for (i = 0; i < n; i++) { strncpy(out[i], name_text(p->levels[i]), LEVELTEXT); out[i][LEVELTEXT] = 0; }
    } else { strcpy(why, plugin_problem()); job_why = why; }
    plugin_free();                      /* out holds copies */
    return n;
}

static void one_plugin(void *c, const char *id)
{
    const struct aap_plugin *p = plugin_look(id);
    int i, n = p ? plugin_levels(p) : 0;
    (void)c;
    if (!p) { say("%s  cannot be used: ", (ULONG)id); say("%s\n", (ULONG)name_text(plugin_problem())); return; }
    say("%s  ", (ULONG)id); say("%s\n", (ULONG)name_text(p->name));
    say("      %s\n", (ULONG)name_text(p->info));
    for (i = 0; i < n; i++) {
        say(i ? ", %lu " : "      levels: %lu ", (ULONG)i + 1);
        say("%s", (ULONG)name_text(p->levels[i]));
        if (i == (int)p->deflevel) say(" (default)");
    }
    if (n) say("\n");
    if (p->flags & AAP_SECRET) say("      asks for a password\n");
    if (p->flags & AAP_CATALOG) say("      also needed for listing an archive\n");
    else if (p->flags & AAP_SECRET) say("      names of files stay readable\n");
}
int job_plugins(void)
{
    say("Plugins in PROGDIR:Plugins and LIBS:AmiArca:\n");
    if (!plugfind(0, one_plugin)) say("none\n");
    return RC_OK;
}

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
    case AA_E_PLUGIN: return plugin_problem();
    case AA_E_UNSUPPORTED: return "not possible here, or the archive uses unknown features";
    }
    return "unknown error";
}
int failed(int e) { say(AA_NAME ": %s\n", errtext(e)); return RC_FAIL; }
int complain(const char *t) { say(AA_NAME ": %s\n", t); return RC_FAIL; }

/* ---- jobs */
static void header(const struct aa_result *r)
{
    char t[40];
    aa_compression_text(t, r->methods, r->detail);
    say("Archive %08lx%08lx, ", (ULONG)(r->id >> 32), (ULONG)r->id);
    say("%lu segment%s, compression: %s\n", r->segments, r->segments == 1 ? "" : "s", t);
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
    say("%10s %s %-9s %s  ", size, p, date, clock);
    say("%s", name_text(e->path));
    say("%s", (!e->status ? "\n" : e->status == AF_ST_CHANGED ? "  [changed during backup]\n" : "  [incomplete]\n"));
}

int job_list(const char *arg)
{
    aa_u64 id;
    struct aa_result r;
    char b[24];
    int e = locate(arg, path1, &id);
    if (!e) e = aa_list(&fs, &env, path1, id, show, 0, &r);
    if (stopped) e = AA_E_ABORT;
    if (e) return failed(e);
    
    say("%lu files, %lu drawers, %lu links, ", r.files, r.dirs, r.links);
    say("%s bytes\n", big(b, r.bytes));
    if (r.unusable) say("The list could not be unpacked. %s\n", (ULONG)(r.defects > r.unusable || !r.has_end ?
        "Apart from that, the archive is damaged or incomplete." : "That does not mean that the archive is damaged."));
    header(&r);
    if (r.fstype) { char t[40]; aa_fstype_text(t, r.fstype); say("Saved from: %s\n", t); }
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
    if (n->limit && over && ++n->count <= 20 && n->print) say("  %s\n", (ULONG)name_text(e->path));
}

/* Before anything is written: does the target store all names completely?
 * AA_OK = go on */
static int names_fit(struct aa_extract_opt *o, const char *how, int *rc)
{
    struct namecheck n;
    struct aa_result r;
    int e, k;
    memset(&n, 0, sizeof n);
    n.o = o;
    silent = 1;                         /* damage is reported by the restore itself */
    e = aa_list(&fs, &env, o->src, o->id, check_names, &n, &r);
    silent = 0;
    if (e == AA_E_MEMORY || e == AA_E_ABORT || stopped) { *rc = failed(stopped ? AA_E_ABORT : e); return 1; }
    if (!e && !o->nselect) { st.total = st.raw = r.bytes; st.packed = r.packed; st.parts = r.segments; }
    if (e || !n.longest) return AA_OK;  /* the restore will say what is wrong */
    if (r.fstype) {
        aa_u32 there = fs.fstype(fs.ctx, o->dst);
        if (there && there != r.fstype) {
            char t[40];
            aa_fstype_text(t, r.fstype);
            say("Note: this archive was saved from %s, ", t);
            aa_fstype_text(t, there);
            say("the target is %s.\n", t);
        }
    }
    k = amifs_missing(afs, o->dst);
    if (k) {
        say("WARNING: the target does not store:");
        if (k & AMI_NO_PROT) say(" protection bits (script, executable ...)");
        if (k & AMI_NO_COMMENT) say(k & AMI_NO_PROT ? ", comments" : " comments");
        if (k & AMI_NO_DATE) say(k & ~AMI_NO_DATE ? ", exact dates" : " exact dates");
        say("\n");
        lossy = 1;
    }
    n.limit = amifs_measure(afs, o->dst, n.longest);
    if (!n.limit || n.limit >= n.longest) return AA_OK;
    say("The target only stores names of up to %lu characters. Longer ones:\n", (ULONG)n.limit);
    n.print = 1;
    silent = 1;
    aa_list(&fs, &env, o->src, o->id, check_names, &n, &r);
    silent = 0;
    if (n.count > 20) say("  ... and %lu more\n", n.count - 20);
    if (!how) {
        if (!ui->asking) { *rc = complain("nothing was restored; choose LONGNAMES SHORTEN or LONGNAMES SKIP"); return 1; }
        k = ui->names();
        how = k == 's' ? "SHORTEN" : k == 'l' ? "SKIP" : "STOP";
    }
    if (job_same(how, "STOP")) { *rc = complain("nothing was restored"); return 1; }
    if (job_same(how, "SHORTEN")) {
        if (n.limit < 24) { *rc = complain("names that short cannot be made unique; use another target or LONGNAMES SKIP"); return 1; }
        afs->limit = n.limit;
    }
    return AA_OK;
}

static void ignore(void *c, const struct aa_listed *e) { (void)c; (void)e; }

int job_extract(const char *arg, const char *to, struct aa_extract_opt *o, const char *how)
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
            say("WARNING: the target is the running system. Files in use cannot be replaced;\n"
                 "starting from another disk is safer.\n");
            if (ui->asking && !ui->confirm("The target is the running system. Continue?")) return complain("nothing was restored");
        }
        if ((e = amifs_mkdirs(&fs, path2)) != AA_OK) return failed(e);
        if (names_fit(o, how, &rc)) return rc;
    }
    if (!to && ui->total) {             /* how much is it? */
        silent = 1;
        if (!aa_list(&fs, &env, path1, o->id, ignore, 0, &r)) { st.total = st.raw = r.bytes; st.packed = r.packed; st.parts = r.segments; }
        silent = 0;
    }
    part(to ? "Restoring" : "Testing", st.total);
    if ((e = aa_extract(&fs, &env, o, &r)) != AA_OK) return failed(e);
    
    header(&r);
    say("%lu files, %lu drawers, %lu links, ", r.files, r.dirs, r.links);
    say("%s bytes %s\n", big(b, r.bytes), to ? "restored" : "intact");
    timing();
    if (r.skipped) say("%lu skipped\n", r.skipped);
    if (renames) say("%lu restored under a changed name\n", renames);
    if (r.failed) say("%lu could not be created\n", r.failed);
    if (r.damaged) say("%lu DAMAGED\n", r.damaged);
    if (r.lost) say("%lu MISSING\n", r.lost);
    if (o->nselect && !r.unusable && !r.files && !r.dirs && !r.links && !r.skipped && !r.failed && !r.damaged && !r.lost) {
        complain("no entry matches the given paths");
        return RC_ERROR;
    }
    if (r.unusable) {
        say("%s", "Not everything could be unpacked here, see the message above. Keep the\n"
            "archive, and try again with what is missing.\n");
        say("%s", r.defects > r.unusable || !r.has_end ? "Apart from that, the archive is damaged or incomplete.\n" :
            "That does not mean that the archive is damaged.\n");
        return RC_ERROR;
    }
    if (!AA_CLEAN(&r)) {
        say("%s", "The archive is damaged or incomplete, or something could not be written.\n");
        return RC_ERROR;
    }
    if (!to) say("%s", "Archive is intact.\n");
    return r.warnings || r.skipped || r.meta || renames || lossy ? RC_WARN : RC_OK;
}

/* ---- backup ------------------------------------------------------------------------------------ */
int job_plugin(struct aa_backup_opt *o, const char *id, const LONG *level)
{
    /* LEVEL 0 is no level either, but must not silently mean the preset */
    if (!plugin_use(o, id, level ? *level ? (long)*level : -1 : 0)) return complain(name_text(plugin_problem()));
    if (job_passfile && !plugin_asks()) return complain("this plugin does not use a password");
    say("Note: unpacking needs the plugin %s, on an Amiga or a PC.\n", (ULONG)o->codec_param);
    return RC_OK;
}

ULONG job_size(const char *s)
{
    aa_u64 v = 0;
    if (job_same(s, "dd")) return 840000;
    if (!strcmp(s, "720")) return 720000;
    if (!strcmp(s, "1440")) return 1440000;
    if (*s < '0' || *s > '9') return 0;
    while (*s >= '0' && *s <= '9' && v < 0x80000000u) v = v * 10 + (ULONG)(*s++ - '0');
    if ((*s | 32) == 'k') { v <<= 10; s++; }
    else if ((*s | 32) == 'm') { v <<= 20; s++; }
    return *s || v < (ULONG)AF_SEGMIN || v > (ULONG)AF_SEGMAX ? 0 : (ULONG)v;
}

int job_fastcpu(void) { return (SysBase->AttnFlags & AFF_68020) != 0; }

int job_pack(struct aa_backup_opt *o, const char *pack, const LONG *level, char *module)
{
    int i;
    o->codec = pack || !job_fastcpu() ? AF_LZ4 : AF_ARCA;
    if (pack && !job_same(pack, "FAST")) {
        if (job_same(pack, "BEST")) o->level = 1;
        else if (job_same(pack, "STORE")) o->codec = AF_STORE;
        else if (job_same(pack, "ARCA")) {
            o->codec = AF_ARCA;
            if (level && (*level < 1 || *level > 3)) return complain("ARCA has the levels 1 to 3");
            o->level = level ? (int)*level - 1 : 0;
            return RC_OK;
        }
        else if (job_same(pack, "PP") || job_same(pack, "POWERPACKER")) {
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
            if (!amicodec_check_xpk(module)) return complain("this XPK module or xpkmaster.library is not available (plugins: PLUGIN instead of PACK)");
        } else return complain("unknown value for PACK");
        if (o->codec == AF_XPK || o->codec == AF_POWERPACKER) {
            int pc = o->codec == AF_POWERPACKER || job_same(module, "RAKE") || job_same(module, "NUKE");
            say("Note: unpacking needs %s", (ULONG)(o->codec == AF_XPK ? "xpkmaster.library and this module" : "powerpacker.library"));
            say(pc ? " on an Amiga, or amiarca on a PC.\n" : " on an Amiga; not possible on a PC.\n");
        }
    }
    if (level && o->codec != AF_XPK && o->codec != AF_POWERPACKER) return complain("LEVEL is only for ARCA, PP and XPK modules");
    return RC_OK;
}

int job_backup(const char *from, const char *to, struct aa_backup_opt *o, char **exclude, const char *config)
{
    static struct aa_ignore rules;
    struct aa_result r;
    char b[24];
    void *h;
    int e = amifs_absolute(afs, from, path1, AA_FULLPATH);
    memset(&r, 0, sizeof r);
    if (!e) e = amifs_absolute(afs, to, path2, AA_FULLPATH);
    if (!e && (e = fs.dir_open(fs.ctx, path1, &h)) == AA_OK) fs.dir_close(fs.ctx, h);
    if (e) return failed(e);
    o->src = path1; o->dst = path2;
    if (amifs_multi(path1)) {
        say("WARNING: the source is an assign to several drawers; only the first one is saved.\n");
        lossy = 1; st.problems++;
    }
    aa_ignore_init(&rules);
    {
        char *p = mem(0, AA_FULLPATH);
        if (!p) return failed(AA_E_MEMORY);
        e = config ? amifs_absolute(afs, config, p, AA_FULLPATH) : fs.join(fs.ctx, p, AA_FULLPATH, path1, "amiarca.cfg", AF_ENC_AMIGA);
        if (!e) {
            e = aa_ignore_load(&rules, &env, &fs, p);
            if (!e) { if (!job_quiet) say("Exclusion rules from %s\n", (ULONG)name_text(p)); }
            else if (e == AA_E_NOTFOUND && !config) e = AA_OK;
        }
        unmem(0, p, AA_FULLPATH);
    }
    while (!e && exclude && *exclude) { e = aa_ignore_line(&rules, &env, *exclude, (long)strlen(*exclude)); exclude++; }
    if (!e) e = amifs_mkdirs(&fs, path2);
    if (!e) {
        o->ignore = &rules;
        afs->source = path1;
        if (ui->total) {                /* counting costs little and makes a real percentage possible */
            part("Counting", 0);
            e = aa_count(&fs, &env, o, &r);
            afs->longnames = 0;         /* counted again while saving */
        }
        part("Saving", ui->total && !e ? r.bytes : 0);
        if (e != AA_E_ABORT && e != AA_E_MEMORY)
        e = aa_backup(&fs, &env, o, &r);
        if (e && r.has_end) complain("the archive was written but could not be verified");
    }
    aa_ignore_free(&rules, &env);
    if (e == AA_E_EXISTS && *r.exists) {
        say(AA_NAME ": the target drawer already contains %s\n", (ULONG)name_text(r.exists));
        say("Choose an empty drawer, or remove what is left of the old archive.\n");
        return RC_FAIL;
    }
    if (e) return failed(e);

    header(&r);
    say("%lu files, %lu drawers, %lu links, ", r.files, r.dirs, r.links);
    say("%s bytes, ", big(b, r.bytes));
    say("packed %s", big(b, r.packed));
    if (r.bytes) say(" (%lu%%)", job_percent(r.packed, r.bytes));
    say("\n");
    say("%s", (r.verified ? "Archive verified.\n" : "Archive not verified.\n"));
    if (afs->longnames) say("%lu names are longer than 30 characters and do not fit every file system.\n", afs->longnames);
    timing();
    if (r.warnings) say("%lu entries not or not completely saved\n", r.warnings);
    if (plugin_failures()) {
        say("%lu blocks were stored as they are, because of an error:\n", plugin_failures());
        say("%s\n", (ULONG)name_text(plugin_failure()));
    }
    return r.warnings || lossy || plugin_failures() ? RC_WARN : RC_OK;
}


/* ---- begin and end ------------------------------------------------------------------ */
int job_begin(const struct ui *u)
{
    ui = u;
    stopped = silent = lossy = 0; over_all = -1;
    renames = 0; before = 0; mempeak = memused = 0;
    memset(&st, 0, sizeof st);
    part("Reading", 0);
    first = began;
    path1 = AllocMem(2 * AA_FULLPATH, MEMF_ANY | MEMF_CLEAR);
    if (!path1) return 0;
    path2 = path1 + AA_FULLPATH;
    if (!(afs = amifs_new(&fs))) { job_end(); return 0; }
    afs->renamed = renamed; afs->unrestored = unrestored;
    plugin_init(&env, &plugin_functions);
    aa_codec_loader(load_codec);
    return 1;
}
void job_end(void)
{
    plugin_free();
    amifs_free(afs);
    afs = 0;
    amicodec_free();
    if (path1) FreeMem(path1, 2 * AA_FULLPATH);
    path1 = 0;
}
ULONG job_memory(int now) { return now ? memused : mempeak + sizeof *afs + 2 * AA_FULLPATH; }
