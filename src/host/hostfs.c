/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * hostfs.c -- struct aa_fs for POSIX and Windows. All paths inside the program
 * are UTF-8. Existing files are never replaced here.
 */
#define _FILE_OFFSET_BITS 64
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "hostfs.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#include <io.h>
#define ISSEP(c) ((c) == '/' || (c) == '\\' || (c) == ':')
#else
#include <dirent.h>
#include <unistd.h>
#include <sys/time.h>
#define ISSEP(c) ((c) == '/')
#endif

/* ---- text ---------------------------------------------------------------- */
void latin1_utf8(char *o, const char *s)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 128) *o++ = (char)c;
        else { *o++ = (char)(0xC0 | c >> 6); *o++ = (char)(0x80 | (c & 63)); }
    }
    *o = 0;
}

/* next character; -1 = not valid UTF-8 */
static long next_char(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    long c = *s++;
    int n = 0, i;
    static const long min[4] = { 0, 0x80, 0x800, 0x10000 };
    if (c >= 0x80) {
        if (c >= 0xC2 && c < 0xE0) { n = 1; c &= 31; }
        else if (c >= 0xE0 && c < 0xF0) { n = 2; c &= 15; }
        else if (c >= 0xF0 && c < 0xF5) { n = 3; c &= 7; }
        else return -1;
        for (i = 0; i < n; i++, s++) {
            if ((*s & 0xC0) != 0x80) return -1;
            c = c << 6 | (*s & 63);
        }
        if (c < min[n] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return -1;
    }
    *p = (const char *)s;
    return c;
}

int utf8_valid(const char *s)
{
    while (*s) if (next_char(&s) < 0) return 0;
    return 1;
}

unsigned long utf8_not_latin1(const char *s)
{
    while (*s) {
        long c = next_char(&s);
        if (c < 0) return 0xFFFD;
        if (c > 255) return (unsigned long)c;
    }
    return 0;
}

/* macOS may hand out decomposed names and finds files under both spellings. Joins
 * letter + accent for everything that ISO-8859-1 has; the result is never longer.
 * Elsewhere the two spellings are different files, so nothing is changed. */
void utf8_compose(char *s)
{
#ifdef __APPLE__
    static const struct { unsigned char mark; const char *base; const unsigned char to[14]; } t[] = {
        { 0x80, "AEIOUaeiou",   { 0xC0,0xC8,0xCC,0xD2,0xD9,0xE0,0xE8,0xEC,0xF2,0xF9 } },
        { 0x81, "AEIOUYaeiouy", { 0xC1,0xC9,0xCD,0xD3,0xDA,0xDD,0xE1,0xE9,0xED,0xF3,0xFA,0xFD } },
        { 0x82, "AEIOUaeiou",   { 0xC2,0xCA,0xCE,0xD4,0xDB,0xE2,0xEA,0xEE,0xF4,0xFB } },
        { 0x83, "ANOano",       { 0xC3,0xD1,0xD5,0xE3,0xF1,0xF5 } },
        { 0x88, "AEIOUaeiouy",  { 0xC4,0xCB,0xCF,0xD6,0xDC,0xE4,0xEB,0xEF,0xF6,0xFC,0xFF } },
        { 0x8A, "Aa",           { 0xC5,0xE5 } },
        { 0xA7, "Cc",           { 0xC7,0xE7 } } };
    unsigned char *r = (unsigned char *)s, *w = r;
    while (*r) {
        size_t i;
        if (r[1] == 0xCC) {
            for (i = 0; i < sizeof t / sizeof *t; i++) {
                const char *b = r[2] == t[i].mark ? strchr(t[i].base, r[0]) : 0;
                if (b) {
                    unsigned char c = t[i].to[b - t[i].base];
                    *w++ = (unsigned char)(0xC0 | c >> 6); *w++ = (unsigned char)(0x80 | (c & 63));
                    r += 3;
                    break;
                }
            }
            if (i < sizeof t / sizeof *t) continue;
        }
        *w++ = *r++;
    }
    *w = 0;
#else
    (void)s;
#endif
}

/* ---- system calls -------------------------------------------------------- */
#ifdef _WIN32
/* Full path without "." and "..": pass it on unchanged. Windows would otherwise cut
 * dots and spaces at the end of names and open devices like AUX, also as "aux.c". */
static wchar_t *verbatim(const wchar_t *a)
{
    int unc = a[0] == '\\' && a[1] == '\\';
    const wchar_t *p;
    wchar_t *b, *o;
    if (unc ? !a[2] || wcschr(L"\\.?", a[2]) != 0 : !iswalpha(a[0]) || a[1] != ':' || a[2] != '\\') return 0;
    for (p = a + 2; *p; p++)
        if (p[-1] == '\\' && *p == '.' && (!p[1] || p[1] == '\\' || (p[1] == '.' && (!p[2] || p[2] == '\\')))) return 0;
    if (!(b = malloc((wcslen(a) + 9) * sizeof *b))) return 0;
    wcscpy(b, unc ? L"\\\\?\\UNC\\" : L"\\\\?\\");
    o = b + wcslen(b);
    for (p = unc ? a + 2 : a; *p; p++) if (*p != '\\' || p[1] != '\\') *o++ = *p;
    if (o[-1] == '\\' && o[-2] != ':') o--;
    *o = 0;
    return b;
}
/* UTF-8 to a wide path with the long path prefix where possible */
static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, 0, 0), m;
    wchar_t *a = malloc((size_t)(n + 1) * sizeof *a), *b, *p;
    if (!a) return 0;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, a, n);
    for (p = a; *p; p++) if (*p == '/') *p = '\\';
    if (!wcsncmp(a, L"\\\\?\\", 4)) return a;
    if ((b = verbatim(a)) != 0) { free(a); return b; }
    /* what counts is the length of the full path, not of the given one */
    m = (int)GetFullPathNameW(a, 0, 0, 0);
    if (m < 240) return a;
    b = malloc((size_t)(m + 8) * sizeof *b);
    if (b) {
        wcscpy(b, L"\\\\?\\");
        GetFullPathNameW(a, (DWORD)m, b + 4, 0);
        if (b[4] == '\\' && b[5] == '\\') {      /* \\server\share becomes \\?\UNC\server\share */
            wmemmove(b + 7, b + 5, wcslen(b + 5) + 1);
            wmemcpy(b + 4, L"UNC", 3);
        }
    }
    free(a);
    return b;
}
#endif

static int err(int write)
{
    switch (errno) {
    case ENOENT: case ENOTDIR: return AA_E_NOTFOUND;
    case EEXIST: return AA_E_EXISTS;
    case ENOMEM: return AA_E_MEMORY;
#ifdef EDQUOT
    case EDQUOT:
#endif
    case ENOSPC: case EFBIG: return AA_E_FULL;
    case ENAMETOOLONG: return AA_E_PATH;
    /* concerns this file or folder only: report it and go on */
    case EACCES: case EPERM: return write ? AA_E_PATH : AA_E_READ;
    }
    return write ? AA_E_WRITE : AA_E_READ;
}

FILE *host_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t *w = wide(path), m[8];
    FILE *f;
    int i;
    if (!w) return 0;
    for (i = 0; mode[i] && i < 7; i++) m[i] = (wchar_t)mode[i];
    m[i] = 0;
    f = _wfopen(w, m);
    free(w);
    return f;
#else
    return fopen(path, mode);
#endif
}

/* date of the Amiga: local time since 1.1.1978 */
static long days_civil(long y, long m, long d)
{
    y -= m <= 2;
    return y * 365 + y / 4 - y / 100 + y / 400 + (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
}
static void to_amiga(time_t t, struct aa_date *d)
{
    struct tm *l = localtime(&t);
    long n = l ? days_civil(l->tm_year + 1900L, l->tm_mon + 1L, l->tm_mday) - days_civil(1978, 1, 1) : 0;
    memset(d, 0, sizeof *d);
    if (!l || n < 0) return;
    d->days = (aa_u32)n;
    d->mins = (aa_u32)(l->tm_hour * 60 + l->tm_min);
    d->ticks = (aa_u32)((l->tm_sec > 59 ? 59 : l->tm_sec) * 50);
}
static time_t from_amiga(const struct aa_date *d)
{
    struct tm t;
    memset(&t, 0, sizeof t);
    if (d->days > 100000u) return (time_t)-1;
    t.tm_year = 78; t.tm_mday = 1 + (int)d->days;
    t.tm_hour = (int)(d->mins / 60 % 24); t.tm_min = (int)(d->mins % 60); t.tm_sec = (int)(d->ticks / 50 % 60);
    t.tm_isdst = -1;
    return mktime(&t);
}

#ifdef _WIN32
/* files and folders, also read-only ones; share everything */
static HANDLE handle(const char *path, DWORD access)
{
    wchar_t *w = wide(path);
    HANDLE h = w ? CreateFileW(w, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, 0) : INVALID_HANDLE_VALUE;
    free(w);
    return h;
}
#endif

static int raw_info(const char *path, struct aa_info *in, aa_u64 *obj)
{
    memset(in, 0, sizeof *in);
    in->enc = AF_ENC_UTF8;
#ifdef _WIN32
    {
        WIN32_FILE_ATTRIBUTE_DATA a;
        ULARGE_INTEGER u;
        wchar_t *w = wide(path);
        BOOL ok = w && GetFileAttributesExW(w, GetFileExInfoStandard, &a);
        DWORD le = ok ? 0 : GetLastError();
        free(w);
        if (!ok) return le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND ? AA_E_NOTFOUND : AA_E_READ;
        /* no reliable way to restore links and junctions: do not follow them */
        in->kind = a.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ? AA_KIND_OTHER :
                   a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? AF_KIND_DIR : AF_KIND_FILE;
        if (in->kind == AF_KIND_FILE && a.dwFileAttributes & FILE_ATTRIBUTE_READONLY) in->prot = 5;
        in->size = (aa_u64)a.nFileSizeHigh << 32 | a.nFileSizeLow;
        u.LowPart = a.ftLastWriteTime.dwLowDateTime; u.HighPart = a.ftLastWriteTime.dwHighDateTime;
        to_amiga((time_t)((long long)(u.QuadPart / 10000000u) - 11644473600LL), &in->date);
        if (obj) {                      /* the file itself: names differ in case and by 8.3 aliases */
            BY_HANDLE_FILE_INFORMATION b;
            HANDLE h = handle(path, 0);
            *obj = 0;
            if (h != INVALID_HANDLE_VALUE) {
                if (GetFileInformationByHandle(h, &b))
                    *obj = ((aa_u64)b.nFileIndexHigh << 32 | b.nFileIndexLow) ^ (aa_u64)b.dwVolumeSerialNumber << 32;
                CloseHandle(h);
            }
        }
    }
#else
    {
        struct stat s;
        if (lstat(path, &s)) return err(0);
        in->kind = S_ISREG(s.st_mode) ? AF_KIND_FILE : S_ISDIR(s.st_mode) ? AF_KIND_DIR :
                   S_ISLNK(s.st_mode) ? AF_KIND_LINK : AA_KIND_OTHER;
        in->size = in->kind == AF_KIND_FILE ? (aa_u64)s.st_size : 0;
        to_amiga(s.st_mtime, &in->date);
        if (in->kind != AF_KIND_LINK) { in->has_mode = 1; in->mode = (aa_u16)(s.st_mode & 0777); }
        /* read-only here: not writeable, not deletable on the Amiga (set bit = forbidden) */
        if (in->kind == AF_KIND_FILE && !(s.st_mode & 0200)) in->prot = 5;
        if (obj) *obj = (aa_u64)s.st_dev << 48 ^ (aa_u64)s.st_ino;
    }
#endif
    return AA_OK;
}

/* Files restored in this run. "Readme" and "README" of an archive are the same
 * file on many systems; the second must not replace the first. */
static size_t slot(struct hostfs *c, aa_u64 o)
{
    size_t i = (size_t)(o * 0x9E3779B97F4A7C15ull >> 20) & (c->capseen - 1);
    while (c->seen[i] && c->seen[i] != o) i = (i + 1) & (c->capseen - 1);
    return i;
}
static int is_seen(struct hostfs *c, aa_u64 o) { return o && c->capseen && c->seen[slot(c, o)] == o; }
static void add_seen(struct hostfs *c, aa_u64 o)
{
    size_t i;
    if (!o) return;
    if (c->nseen * 2 >= c->capseen) {
        aa_u64 *old = c->seen;
        size_t n = c->capseen;
        aa_u64 *q = calloc(n ? n * 2 : 1024, sizeof *q);
        if (!q) return;
        c->seen = q; c->capseen = n ? n * 2 : 1024;
        for (i = 0; i < n; i++) if (old[i]) q[slot(c, old[i])] = old[i];
        free(old);
    }
    i = slot(c, o);
    if (!c->seen[i]) { c->seen[i] = o; c->nseen++; }
}

/* ---- names ---------------------------------------------------------------- */
static int reserved(const char *s, size_t n)
{
    static const char *const t[] = { "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "COM", "LPT" };
    char b[8];
    size_t i, k;
    for (k = 0; k < n && s[k] != '.'; k++) ;
    while (k && s[k - 1] == ' ') k--;
    if (k > 7) return 0;
    for (i = 0; i < k; i++) b[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    b[i] = 0;
    for (k = 0; k < 8; k++) {
        if (!strcmp(b, t[k])) return k < 6;
        if (k >= 6 && !strncmp(b, t[k], 3) && (!strcmp(b + 3, "\xC2\xB9") || !strcmp(b + 3, "\xC2\xB2") || !strcmp(b + 3, "\xC2\xB3"))) return 1;
        if (k >= 6 && !strncmp(b, t[k], 3) && b[3] >= '0' && b[3] <= '9' && !b[4]) return 1;
    }
    return 0;
}

/* Appends rel to out, part by part, with characters and names replaced that
 * Windows does not allow. A changed part gets a checksum of the original name,
 * so different names stay different. */
static int windows_path(char *out, size_t cap, const char *rel)
{
    size_t o = strlen(out);
    while (*rel) {
        size_t n = strcspn(rel, "/"), i;
        int bad = reserved(rel, n) || (n && (rel[n - 1] == '.' || rel[n - 1] == ' '));
        if (o + n + 12 >= cap) return AA_E_PATH;
        for (i = 0; i < n; i++) {
            char c = rel[i];
            if (strchr("<>:\"\\|?*", c)) { c = '_'; bad = 1; }
            out[o + i] = c;
        }
        if (bad) {
            while (i > 1 && (out[o + i - 1] == '.' || out[o + i - 1] == ' ')) i--;
            if (reserved(rel, n)) { memmove(out + o + 1, out + o, i); out[o] = '_'; i++; }
            i += (size_t)sprintf(out + o + i, "~%08lX", (unsigned long)aa_crc32(0, rel, (long)n));
        }
        o += i; rel += n;
        if (*rel) { out[o++] = '/'; rel++; }
        out[o] = 0;
    }
    return AA_OK;
}

static int h_join(void *v, char *out, long cap, const char *base, const char *rel, int enc)
{
    struct hostfs *c = v;
    size_t n = strlen(base), room = (size_t)cap;
    char u[2 * AF_PATHMAX + 40];
    if (strlen(rel) >= AF_PATHMAX + 16) return AA_E_PATH;
    if (enc == AF_ENC_AMIGA) latin1_utf8(u, rel); else strcpy(u, rel);
    if (n + 2 >= room) return AA_E_PATH;
    memcpy(out, base, n + 1);
    if (!*rel) return AA_OK;
    if (n && !ISSEP(out[n - 1])) { out[n++] = '/'; out[n] = 0; }
    if (c->windows_names) {
        int e = windows_path(out, room, u);
        const char *a = strrchr(u, '/'), *b = strrchr(out, '/');
        a = a ? a + 1 : u; b = b ? b + 1 : out;
        if (!e && strcmp(a, b)) {       /* remember until it is really created */
            free(c->mapfrom); free(c->mapto);
            c->mapfrom = malloc(strlen(u) + 1); c->mapto = malloc(strlen(out) + 1);
            if (!c->mapfrom || !c->mapto) return AA_E_MEMORY;
            strcpy(c->mapfrom, u); strcpy(c->mapto, out);
        }
        return e;
    }
    if (n + strlen(u) >= room) return AA_E_PATH;
    strcpy(out + n, u);
    return AA_OK;
}

/* ---- folders -------------------------------------------------------------- */
struct dirh { char *path; char **names; size_t n, i; };

static int cmpname(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void dir_free(struct dirh *d)
{
    size_t i;
    for (i = 0; i < d->n; i++) free(d->names[i]);
    free(d->names); free(d->path); free(d);
}
static int dir_add(struct dirh *d, const char *name)
{
    char **q, *s;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return AA_OK;
    if (d->n % 64 == 0) {
        if (!(q = realloc(d->names, (d->n + 64) * sizeof *q))) return AA_E_MEMORY;
        d->names = q;
    }
    if (!(s = malloc(strlen(name) + 1))) return AA_E_MEMORY;
    strcpy(s, name);
    d->names[d->n++] = s;
    return AA_OK;
}

/* reads the whole folder and sorts it: same order on every system */
static int h_dir_open(void *v, const char *path, void **h)
{
    struct dirh *d = calloc(1, sizeof *d);
    int e = AA_OK;
    (void)v;
    if (!d || !(d->path = malloc(strlen(path) + 1))) { free(d); return AA_E_MEMORY; }
    strcpy(d->path, path);
#ifdef _WIN32
    {
        WIN32_FIND_DATAW f;
        HANDLE x;
        char u[1024], *pat = malloc(strlen(path) + 3);
        wchar_t *w;
        if (!pat) { dir_free(d); return AA_E_MEMORY; }
        strcpy(pat, path); strcat(pat, *path && ISSEP(path[strlen(path) - 1]) ? "*" : "/*");
        w = wide(pat); free(pat);
        x = w ? FindFirstFileW(w, &f) : INVALID_HANDLE_VALUE;
        free(w);
        if (x == INVALID_HANDLE_VALUE) e = GetLastError() == ERROR_PATH_NOT_FOUND ? AA_E_NOTFOUND : AA_E_READ;
        else {
            do e = WideCharToMultiByte(CP_UTF8, 0, f.cFileName, -1, u, sizeof u, 0, 0) ? dir_add(d, u) : AA_E_READ;
            while (!e && FindNextFileW(x, &f));
            if (!e && GetLastError() != ERROR_NO_MORE_FILES) e = AA_E_READ;
            FindClose(x);
        }
    }
#else
    {
        DIR *x = opendir(path);
        struct dirent *n;
        if (!x) e = err(0);
        else {
            for (errno = 0; !e && (n = readdir(x)) != 0; errno = 0) e = dir_add(d, n->d_name);
            if (!e && errno) e = AA_E_READ;
            closedir(x);
        }
    }
#endif
    if (e) { dir_free(d); return e; }
    if (d->n) qsort(d->names, d->n, sizeof *d->names, cmpname);
    *h = d;
    return AA_OK;
}
static int h_dir_next(void *v, void *hv, char *name, struct aa_info *in)
{
    struct dirh *d = hv;
    char *p, *s;
    int e;
    (void)v;
    while (d->i < d->n) {
        s = d->names[d->i++];
        if (!(p = malloc(strlen(d->path) + strlen(s) + 2))) return AA_E_MEMORY;
        strcpy(p, d->path);
        if (*p && !ISSEP(p[strlen(p) - 1])) strcat(p, "/");
        strcat(p, s);
        e = raw_info(p, in, 0);
        free(p);
#ifndef _WIN32      /* there it may also be a name that cannot be used: report it */
        if (e == AA_E_NOTFOUND) continue;       /* deleted meanwhile */
#endif
        if (e) in->kind = AA_KIND_OTHER;
        in->enc = AF_ENC_UTF8;
        /* names that are not UTF-8 cannot be stored as such; a control
         * character makes the core report and skip them */
        if (strlen(s) > 255) { memcpy(name, s, 250); strcpy(name + 250, "\001"); }
        else {
            strcpy(name, s);
            if (!utf8_valid(name)) name[0] = '\001'; else utf8_compose(name);
        }
        return 1;
    }
    return 0;
}
static void h_dir_close(void *v, void *h) { (void)v; dir_free(h); }

/* ---- files ---------------------------------------------------------------- */
static int h_open(void *v, const char *path, int create, void **h)
{
    FILE *f;
    int fd;
    (void)v;
#ifdef _WIN32
    wchar_t *w = wide(path);
    if (!w) return AA_E_MEMORY;
    fd = _wopen(w, create ? _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY : _O_RDONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    free(w);
    if (fd < 0) return err(create);
    f = _fdopen(fd, create ? "wb" : "rb");
#else
    struct stat s;
    fd = open(path, create ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY | O_NONBLOCK, 0666);
    if (fd < 0) return err(create);
    if (fstat(fd, &s) || !S_ISREG(s.st_mode)) { close(fd); return AA_E_READ; }
    f = fdopen(fd, create ? "wb" : "rb");
#endif
    if (!f) return AA_E_MEMORY;
    *h = f;
    return AA_OK;
}
static long h_read(void *v, void *h, void *b, long n)
{
    size_t k;
    (void)v;
    errno = 0;
    k = fread(b, 1, (size_t)n, h);
    if (!k && ferror((FILE *)h)) { clearerr(h); return AA_E_READ; }
    return (long)k;
}
static long h_write(void *v, void *h, const void *b, long n)
{
    (void)v;
    errno = 0;
    return fwrite(b, 1, (size_t)n, h) == (size_t)n ? n : err(1);
}
static int h_seek(void *v, void *h, aa_u64 pos)
{
    (void)v;
#ifdef _WIN32
    return _fseeki64(h, (long long)pos, SEEK_SET) ? AA_E_READ : AA_OK;
#else
    return fseeko(h, (off_t)pos, SEEK_SET) ? AA_E_READ : AA_OK;
#endif
}
static int h_close(void *v, void *h) { (void)v; errno = 0; return fclose(h) ? err(1) : AA_OK; }

static int h_info(void *v, const char *path, struct aa_info *in)
{
    aa_u64 obj = 0;
    int e = raw_info(path, in, &obj);
    if (!e && in->kind == AF_KIND_FILE && is_seen(v, obj)) in->kind = AA_KIND_OTHER;
    return e;
}
static void tell_renamed(struct hostfs *c, const char *path)
{
    if (c && c->renamed && c->mapto && !strcmp(c->mapto, path)) c->renamed(c->mapfrom, path);
}
static int h_mkdir(void *v, const char *path)
{
#ifdef _WIN32
    { wchar_t *w = wide(path); int r = w ? _wmkdir(w) : -1; free(w); if (r) return err(1); }
#else
    if (mkdir(path, 0777)) return err(1);
#endif
    tell_renamed(v, path);
    return AA_OK;
}
static int h_rename(void *v, const char *a, const char *b)
{
    struct aa_info in;
    aa_u64 obj = 0;
    int e = raw_info(b, &in, 0);
    if (e != AA_E_NOTFOUND) return e ? e : AA_E_EXISTS;
#ifdef _WIN32
    { wchar_t *x = wide(a), *y = wide(b); int r = x && y ? _wrename(x, y) : -1; free(x); free(y); if (r) return err(1); }
#else
    if (rename(a, b)) return err(1);
#endif
    if (!raw_info(b, &in, &obj)) add_seen(v, obj);
    tell_renamed(v, b);
    return AA_OK;
}
static int h_remove(void *v, const char *path)
{
    (void)v;
#ifdef _WIN32
    { wchar_t *w = wide(path); int r = w ? _wremove(w) : -1; free(w); return r ? err(1) : AA_OK; }
#else
    return unlink(path) ? err(1) : AA_OK;
#endif
}

/* tab separated, Amiga text as UTF-8, control characters as \xx */
static void put_text(FILE *f, const char *s)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 32 || c == '\\' || c == 127) fprintf(f, "\\%02X", c); else fputc(c, f);
    }
}
static int h_set_info(void *v, const char *path, const struct aa_info *in, int what)
{
    struct hostfs *c = v;
    int e = AA_OK;
    if (c->meta && what & (AA_SET_COMMENT | AA_SET_DATE)) {
        char u[2 * AF_COMMENTMAX + 2];
        const char *rel = strlen(path) > c->rootlen ? path + c->rootlen : path;
        while (ISSEP(*rel)) rel++;
        put_text(c->meta, rel);
        if (what & AA_SET_PROT) fprintf(c->meta, "\t%08lX", (unsigned long)in->prot); else fputs("\t-", c->meta);
        if (what & AA_SET_DATE) fprintf(c->meta, "\t%lu %lu %lu", (unsigned long)in->date.days, (unsigned long)in->date.mins, (unsigned long)in->date.ticks);
        else fputs("\t-", c->meta);
        if (in->has_owner) fprintf(c->meta, "\t%u:%u", in->uid, in->gid); else fputs("\t-", c->meta);
        fputc('\t', c->meta);
        latin1_utf8(u, in->comment);
        put_text(c->meta, u);
        fputc('\n', c->meta);
    }
    if (what & AA_SET_DATE) {
        time_t t = from_amiga(&in->date);
        if (t == (time_t)-1) e = AA_E_WRITE;
        else
#ifdef _WIN32
        {
            HANDLE h = handle(path, FILE_WRITE_ATTRIBUTES);
            ULARGE_INTEGER u;
            FILETIME f;
            u.QuadPart = (ULONGLONG)((long long)t + 11644473600LL) * 10000000u;
            f.dwLowDateTime = u.LowPart; f.dwHighDateTime = u.HighPart;
            if (h == INVALID_HANDLE_VALUE || !SetFileTime(h, 0, &f, &f)) e = AA_E_WRITE;
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
#else
        {
            struct timeval u[2];
            u[0].tv_sec = u[1].tv_sec = t; u[0].tv_usec = u[1].tv_usec = 0;
            if (utimes(path, u)) e = AA_E_WRITE;
        }
#endif
    }
    /* Last, as on the Amiga. Without Unix permissions in the archive only "not
     * writeable" is taken over; nothing ever becomes unreadable for the owner. */
    if (what & AA_SET_PROT) {
#ifdef _WIN32
        wchar_t *w = wide(path);
        if (in->kind != AF_KIND_DIR && (!w || _wchmod(w, in->prot & 4 ? _S_IREAD : _S_IREAD | _S_IWRITE))) e = AA_E_WRITE;
        free(w);
#else
        struct stat s;
        mode_t m;
        if (lstat(path, &s) || S_ISLNK(s.st_mode)) return AA_E_WRITE;
        if (in->has_mode) m = (mode_t)(in->mode & 0777) | (in->kind == AF_KIND_DIR ? 0500 : 0400);
        else if (in->kind == AF_KIND_DIR) return e;
        else m = in->prot & 4 ? (s.st_mode & 0555) : (s.st_mode & 0777) | 0200;
        if (chmod(path, m)) e = AA_E_WRITE;
#endif
    }
    return e;
}
static int h_readlink(void *v, const char *path, char *b, long cap)
{
    (void)v;
#ifdef _WIN32
    (void)path; (void)b; (void)cap;
    return AA_E_UNSUPPORTED;
#else
    { ssize_t n = readlink(path, b, (size_t)cap); if (n < 0 || n >= cap) return AA_E_READ; b[n] = 0; return (int)n; }
#endif
}
/* Amiga link targets mean nothing here and links are a risk: never created */
static int h_makelink(void *v, const char *p, const char *t) { (void)v; (void)p; (void)t; return AA_E_UNSUPPORTED; }

static int h_same(void *v, const char *a, const char *b)
{
    (void)v;
#ifdef _WIN32
    {
        /* the folders themselves: names differ in case, by 8.3 aliases and junctions */
        const char *path[2];
        BY_HANDLE_FILE_INFORMATION i[2];
        wchar_t *x, *y, p[4096], q[4096];
        int k, r, known = 0;
        DWORD np, nq;
        size_t n;
        path[0] = a; path[1] = b;
        for (k = 0; k < 2; k++) {
            wchar_t *w = wide(path[k]);
            HANDLE h = w ? CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING,
                                       FILE_FLAG_BACKUP_SEMANTICS, 0) : INVALID_HANDLE_VALUE;
            free(w);
            if (h == INVALID_HANDLE_VALUE) continue;
            if (GetFileInformationByHandle(h, &i[k]) && (i[k].nFileIndexHigh || i[k].nFileIndexLow)) known++;
            CloseHandle(h);
        }
        if (known == 2) return i[0].dwVolumeSerialNumber == i[1].dwVolumeSerialNumber &&
                               i[0].nFileIndexHigh == i[1].nFileIndexHigh && i[0].nFileIndexLow == i[1].nFileIndexLow;
        /* file systems without such numbers */
        x = wide(a); y = wide(b);
        np = x ? GetFullPathNameW(x, 4096, p, 0) : 0;
        nq = y ? GetFullPathNameW(y, 4096, q, 0) : 0;
        r = np && nq && np < 4096 && nq < 4096;
        free(x); free(y);
        if (!r) return 0;
        n = wcslen(p); while (n > 3 && p[n - 1] == '\\') p[--n] = 0;
        n = wcslen(q); while (n > 3 && q[n - 1] == '\\') q[--n] = 0;
        return CompareStringOrdinal(p, -1, q, -1, TRUE) == CSTR_EQUAL;
    }
#else
    { struct stat s, t; return !stat(a, &s) && !stat(b, &t) && s.st_dev == t.st_dev && s.st_ino == t.st_ino; }
#endif
}

/* ---- helpers --------------------------------------------------------------- */
int host_isdir(const char *path)
{
#ifdef _WIN32
    wchar_t *w = wide(path);
    DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_DIRECTORY;
#else
    struct stat s;
    return !stat(path, &s) && S_ISDIR(s.st_mode);
#endif
}
int host_mkdirs(const char *path)
{
    char *p = malloc(strlen(path) + 1), *s;
    int e = AA_OK;
    if (!p) return AA_E_MEMORY;
    strcpy(p, path);
    s = p + 1;
#ifdef _WIN32
    if (host_isdir(p)) { free(p); return AA_OK; }
    if (ISSEP(p[0]) && ISSEP(p[1])) {           /* \\server\share cannot be created */
        int k;
        for (s = p + 2, k = 0; *s && k < 2; s++) if (ISSEP(*s)) k++;
        if (!*s) { free(p); return AA_E_NOTFOUND; }
    }
    else if (p[0] && p[1] == ':') s = p + 2;    /* C: is not a folder name */
#endif
    for (; *p && !e; s++) {
        char c = *s;
        if (c && !ISSEP(c)) continue;
        *s = 0;
        if (!host_isdir(p) && s[-1] != ':') e = h_mkdir(0, p);
        *s = c;
        if (!c) break;
    }
    free(p);
    return e;
}
/* C:name depends on the current folder of the drive: make it a full path */
char *host_absolute(const char *path)
{
    char *o;
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, 0, 0), m;
    wchar_t *a = malloc((size_t)(n + 1) * sizeof *a), *b;
    if (!a) return 0;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, a, n);
    m = *path ? (int)GetFullPathNameW(a, 0, 0, 0) : 0;
    if (m && (b = malloc((size_t)(m + 1) * sizeof *b)) != 0) {
        GetFullPathNameW(a, (DWORD)m, b, 0);
        free(a);
        n = WideCharToMultiByte(CP_UTF8, 0, b, -1, 0, 0, 0, 0);
        if ((o = malloc((size_t)n + 1)) != 0) WideCharToMultiByte(CP_UTF8, 0, b, -1, o, n, 0, 0);
        free(b);
        return o;
    }
    free(a);
#endif
    if ((o = malloc(strlen(path) + 1)) != 0) strcpy(o, path);
    return o;
}
void host_dirname(char *out, const char *path, size_t cap)
{
    size_t n = strlen(path);
    while (n && !ISSEP(path[n - 1])) n--;
    if (!n || n + 1 > cap) { strcpy(out, "."); return; }
    memcpy(out, path, n); out[n] = 0;
}

void hostfs_init(struct aa_fs *fs, struct hostfs *h)
{
    static const struct aa_fs t = { 0, h_join, h_dir_open, h_dir_next, h_dir_close, h_open, h_read, h_write,
        h_seek, h_close, h_info, h_mkdir, h_rename, h_remove, h_set_info, h_readlink, h_makelink, h_same, 0 };
    memset(h, 0, sizeof *h);
#ifdef _WIN32
    h->windows_names = 1;
#endif
    *fs = t;
    fs->ctx = h;
}
void hostfs_free(struct hostfs *h) { free(h->mapfrom); free(h->mapto); h->mapfrom = h->mapto = 0; free(h->seen); h->seen = 0; h->nseen = h->capseen = 0; }
