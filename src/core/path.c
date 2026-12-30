/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * path.c -- checking and comparing archive paths, exclusion rules.
 */
#include "core.h"

/* docs/archive-format.md, sections 9 and 10 */
int aa_path_ok(const char *p, long len)
{
    long i, start = 0;
    int depth = 1;
    if (len < 1 || len > AF_PATHMAX) return 0;
    for (i = 0; i <= len; i++) {
        aa_u8 c = i < len ? (aa_u8)p[i] : '/';
        if (c == '/') {
            long n = i - start;
            if (n < 1 || n > AF_NAMEMAX) return 0;
            if (p[start] == '.' && (n == 1 || (n == 2 && p[start + 1] == '.'))) return 0;
            if (i < len && ++depth > AF_DEPTHMAX) return 0;
            start = i + 1;
        } else if (c < 32 || c == 127 || c == ':') return 0;
    }
    return 1;
}

int aa_fold(int c, int enc)
{
    c &= 255;
    if (c >= 'a' && c <= 'z') return c - 32;
    if (enc == AF_ENC_AMIGA && c >= 0xE0 && c != 0xF7 && c != 0xFF) return c - 32;
    return c;
}

int aa_path_equal(const char *a, const char *b, int enc)
{
    while (*a && aa_fold(*a, enc) == aa_fold(*b, enc)) { a++; b++; }
    return !*a && !*b;
}

int aa_path_under(const char *p, const char *sel, int enc)
{
    while (*sel && aa_fold(*p, enc) == aa_fold(*sel, enc)) { p++; sel++; }
    return !*sel && (!*p || *p == '/');
}

/* ---- exclusion rules (syntax: docs/PLAN.md, amiarca.cfg) ---------------- */
void aa_ignore_init(struct aa_ignore *ig) { ig->first = ig->last = 0; }

int aa_ignore_line(struct aa_ignore *ig, struct aa_env *env, const char *s, long n)
{
    struct aa_rule *r;
    int neg = 0, dir = 0, anch = 0;
    long i;
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n')) n--;
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t') && !(n > 1 && s[n - 2] == '\\')) n--;
    if (!n || *s == '#') return AA_OK;
    if (*s == '!') { neg = 1; s++; n--; }
    if (n > 0 && s[n - 1] == '/') { dir = 1; n--; }
    if (n > 0 && *s == '/') { anch = 1; s++; n--; }
    if (!n) return AA_OK;
    if (n > AF_PATHMAX) return AA_E_LIMIT;
    for (i = 0; i < n; i++) if (s[i] == '/') anch = 1;      /* as in Git */
    r = env->alloc(env->ctx, (long)sizeof *r + n);
    if (!r) return AA_E_MEMORY;
    r->next = 0; r->negate = (aa_u8)neg; r->dironly = (aa_u8)dir; r->anchored = (aa_u8)anch;
    r->size = (long)sizeof *r + n;
    memcpy(r->pat, s, (size_t)n); r->pat[n] = 0;
    if (ig->last) ig->last->next = r; else ig->first = r;
    ig->last = r;
    return AA_OK;
}

int aa_ignore_load(struct aa_ignore *ig, struct aa_env *env, struct aa_fs *fs, const char *path)
{
    enum { BUF = AF_PATHMAX + 8 };
    char *b;
    void *h;
    long n, fill = 0, i, start;
    int e = fs->open(fs->ctx, path, 0, &h);
    if (e) return e;
    b = env->alloc(env->ctx, BUF);
    if (!b) { fs->close(fs->ctx, h); return AA_E_MEMORY; }
    while (e == AA_OK) {
        n = fs->read(fs->ctx, h, b + fill, BUF - fill);
        if (n < 0) { e = (int)n; break; }
        fill += n;
        for (start = i = 0; i < fill && e == AA_OK; i++)
            if (b[i] == '\n') { e = aa_ignore_line(ig, env, b + start, i - start); start = i + 1; }
        if (e) break;
        if (n == 0) { e = aa_ignore_line(ig, env, b + start, fill - start); break; }
        fill -= start;
        memmove(b, b + start, (size_t)fill);
        if (fill == BUF) e = AA_E_LIMIT;                    /* line too long */
    }
    env->free(env->ctx, b, BUF);
    fs->close(fs->ctx, h);
    return e;
}

/* '*' any number, '?' one character, both without '/'; '\' escapes.
 * No recursion: only the last star has to remember where it was. */
static int glob(const char *p, const char *s, int enc)
{
    const char *star = 0, *ss = 0;
    for (;;) {
        if (*p == '*') { star = ++p; ss = s; continue; }
        if (*s) {
            const char *q = p;
            if (*q == '\\' && q[1]) q++;
            if ((*p == '?' && *s != '/') || (*p && *p != '?' && aa_fold(*q, enc) == aa_fold(*s, enc))) {
                p = q + 1; s++;
                /* '?' is one character, not one byte */
                if (p[-1] == '?' && q == p - 1 && enc == AF_ENC_UTF8 && (s[-1] & 0xC0) == 0xC0) while ((*s & 0xC0) == 0x80) s++;
                continue;
            }
        } else if (!*p) return 1;
        /* back to the last star; it must not swallow a '/' */
        if (!star || !*ss || *ss == '/') return 0;
        s = ++ss; p = star;
    }
}

int aa_ignore_match(const struct aa_ignore *ig, const char *path, int isdir, int enc)
{
    const struct aa_rule *r;
    const char *base = path, *q;
    int hit = 0;
    if (!ig) return 0;
    for (q = path; *q; q++) if (*q == '/') base = q + 1;
    for (r = ig->first; r; r = r->next) {
        if (r->negate == !hit) continue;        /* would not change anything */
        if (r->dironly && !isdir) continue;
        if (glob(r->pat, r->anchored ? path : base, enc)) hit = !r->negate;
    }
    return hit;
}

void aa_ignore_free(struct aa_ignore *ig, struct aa_env *env)
{
    while (ig->first) {
        struct aa_rule *r = ig->first;
        ig->first = r->next;
        env->free(env->ctx, r, r->size);
    }
    ig->last = 0;
}
