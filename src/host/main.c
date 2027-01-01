/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * main.c -- command line programs for macOS, Linux and Windows:
 *   amiarca           list, verify, extract, create, plugins
 *   amiarca-extract   the same without create (AA_EXTRACT_ONLY)
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hostfs.h"
#include "unxpk.h"
#include "plugload.h"
#include "version.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

#ifdef _WIN32       /* old consoles do not know the control sequence */
#define CLEAR "\r                                                            \r"
#else
#define CLEAR "\r\033[K"
#endif
#ifdef AA_EXTRACT_ONLY
#define PROG "amiarca-extract"
#else
#define PROG "amiarca"
#endif

enum { RC_OK = 0, RC_WARN = 5, RC_ERROR = 10, RC_FAIL = 20 };

static struct aa_fs fs;
static struct hostfs hfs;
static volatile sig_atomic_t stop;
static int quiet, tty, asking = 1, progress_on;
static unsigned long renames;
static int over_all = -1;                       /* answer for all further files */
static FILE *report;
static time_t shown;
static int utf8names = 1;                       /* 0: path is surely ISO-8859-1 */

static void on_signal(int s)
{
#ifdef _WIN32       /* there a signal resets its handler */
    signal(s, on_signal);
#else
    (void)s;
#endif
    stop = 1;
}

/* ---- output ----------------------------------------------------------------- */
/* Archive names come from strangers: nothing may reach the terminal that it
 * could take for a command. */
static void name_text(char *out, size_t cap, const char *in)
{
    char *u = malloc(2 * strlen(in) + 1);
    size_t o = 0;
    const unsigned char *p;
    if (!u) { *out = 0; return; }
    if (utf8names && utf8_valid(in)) strcpy(u, in); else latin1_utf8(u, in);
    for (p = (unsigned char *)u; *p && o + 5 < cap; p++) {
        if (*p < 32 || *p == 127) out[o++] = '?';
        else if (*p == 0xC2 && p[1] < 0xA0) { out[o++] = '?'; p++; }
        /* characters that reverse the direction of writing */
        else if (*p == 0xE2 && ((p[1] == 0x80 && p[2] >= 0xAA && p[2] <= 0xAE) || (p[1] == 0x81 && p[2] >= 0xA6 && p[2] <= 0xA9))) { out[o++] = '?'; p += 2; }
        else out[o++] = (char)*p;
    }
    out[o] = 0;
    free(u);
}

static void clear_progress(void)
{
    if (progress_on) { fputs(CLEAR, stderr); progress_on = 0; }
}

static void say(const char *what, const char *path)
{
    char b[2 * AA_FULLPATH + 8];
    name_text(b, sizeof b, path);
    clear_progress();
    fprintf(stderr, "%s: %s\n", what, b);
    if (report) fprintf(report, "%s: %s\n", what, b);
}

static void note(void *c, int code, const char *path, aa_u32 num)
{
    char b[80];
    const char *t = 0;
    (void)c;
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
    case AA_N_META:           t = "date or comment not restored"; break;
    case AA_N_LINK_SKIPPED:   t = "soft link not created"; break;
    case AA_N_REJECTED:       t = "invalid entry rejected"; break;
    case AA_N_SEGMENT_CRC:    sprintf(b, "segment %lu is damaged", (unsigned long)num); t = b; break;
    case AA_N_SEGMENT_READ:   sprintf(b, "segment %lu: read error", (unsigned long)num); t = b; break;
    case AA_N_SEGMENT_HEAD:   sprintf(b, "segment %lu: header damaged, contents still used", (unsigned long)num); t = b; break;
    case AA_N_SEGMENT_DUPLICATE: sprintf(b, "segment %lu exists twice, ignored", (unsigned long)num); t = b; break;
    case AA_N_SEGMENT_MISSING: sprintf(b, "segment %lu is missing", (unsigned long)num); path = 0; t = b; break;
    case AA_N_BLOCK:
        if (num == AF_NONE) t = "damaged block"; else { sprintf(b, "block %lu is damaged", (unsigned long)num); t = b; }
        path = 0; break;
    case AA_N_METHOD:
        sprintf(b, "compression method %lu is not available in this program", (unsigned long)num); path = 0;
        t = num == AF_XPK ? "this XPK module cannot be unpacked here, only RAKE and NUKE can; use the Amiga program" :
            num == AF_PLUGIN ? plugin_problem() : b;
        break;
    case AA_N_NOCATALOG:      t = "catalog missing: the list of missing files may be incomplete"; path = 0; break;
    case AA_N_NOEND:          t = "end of the archive is missing"; path = 0; break;
    }
    if (!t) return;
    if (path) say(t, path);
    else {
        clear_progress();
        fprintf(stderr, "%s\n", t);
        if (report) fprintf(report, "%s\n", t);
    }
}

static void renamed(const char *from, const char *to)
{
    char b[2 * AA_FULLPATH + 8];
    renames++;
    say("name changed for this system", from);
    name_text(b, sizeof b, to);
    fprintf(stderr, "    -> %s\n", b);
    if (report) fprintf(report, "    -> %s\n", b);
}

static int poll(void *c, const struct aa_progress *p)
{
    time_t n;
    (void)c;
    if (stop) return 1;
    if (quiet || !tty || (n = time(0)) == shown) return 0;
    shown = n;
    fprintf(stderr, CLEAR "%lu entries, %llu KB, segment %lu", (unsigned long)p->entries, p->bytes / 1024, (unsigned long)p->segment);
    if (p->packed_of) fprintf(stderr, ", packed to %llu%%", (p->packed * 100 + p->packed_of / 2) / p->packed_of);
    fflush(stderr);
    progress_on = 1;
    return 0;
}

static int verbatim;                            /* a password: quotes belong to it */

static int read_line(char *b, size_t cap)
{
#ifdef _WIN32       /* fgets would deliver the code page of the console, not UTF-8 */
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode, n = 0;
    if (GetConsoleMode(h, &mode)) {
        wchar_t w[AA_FULLPATH], *s = w;
        BOOL ok;
        SetLastError(0);
        ok = ReadConsoleW(h, w, AA_FULLPATH - 1, &n, 0);
        if (!ok || !n || GetLastError() == ERROR_OPERATION_ABORTED) {   /* Ctrl+C; its handler may come later */
            stop = 1;
            return 0;
        }
        w[n] = 0;
        if (w[0] == 26) return 0;                                       /* Ctrl+Z */
        w[wcscspn(w, L"\r\n")] = 0;
        n = (DWORD)wcslen(w);
        if (!verbatim && n > 1 && w[0] == '"' && w[n - 1] == '"') { w[n - 1] = 0; s = w + 1; }   /* pasted from the Explorer */
        if (!WideCharToMultiByte(CP_UTF8, 0, s, -1, b, (int)cap, 0, 0)) *b = 0;
        return 1;
    }
#endif
    if (!fgets(b, (int)cap, stdin)) return 0;
    b[strcspn(b, "\r\n")] = 0;
    return 1;
}

static int ask(void *c, int what, const char *path, aa_u32 num, char *buf, long cap)
{
    char b[2 * AA_FULLPATH];
    (void)c;
    if (stop) return what == AA_ASK_OVERWRITE ? AA_NO : AA_NOMORE;
    if (what == AA_ASK_OVERWRITE) {
        if (over_all >= 0) return over_all;
        if (!asking) return AA_NO;
        for (;;) {
            clear_progress();
            name_text(b, sizeof b, path);
            fprintf(stderr, "%s exists. Replace? [y]es, [n]o, [a]ll, [s]kip all: ", b);
            if (!read_line(b, sizeof b)) return over_all = AA_NO;
            if (stop) return AA_NO;
            switch (*b) {
            case 'y': case 'Y': return AA_YES;
            case 'n': case 'N': return AA_NO;
            case 'a': case 'A': return over_all = AA_YES;
            case 's': case 'S': return over_all = AA_NO;
            }
        }
    }
    if (!asking) return AA_NOMORE;
    clear_progress();
    fprintf(stderr, what == AA_ASK_MORE ? "Is there a segment %lu?" : "Segment %lu is missing.", (unsigned long)num);
    fprintf(stderr, " Folder where it is (Enter = not available, - = no more segments): ");
    if (!read_line(b, sizeof b) || !strcmp(b, "-")) return AA_NOMORE;
    if (!*b || strlen(b) >= (size_t)cap) return AA_NO;
    strcpy(buf, b);
    return AA_YES;
}

/* ---- passwords for plugins ------------------------------------------------------- */
static const char *passfile;

static int read_hidden(const char *question, char *b, size_t cap)
{
    int ok;
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    GetConsoleMode(h, &mode);
    SetConsoleMode(h, (mode | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT) & ~(DWORD)ENABLE_ECHO_INPUT);
#else
    struct termios old, t;
    tcgetattr(0, &old);
    t = old; t.c_lflag &= ~(tcflag_t)ECHO;
    tcsetattr(0, TCSAFLUSH, &t);
#endif
    clear_progress();
    fprintf(stderr, "%s", question);
    fflush(stderr);
    verbatim = 1;
    ok = read_line(b, cap);
    verbatim = 0;
#ifdef _WIN32
    SetConsoleMode(h, mode);
#else
    tcsetattr(0, TCSAFLUSH, &old);
#endif
    fprintf(stderr, "\n");
    return ok && !stop;
}

static int secret(const char *id, int fresh, int again, char *out, const char **why)
{
    static char b[2][1100];
    char q[80];
    int n = 0;
    if (passfile) {
        size_t len;
        FILE *f;
        if (again) return 0;                                    /* it will not get better */
        if (!(f = host_fopen(passfile, "rb"))) { *why = "the password file cannot be opened"; return 0; }
        len = fread(b[0], 1, sizeof b[0] - 1, f);
        if (ferror(f)) { len = 0; *why = "the password file cannot be read"; }
        else {
            b[0][len] = 0;
            if (strlen(b[0]) == len) { utf8_compose(b[0]); len = strlen(b[0]); }
            n = plugin_password(out, b[0], (long)len, why);
        }
        fclose(f);
    } else while (asking && !stop) {
        sprintf(q, "%sPassword for the plugin %s: ", again ? "Wrong password. " : "", id);
        if (!read_hidden(q, b[0], sizeof b[0]) || !*b[0]) break;
        if (fresh) {
            if (!read_hidden("The same again: ", b[1], sizeof b[1])) break;
            if (strcmp(b[0], b[1])) { fprintf(stderr, "These were different.\n"); continue; }
        }
        utf8_compose(b[0]);
        {
            const char *w = "";
            if ((n = plugin_password(out, b[0], (long)strlen(b[0]), &w)) != 0) break;
            fprintf(stderr, PROG ": %s\n", w);
        }
    }
    memset(b, 0, sizeof b);
    return n;
}
static const struct plugin_os plugin_functions = { plugload, plugunload, 0, plugrandom, secret };
static void load_codec(int id) { unxpk_load(id); plugin_codec(id); }

static void *mem(void *c, long n) { (void)c; return malloc((size_t)n); }
static void unmem(void *c, void *p, long n) { (void)c; (void)n; free(p); }
static void now(void *c, struct aa_date *d)
{
    time_t t = time(0);
    struct tm *l = localtime(&t);
    static const int before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    int y;
    (void)c;
    memset(d, 0, sizeof *d);
    if (!l) return;
    y = l->tm_year + 1900;
    d->days = (aa_u32)((y - 1978) * 365 + (y - 1977) / 4 + before[l->tm_mon] + l->tm_mday - 1 +
                       (l->tm_mon > 1 && y % 4 == 0));       /* until 2099 */
    d->mins = (aa_u32)(l->tm_hour * 60 + l->tm_min);
    d->ticks = (aa_u32)(l->tm_sec % 60 * 50);
}
static aa_u64 random_id(void *c)
{
    aa_u64 r = 0;
#ifndef _WIN32
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) { if (fread(&r, sizeof r, 1, f) != 1) r = 0; fclose(f); }
#else
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    r = ((aa_u64)GetCurrentProcessId() << 32) ^ (aa_u64)q.QuadPart * 0x9E3779B97F4A7C15ull;
#endif
    (void)c;
    return r ^ ((aa_u64)time(0) << 24) ^ (aa_u64)(size_t)&r;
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
    case AA_E_UNSUPPORTED: return "archive uses features this program does not know";
    case AA_E_PLUGIN: return plugin_problem();
    }
    return "unknown error";
}
static int failed(int e)
{
    clear_progress();
    fprintf(stderr, PROG ": %s\n", errtext(e));
    return RC_FAIL;
}

/* ---- commands ----------------------------------------------------------------- */
static int usage(int rc)
{
    fputs(AA_NAME " " AA_VERSION " (" AA_DATE ")\n\n"
"ARCHIVE is the folder with the segment files or any one of these files.\n\n"
"  " PROG " list ARCHIVE\n"
"  " PROG " verify ARCHIVE\n"
"  " PROG " extract ARCHIVE TARGET [PATH ...]\n"
#ifndef AA_EXTRACT_ONLY
"  " PROG " create SOURCE TARGET\n"
#endif
"  " PROG " plugins\n"
"\nReading:\n"
"  --overwrite          replace existing files (default: ask, or skip if no terminal)\n"
"  --skip               never replace existing files\n"
"  --keep-damaged       keep readable parts of damaged files as NAME.damaged\n"
"  --metadata FILE      write Amiga protection bits, dates and comments to FILE\n"
"  --windows-names      replace names Windows cannot store (always on under Windows)\n"
"  --report FILE        also write all messages to FILE\n"
"\nPlugins:\n"
"  --plugin-dir FOLDER  where they are, default: plugins next to this program\n"
"  --password-file FILE the first line is the password; default: ask\n"
#ifndef AA_EXTRACT_ONLY
"\nCreating:\n"
"  --fast               LZ4, fast\n"
"  --best               LZ4, smaller but slower\n"
"  --arca               Arca, much smaller than LZ4 (default); also --arca-normal, --arca-best\n"
"  --store              no compression\n"
"  --plugin ID          a plugin, see \"" PROG " plugins\"; also --level N, from 1\n"
"  --segment-size SIZE  bytes, or with k, m; or dd (Amiga 880 KB), 720, 1440 (PC disks);\n"
"                       default 100m\n"
"  --block-size KB      16, 32 or 64 (default)\n"
"  --exclude PATTERN    leave out, like a simple .gitignore; may be repeated\n"
"  --config FILE        exclusion file instead of amiarca.cfg in SOURCE\n"
"  --exclude-config     do not save amiarca.cfg itself\n"
"  --short-names        segments named ARCA0001.ACA (8.3)\n"
"  --no-verify          do not read the archive back afterwards\n"
#endif
"\nGeneral:  --no-ask  --quiet  --version  --help\n"
"Exit codes: 0 ok, 5 warnings, 10 damaged or incomplete, 20 failed\n", rc ? stderr : stdout);
    return rc;
}

/* any part of the archive will do */
static int locate(const char *arg, char *dir, size_t cap, aa_u64 *id)
{
    *id = 0;
    if (strlen(arg) >= cap) return AA_E_PATH;
    if (host_isdir(arg)) { strcpy(dir, arg); return AA_OK; }
    host_dirname(dir, arg, cap);
    return aa_identify(&fs, arg, id);
}

static void header(const struct aa_result *r)
{
    char t[40];
    aa_compression_text(t, r->methods, r->detail);
    printf("Archive %08lX%08lX, %lu segment%s, compression: %s\n", (unsigned long)(r->id >> 32),
           (unsigned long)(r->id & 0xFFFFFFFFu), (unsigned long)r->segments, r->segments == 1 ? "" : "s", t);
}

static void show(void *c, const struct aa_listed *e)
{
    static const char bit[] = "hsparwed";
    char p[9], b[2 * AF_PATHMAX + 8], size[24];
    aa_u32 n = e->info.date.days + 722084u, y, m, d;    /* days since 1.1.0001 */
    int i;
    (void)c;
    for (i = 0; i < 8; i++) p[i] = ((e->info.prot >> (7 - i)) & 1) == (i < 4) ? bit[i] : '-';
    p[8] = 0;
    y = m = d = 0;
    if (e->info.date.days <= 100000u) {
        /* civil date from day number, years starting in March */
        aa_u32 z = n + 306, era = z / 146097, doe = z % 146097;
        aa_u32 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        m = (5 * doy + 2) / 153; d = doy - (153 * m + 2) / 5 + 1; m = m < 10 ? m + 3 : m - 9;
        y = yoe + era * 400 + (m <= 2);
    }
    if (e->info.kind == AF_KIND_FILE) sprintf(size, "%llu", e->info.size);
    else strcpy(size, e->info.kind == AF_KIND_DIR ? "(folder)" : "(link)");
    utf8names = e->info.enc == AF_ENC_UTF8;
    name_text(b, sizeof b, e->path);
    utf8names = 1;
    printf("%12s %s %04lu-%02lu-%02lu %02lu:%02lu  %s%s\n", size, p, (unsigned long)y, (unsigned long)m, (unsigned long)d,
           (unsigned long)(e->info.date.mins / 60 % 24), (unsigned long)(e->info.date.mins % 60), b,
           e->status ? e->status == AF_ST_CHANGED ? "  [changed during backup]" : "  [incomplete]" : "");
}

static int cmd_list(const char *arg)
{
    char dir[AA_FULLPATH];
    aa_u64 id;
    struct aa_result r;
    int e = locate(arg, dir, sizeof dir, &id);
    if (!e) e = aa_list(&fs, &env, dir, id, show, 0, &r);
    if (e) return failed(e);
    clear_progress();
    printf("%lu files, %lu folders, %lu links, %llu bytes\n", (unsigned long)r.files, (unsigned long)r.dirs,
           (unsigned long)r.links, r.bytes);
    if (r.unusable) printf("The list could not be unpacked. %s\n", r.defects > r.unusable || !r.has_end ?
        "Apart from that, the archive is damaged or incomplete." : "That does not mean that the archive is damaged.");
    header(&r);
    if (r.fstype) { char t[40]; aa_fstype_text(t, r.fstype); printf("Saved from: %s\n", t); }
    return r.has_end && !r.defects ? RC_OK : RC_ERROR;
}

/* The command line is UTF-8, names from the Amiga are ISO-8859-1: select both. */
static char *selection(const char *s, int latin1)
{
    char *u = malloc(strlen(s) + 1), *o = u;
    if (!u) return 0;
    if (!latin1) { strcpy(u, s); utf8_compose(u); }
    else {
        for (; *s; s++) {
            unsigned char c = (unsigned char)*s;
            if (c < 128) *o++ = *s;
            else if ((c == 0xC2 || c == 0xC3) && ((unsigned char)s[1] & 0xC0) == 0x80) *o++ = (char)(c << 6 | (*++s & 63));
            else { free(u); return 0; }
        }
        *o = 0;
    }
    o = u + strlen(u);
    while (o > u + 1 && o[-1] == '/') *--o = 0;
    return u;
}

static int cmd_extract(const char *arg, struct aa_extract_opt *o)
{
    char dir[AA_FULLPATH];
    struct aa_result r;
    int e = locate(arg, dir, sizeof dir, &o->id);
    o->src = dir;
    if (!e && o->dst) { e = host_mkdirs(o->dst); hfs.rootlen = strlen(o->dst); }
    if (!e) e = aa_extract(&fs, &env, o, &r);
    if (e) return failed(e);
    clear_progress();
    header(&r);
    printf("%lu files, %lu folders, %llu bytes %s\n", (unsigned long)r.files, (unsigned long)r.dirs, r.bytes,
           o->dst ? "restored" : "intact");
    if (r.skipped) printf("%lu skipped\n", (unsigned long)r.skipped);
    if (r.failed) printf("%lu could not be created\n", (unsigned long)r.failed);
    if (r.damaged) printf("%lu DAMAGED\n", (unsigned long)r.damaged);
    if (r.lost) printf("%lu MISSING\n", (unsigned long)r.lost);
    if (o->nselect && !r.unusable && !r.files && !r.dirs && !r.links && !r.skipped && !r.failed && !r.damaged && !r.lost) {
        fprintf(stderr, PROG ": no entry matches the given paths\n");
        return RC_ERROR;
    }
    if (r.unusable) {
        printf("Not everything could be unpacked on this computer, see the message above. Keep the\n"
               "archive, and try again with what is missing.\n");
        printf(r.defects > r.unusable || !r.has_end ? "Apart from that, the archive is damaged or incomplete.\n" :
               "That does not mean that the archive is damaged.\n");
        return RC_ERROR;
    }
    if (!AA_CLEAN(&r)) {
        printf("The archive is damaged or incomplete, or something could not be written.\n");
        return RC_ERROR;
    }
    if (!o->dst) printf("Archive is intact.\n");
    return r.warnings || r.skipped || r.meta || renames ? RC_WARN : RC_OK;
}

static void one_plugin(const char *id)
{
    const struct aap_plugin *p = plugin_look(id);
    int i, n = p ? plugin_levels(p) : 0;
    char b[200];
    if (!p) { printf("%s  cannot be used: %s\n", id, plugin_problem()); return; }
    name_text(b, sizeof b, p->name);
    printf("%s  %s\n", id, b);
    name_text(b, sizeof b, p->info);
    printf("      %s\n", b);
    for (i = 0; i < n; i++) {
        name_text(b, sizeof b, p->levels[i]);
        printf("%s%d %s%s", i ? ", " : "      levels: ", i + 1, b, i == p->deflevel ? " (default)" : "");
    }
    if (n) printf("\n");
    if (p->flags & AAP_SECRET) printf("      asks for a password\n");
    if (p->flags & AAP_CATALOG) printf("      also needed for listing an archive\n");
    else if (p->flags & AAP_SECRET) printf("      names of files stay readable\n");
}
static int cmd_plugins(void)
{
    const char *d = plugload_where();
    printf("Plugins in %s:\n", *d ? d : "?");
    if (!plugin_find(&fs, d, one_plugin)) printf("none\n");
    return RC_OK;
}

#ifndef AA_EXTRACT_ONLY
static struct aa_ignore rules;
static unsigned long strange;                   /* names the Amiga cannot show */
static const char *source;
static int (*real_join)(void *, char *, long, const char *, const char *, int);

static size_t characters(const char *s)
{
    size_t n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

/* the core builds the source path of exactly those entries that it saves */
static int checking_join(void *c, char *out, long cap, const char *base, const char *rel, int enc)
{
    const char *n = strrchr(rel, '/');
    int e, map = hfs.windows_names;
    n = n ? n + 1 : rel;
    if (base == source && (utf8_not_latin1(n) || characters(n) > 106) && strange++ < 20)
        say("name does not fit the Amiga", rel);
    if (base == source) hfs.windows_names = 0;      /* these names exist as they are */
    e = real_join(c, out, cap, base, rel, enc);
    hfs.windows_names = map;
    return e;
}

/* rules may be written in UTF-8 or, on the Amiga, in ISO-8859-1 */
static int add_rule(const char *s)
{
    char *u = malloc(2 * strlen(s) + 1);
    int e;
    if (!u) return AA_E_MEMORY;
    if (utf8_valid(s)) strcpy(u, s); else latin1_utf8(u, s);
    e = aa_ignore_line(&rules, &env, u, (long)strlen(u));
    free(u);
    return e;
}
static int load_rules(const char *path)
{
    char b[AF_PATHMAX + 8];
    FILE *f = host_fopen(path, "rb");
    int e = AA_OK;
    if (!f) return errno == ENOENT || errno == ENOTDIR ? AA_E_NOTFOUND : AA_E_READ;
    while (!e && fgets(b, sizeof b, f)) e = strlen(b) == sizeof b - 1 ? AA_E_LIMIT : add_rule(b);
    if (ferror(f)) e = AA_E_READ;
    fclose(f);
    if (!e && !quiet) { fprintf(stderr, "Exclusion rules from "); fprintf(stderr, "%s\n", path); }
    return e;
}

static aa_u32 parse_size(const char *s)
{
    char *end;
    unsigned long long v;
    if (!strcmp(s, "dd")) return 840000;
    if (!strcmp(s, "720")) return 720000;
    if (!strcmp(s, "1440")) return 1440000;
    if (*s < '0' || *s > '9') return 0;
    v = strtoull(s, &end, 10);
    if (v > 0x7FFFFFFFu) return 0;
    if (*end == 'k' || *end == 'K') { v *= 1024; end++; }
    else if (*end == 'm' || *end == 'M') { v *= 1024 * 1024; end++; }
    return *end || v < (unsigned long)AF_SEGMIN || v > (unsigned long)AF_SEGMAX ? 0 : (aa_u32)v;
}

static int cmd_create(struct aa_backup_opt *o, const char *config)
{
    char p[AA_FULLPATH];
    struct aa_result r;
    int e;
    if (!host_isdir(o->src)) return failed(AA_E_NOTFOUND);
    if (config) e = load_rules(config);
    else {
        e = fs.join(fs.ctx, p, sizeof p, o->src, "amiarca.cfg", AF_ENC_UTF8);
        if (!e && (e = load_rules(p)) == AA_E_NOTFOUND) e = AA_OK;
    }
    if (e) { fprintf(stderr, PROG ": the exclusion rules cannot be read\n"); return failed(e); }
    if (!e) e = host_mkdirs(o->dst);
    if (e) return failed(e);
    o->ignore = &rules;
    source = o->src;
    real_join = fs.join;
    fs.join = checking_join;
    e = aa_backup(&fs, &env, o, &r);
    aa_ignore_free(&rules, &env);
    clear_progress();
    if (e) {
        if (r.has_end) fprintf(stderr, PROG ": the archive was written but could not be verified\n");
        if (e == AA_E_EXISTS && *r.exists) {
            char b[2 * sizeof r.exists + 8];
            name_text(b, sizeof b, r.exists);
            fprintf(stderr, PROG ": the target folder already contains %s\n"
                    "Choose an empty folder, or remove what is left of the old archive.\n", b);
            return RC_FAIL;
        }
        return failed(e);
    }
    header(&r);
    printf("%lu files, %lu folders, %lu links, %llu bytes, packed %llu", (unsigned long)r.files, (unsigned long)r.dirs,
           (unsigned long)r.links, r.bytes, r.packed);
    if (r.bytes) printf(" (%llu%%)", (r.packed * 100 + r.bytes / 2) / r.bytes);
    printf("\n");
    printf(r.verified ? "Archive verified.\n" : "Archive not verified.\n");
    if (strange) printf("%lu name%s cannot be restored unchanged on the Amiga\n", strange, strange == 1 ? "" : "s");
    if (r.warnings) printf("%lu entries not or not completely saved\n", (unsigned long)r.warnings);
    if (plugin_failures()) {
        printf("%lu blocks were stored as they are, because of an error: %s\n", (unsigned long)plugin_failures(), plugin_failure());
    }
    return r.warnings || strange || plugin_failures() ? RC_WARN : RC_OK;
}
#endif

static int run(int ac, char **av)
{
    char *alt = 0, *full[2] = { 0, 0 };
    struct aa_extract_opt x;
    const char *cmd, *metaname = 0, *repname = 0, **pos;
    char *plugdir = 0;
    int i, n = 0, rc = RC_FAIL, plain = 0;
#ifndef AA_EXTRACT_ONLY
    struct aa_backup_opt b;
    const char *config = 0, *plugin = 0, *method = 0;
    long level = 0;
    int e;
    memset(&b, 0, sizeof b);
    b.segsize = 100 * 1024 * 1024; b.blocksize = 65536; b.codec = AF_ARCA;
#endif
    aa_codec_loader(load_codec);
    plugin_init(&env, &plugin_functions);
    memset(&x, 0, sizeof x);
    hostfs_init(&fs, &hfs);
    hfs.renamed = renamed;
#ifdef _WIN32       /* isatty is also true for NUL */
    {
        DWORD m;
        tty = GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &m) && GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &m);
    }
#else
    tty = isatty(fileno(stderr)) && isatty(fileno(stdin));
#endif
    if (!tty) asking = 0;
    if (!(pos = malloc(((size_t)ac + 1) * sizeof *pos))) return RC_FAIL;
#define OPT(s) (!plain && !strcmp(a, s))
#define ARG(s) (OPT(s) && (i + 1 < ac || (fprintf(stderr, PROG ": %s needs a value\n", s), exit(RC_FAIL), 0)))
    for (i = 1; i < ac; i++) {
        const char *a = av[i];
        if (plain || a[0] != '-' || !a[1]) pos[n++] = a;
        else if (OPT("--")) plain = 1;
        else if (OPT("--help") || OPT("-h")) { free(pos); return usage(0); }
        else if (OPT("--version")) { puts(PROG " " AA_VERSION " (" AA_DATE ")"); free(pos); return 0; }
        else if (OPT("--quiet") || OPT("-q")) quiet = 1;
        else if (OPT("--no-ask")) asking = 0;
        else if (OPT("--overwrite")) x.overwrite = AA_OVER_REPLACE;
        else if (OPT("--skip")) x.overwrite = AA_OVER_SKIP;
        else if (OPT("--keep-damaged")) x.keep_damaged = 1;
        else if (OPT("--windows-names")) hfs.windows_names = 1;
        else if (ARG("--metadata")) metaname = av[++i];
        else if (ARG("--report")) repname = av[++i];
        else if (ARG("--password-file")) passfile = av[++i];
        else if (ARG("--plugin-dir")) {
            free(plugdir);
            if (!(plugdir = host_absolute(av[++i]))) goto end;
            plugload_dir(plugdir);
        }
#ifndef AA_EXTRACT_ONLY
        else if (OPT("--fast") || OPT("--best") || OPT("--arca") || OPT("--arca-normal") || OPT("--arca-best") || OPT("--store")) {
            method = a;
            b.codec = OPT("--store") ? AF_STORE : OPT("--fast") || OPT("--best") ? AF_LZ4 : AF_ARCA;
            b.level = OPT("--arca-best") ? 2 : OPT("--best") || OPT("--arca-normal");
        }
        else if (ARG("--plugin")) plugin = av[++i];
        else if (ARG("--level")) {
            char *end;
            level = strtol(av[++i], &end, 10);
            if (*end || level < 1) { fprintf(stderr, PROG ": invalid level\n"); goto end; }
        }
        else if (ARG("--segment-size")) {
            if (!(b.segsize = parse_size(av[++i]))) { fprintf(stderr, PROG ": invalid segment size\n"); goto end; }
        } else if (ARG("--block-size")) {
            b.blocksize = (aa_u32)atoi(av[++i]) * 1024;
            if (b.blocksize != 16384 && b.blocksize != 32768 && b.blocksize != 65536) {
                fprintf(stderr, PROG ": block size must be 16, 32 or 64\n"); goto end;
            }
        } else if (ARG("--exclude")) { if ((e = add_rule(av[++i])) != AA_OK) { rc = failed(e); goto end; } }
        else if (ARG("--config")) config = av[++i];
        else if (OPT("--exclude-config")) b.no_config = 1;
        else if (OPT("--short-names")) b.name83 = 1;
        else if (OPT("--no-verify")) b.no_verify = 1;
#endif
        else { fprintf(stderr, PROG ": unknown option %s\n", a); goto end; }
    }
    if (n == 1 && !strcmp(pos[0], "plugins")) { rc = cmd_plugins(); goto end; }
    if (n && !strcmp(pos[0], "plugins")) { fprintf(stderr, PROG ": \"plugins\" takes no names\n"); goto end; }
    if (n < 2) { rc = usage(RC_FAIL); goto end; }
    cmd = pos[0];
    for (i = 1; i < n && i < 3; i++) if (!(pos[i] = full[i - 1] = host_absolute(pos[i]))) goto end;
    if (repname && !(report = host_fopen(repname, "wb"))) { fprintf(stderr, PROG ": cannot write the report\n"); goto end; }
#ifdef _WIN32
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGBREAK, on_signal);        /* Ctrl+Break, closing the window */
#else
    {                                   /* without SA_RESTART: questions end as well */
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_signal;
        sigaction(SIGINT, &sa, 0);
        sigaction(SIGTERM, &sa, 0);
        {                               /* else a hidden password would leave the terminal without echo */
            struct sigaction old;
            if (!sigaction(SIGHUP, 0, &old) && old.sa_handler != SIG_IGN) sigaction(SIGHUP, &sa, 0);    /* nohup */
        }
    }
#endif
#ifndef AA_EXTRACT_ONLY
    if (plugin && method) { fprintf(stderr, PROG ": --plugin and %s exclude each other\n", method); goto end; }
    if ((plugin || level) && strcmp(cmd, "create")) {
        fprintf(stderr, PROG ": %s is only for create; the archive says which plugin it needs\n", plugin ? "--plugin" : "--level");
        goto end;
    }
#endif
    if (!quiet) fputs(PROG " " AA_VERSION " (" AA_DATE ")\n", stderr);
    if (!strcmp(cmd, "list") && n == 2) rc = cmd_list(pos[1]);
    else if (!strcmp(cmd, "verify") && n == 2) rc = cmd_extract(pos[1], &x);
    else if (!strcmp(cmd, "extract") && n >= 3) {
        x.dst = pos[2];
        if (n > 3) {
            char **q = calloc((size_t)(n - 3) * 2, sizeof *q);
            if (!q || !(alt = calloc((size_t)(n - 3), 2))) { free(q); goto end; }
            x.select_alt = alt;
            for (i = 3; i < n; i++) {
                if ((q[x.nselect] = selection(pos[i], 0)) != 0) x.nselect++;
                if (!utf8_not_latin1(pos[i]) && (q[x.nselect] = selection(pos[i], 1)) != 0) alt[x.nselect++] = 1;
            }
            x.select = (const char *const *)q;
        }
        if (metaname) {
            if (!(hfs.meta = host_fopen(metaname, "wb"))) { fprintf(stderr, PROG ": cannot write the metadata file\n"); goto end; }
            fputs("# path\tprotection\tdays minutes ticks\tuid:gid\tcomment\n", hfs.meta);
        }
        rc = cmd_extract(pos[1], &x);
        if (hfs.meta && (ferror(hfs.meta) | fclose(hfs.meta))) { fprintf(stderr, PROG ": metadata file incomplete\n"); rc = RC_FAIL; }
    }
#ifndef AA_EXTRACT_ONLY
    else if (!strcmp(cmd, "create") && n == 3) {
        b.src = pos[1]; b.dst = pos[2];
        if (level && !plugin) { fprintf(stderr, PROG ": --level is only for --plugin\n"); goto end; }
        /* else somebody believes that the backup is encrypted */
        if (passfile && !plugin) { fprintf(stderr, PROG ": --password-file needs --plugin, nothing else encrypts\n"); goto end; }
        if (plugin) {
            if (!plugin_use(&b, plugin, level)) { fprintf(stderr, PROG ": %s\n", plugin_problem()); goto end; }
            if (passfile && !plugin_asks()) { fprintf(stderr, PROG ": plugin %s does not use a password\n", b.codec_param); goto end; }
            if (!quiet) fprintf(stderr, "Note: unpacking needs the plugin %s, on an Amiga or a PC.\n", b.codec_param);
        }
        rc = cmd_create(&b, config);
    }
#endif
    else rc = usage(RC_FAIL);
end:
#ifndef AA_EXTRACT_ONLY
    aa_ignore_free(&rules, &env);
#endif
    for (i = 0; i < x.nselect; i++) free((void *)x.select[i]);
    free((void *)x.select);
    free(alt);
    free(full[0]); free(full[1]);
    if (report && (ferror(report) | fclose(report))) rc = RC_FAIL;
    if (ferror(stdout) | fflush(stdout)) rc = RC_FAIL;
    plugin_free();
    free(plugdir);
    hostfs_free(&hfs);
    free(pos);
    return rc;
}

#ifdef _WIN32
static UINT page;
static void restore_page(void) { if (page) SetConsoleOutputCP(page); }
#endif

int main(int ac, char **av)
{
#ifdef _WIN32
    /* the program works in UTF-8 throughout */
    int i;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &ac);
    if (!w || !(av = calloc((size_t)ac + 1, sizeof *av))) return RC_FAIL;
    for (i = 0; i < ac; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, 0, 0, 0, 0);
        if (!(av[i] = malloc((size_t)n))) return RC_FAIL;
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, av[i], n, 0, 0);
    }
    page = GetConsoleOutputCP();
    atexit(restore_page);
    SetConsoleOutputCP(CP_UTF8);
    return run(ac, av);
#else
    return run(ac, av);
#endif
}
