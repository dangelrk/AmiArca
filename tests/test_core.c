/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * test_core.c -- tests of the archive core. Runs on the host and (smaller) on
 * the 68000 in the emulator.
 *   test_core               all tests
 *   test_core dump FOLDER   write archives for the Python reader
 *   test_core load LIST     read archives written by Python
 */
#include "memfs.h"
#include "core.h"
#include "lz4.h"
#include "arca.h"

/* on 1 MB source, archive and result are in memory at the same time */
#ifdef AMIGA
#define SMALL 1
#define BIG 9000
unsigned long __stack = 20000;      /* used by the vbcc startup code */
#else
#define SMALL 0
#define BIG 24000
#endif

static long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { if (fails++ < 15) printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
static aa_u32 seed = 1;
static unsigned rnd(void) { seed = seed * 1103515245u + 12345u; return (seed >> 16) & 0x7fff; }
static aa_u32 rnd32(void) { return (aa_u32)rnd() << 15 ^ rnd(); }
static aa_u8 *scratch;

static void pattern(aa_u8 *p, long n, int k)
{
    long i;
    for (i = 0; i < n; i++)
        p[i] = (aa_u8)(k == 0 ? 0 : k == 1 ? rnd() : k == 2 ? (unsigned)"abcabd"[rnd() % 6] : k == 3 ? (unsigned)(i & 7) :
               k == 4 ? (rnd() % 40 ? (i > 300 ? p[i - 299] : (unsigned)i) : rnd()) : ((i / 700) & 1 ? rnd() : 7u));
}

/* ---- building blocks ---------------------------------------------------- */
static void t_crc(void)
{
    aa_u32 a; int i, o;
    CHECK(aa_crc32(0, "123456789", 9) == 0xCBF43926u);
    pattern(scratch, 70000, 1);
    a = aa_crc32(0, scratch, 70000);
    CHECK(aa_crc32(aa_crc32(0, scratch, 33333), scratch + 33333, 70000 - 33333) == a);
    for (o = 0; o < 4; o++) for (i = 0; i < 9; i++) {
        aa_u32 c = 0; int k;
        for (k = 0; k < i; k++) c = aa_crc32(c, scratch + o + k, 1);
        CHECK(c == aa_crc32(0, scratch + o, i));
    }
}

static void t_codec(void)
{
    static const long big[] = { 255, 270, 1000, 16384, 65535, 65536 };
    enum { G = 16 };
    aa_u8 *a = scratch, *c = malloc(65536 + 2 * G), *d = malloc(65536 + 2 * G), *e = malloc(65536 + 2 * G);
    void *w = malloc((size_t)AA_LZ4_HCWORK(65536L));
    int s, k, lv, b;
    const struct aa_codec *z = aa_codec_find(AF_LZ4);
    for (s = 0; s < 46; s++) for (k = 0; k < 6; k++) for (lv = 0; lv < 2; lv++) {
        long n = s < 40 ? s + 1 : big[s - 40], r, i;
        pattern(a, n, k);
        memset(c, 0xA5, 65536 + 2 * G);
        r = z->pack(a, n, c + G, n - 1, w, lv, 0);
        for (i = 0; i < G; i++) if (c[i] != 0xA5 || c[G + n - 1 + i] != 0xA5) { CHECK(!"pack overruns"); break; }
#ifdef AMIGA
        if (!lv) CHECK(aa_lz4_pack_c(a, n, e, n - 1, w) == r && !memcmp(e, c + G, (size_t)r));
#endif
        if (!r) { CHECK(k != 0 || n < 20); continue; }
        for (b = 0; b < (SMALL ? 4 : 40); b++) {
            long cut = r, u;
            memcpy(e, c + G, (size_t)r);
            if (b) for (i = 0; i < b % 4 + 1; i++) e[rnd32() % (aa_u32)r] = (aa_u8)rnd();
            if (b % 5 == 4) cut = 1 + (long)(rnd32() % (aa_u32)r);
            memset(d, 0xA5, 65536 + 2 * G);
            u = z->unpack(e, cut, d + G, n, 0);
            if (!b) CHECK(u == n && !memcmp(a, d + G, (size_t)n));
            for (i = 0; i < G; i++) if (d[i] != 0xA5 || d[G + n + i] != 0xA5) { CHECK(!"unpack overruns"); break; }
        }
    }
    free(c); free(d); free(e); free(w);
}

/* The packed bytes must be the same everywhere: C on the PC, assembler on the 68000. */
static void t_arca(void)
{
    static const long big[] = { 255, 1000, 16384, 65535, 65536 };
    static const aa_u32 want[2] = { 0x9BCA1067u, 0xCBA8AB84u };
    enum { G = 16 };
    aa_u8 *a = scratch, *c = malloc(65536 + 2 * G), *d = malloc(65536 + 2 * G), *e = malloc(65536);
    long ws = aa_arca_work(65536) , wu = ARCA_UNWORK;
    void *w = malloc((size_t)ws), *u = malloc((size_t)wu);
    aa_u32 crc[2] = { 0, 0 };
    int s, k, lv, b, i;
    CHECK(c && d && e && w && u);
    if (!c || !d || !e || !w || !u) return;
    seed = 5;
    for (s = 0; s < 45; s++) for (k = 0; k < 6; k++) {
        long n = s < 40 ? s + 1 : big[s - 40], r, cut, z;
        pattern(a, n, k);
        for (lv = 0; lv < 3; lv++) {
            int part = s >= 43;
            if (SMALL && part && (k == 1 || lv == 1)) continue;
            memset(c, 0xA5, 65536 + 2 * G); memset(w, 0x5A, (size_t)ws);
            r = aa_arca_pack(a, n, c + G, n - 1, w, lv);
            for (i = 0; i < G; i++) if (c[i] != 0xA5 || c[G + n - 1 + i] != 0xA5) { CHECK(!"pack overruns"); break; }
            CHECK(r >= 0 && r < n);
            if (!r) { CHECK(k == 1 || n < 20000); continue; }
            if (!part) crc[0] = aa_crc32(crc[0], c + G, r);
            else if (k != 1 && lv != 1) crc[1] = aa_crc32(crc[1], c + G, r);
            memcpy(e, c + G, (size_t)r);
            CHECK(aa_arca_pack(a, n, c + G, r, w, lv) == r);           /* exactly enough room, one too few */
            CHECK(aa_arca_pack(a, n, c + G, r - 1, w, lv) == 0);
            memcpy(c + G, e, (size_t)r);
            for (b = 0; b < (SMALL ? 3 : 60); b++) {
                aa_u32 keep = seed;
                memcpy(e, c + G, (size_t)r); cut = r;
                seed = keep ^ (aa_u32)(b * 77777);
                if (b) for (i = 0; i < b % 3 + 1; i++) e[rnd32() % (aa_u32)(b & 1 && r > 60 ? 60 : r)] ^= (aa_u8)(1 << rnd() % 8);
                if (b % 5 == 4) cut = 1 + (long)(rnd32() % (aa_u32)r);
                memset(d, 0xA5, 65536 + 2 * G);
                z = aa_arca_unpack(e, cut, d + G, n, u);
                if (!b) CHECK(z == n && !memcmp(a, d + G, (size_t)n));
                CHECK(z <= n);
                for (i = 0; i < G; i++) if (d[i] != 0xA5 || d[G + n + i] != 0xA5) { CHECK(!"unpack overruns"); break; }
                seed = keep;
            }
            c[G + 57] = 1;              /* marks a later extension */
            CHECK(aa_arca_unpack(c + G, r, d + G, n, u) == AA_UNPACK_OTHER);
        }
    }
    CHECK(crc[0] == want[0]); CHECK(crc[1] == want[1]);
    if (crc[0] != want[0] || crc[1] != want[1]) printf("  arca: 0x%08Xu, 0x%08Xu\n", (unsigned)crc[0], (unsigned)crc[1]);
    CHECK(aa_arca_pack(a, 65537, c, 65536, w, 0) == 0 && aa_arca_unpack(c, 100, d, 65537, u) == -1);
    free(c); free(d); free(e); free(w); free(u);
}

static void t_path(void)
{
    static const char *bad[] = { "", "/a", "a/", "a//b", "..", "a/../b", ".", "a/.", "DH0:x", "a\nb", "a\177" };
    char l[2200]; int i;
    for (i = 0; i < 11; i++) CHECK(!aa_path_ok(bad[i], (long)strlen(bad[i])));
    CHECK(aa_path_ok("a", 1)); CHECK(aa_path_ok("...", 3)); CHECK(aa_path_ok("a/b.c/\344", 7));
    CHECK(!aa_path_ok("a\0b", 3));
    memset(l, 'x', sizeof l);
    CHECK(aa_path_ok(l, 255)); CHECK(!aa_path_ok(l, 256));
    for (i = 0; i < 2200; i++) l[i] = i & 1 ? '/' : 'x';
    CHECK(aa_path_ok(l, 255)); CHECK(!aa_path_ok(l, 257));
    for (i = 0; i < 2200; i++) l[i] = i % 200 == 199 ? '/' : 'x';
    CHECK(aa_path_ok(l, 2048)); CHECK(!aa_path_ok(l, 2049));
    CHECK(aa_path_equal("\344b", "\304B", AF_ENC_AMIGA)); CHECK(!aa_path_equal("\367", "\327", AF_ENC_AMIGA));
    CHECK(aa_path_under("Sys/Prefs", "sys", 0)); CHECK(!aa_path_under("System", "sys", 0)); CHECK(aa_path_under("a", "A", 0));
}

static void t_ignore(void)
{
    static const struct { const char *path; int dir, hit; } t[] = {
        { "x.bak", 0, 1 }, { "a/B.BAK", 0, 1 }, { "important.bak", 0, 0 }, { "T", 1, 1 }, { "t", 0, 0 }, { "a/T", 1, 0 },
        { "Cache", 1, 1 }, { "a/cache", 1, 1 }, { "Cache", 0, 0 }, { "a/b/c1", 0, 1 }, { "a/b/c12", 0, 0 },
        { "x/a/b/c1", 0, 0 }, { "a/x/y1", 0, 0 }, { "#x", 0, 1 }, { "stern*", 0, 1 }, { "sternx", 0, 0 },
        { "abXcdXef", 0, 1 }, { "abXcdXeg", 0, 0 }, { "leer ", 0, 0 }, { "leer", 0, 1 } };
    static const char cfg[] = "# comment\n*.bak\r\n!important.bak\n/T/\nCache/\na/b/c?\n\\#x\nstern\\*\n\nab*cd*ef\nleer  ";
    struct aa_ignore ig; int i; long before = membytes;
    aa_ignore_init(&ig);
    madd("Q", AF_KIND_DIR, 0, 0); madd("Q/c", AF_KIND_FILE, cfg, sizeof cfg - 1);
    CHECK(aa_ignore_load(&ig, &menv, &mfs, "Q/c") == AA_OK);
    for (i = 0; i < (int)(sizeof t / sizeof *t); i++) {
        int h = aa_ignore_match(&ig, t[i].path, t[i].dir, 0);
        CHECK(h == t[i].hit);
        if (h != t[i].hit) printf("  %s\n", t[i].path);
    }
    aa_ignore_free(&ig, &menv);
    CHECK(membytes == before);
    mclear("");
}

/* ---- archives ----------------------------------------------------------- */
static int nfiles;
static void source(int files, long maxsize)
{
    char p[80]; int d, f; struct node *n;
    mclear(""); seed = 7; nfiles = 0;
    madd("S", AF_KIND_DIR, 0, 0); madd("A", AF_KIND_DIR, 0, 0); madd("R", AF_KIND_DIR, 0, 0);
    for (d = 0; d < 4; d++) {
        sprintf(p, d == 3 ? "S/d1/deep" : "S/d%d", d);
        n = madd(p, AF_KIND_DIR, 0, 0); n->info.prot = (aa_u32)d; n->info.date.mins = (aa_u32)(100 + d);
        for (f = 0; d && f < files; f++) {
            long z = f == 0 ? 0 : f == 1 ? 1 : f == 2 ? maxsize : (long)(rnd32() % (aa_u32)maxsize);
            pattern(scratch, z, (f + d) % 6);
            sprintf(p, "%s/f%d", d == 3 ? "S/d1/deep" : d == 1 ? "S/d1" : "S/d2", f);
            n = madd(p, AF_KIND_FILE, scratch, z);
            n->info.prot = f == 5 ? 0xFF00F05Fu : (aa_u32)f * 0x11u; n->info.date.mins = (aa_u32)f; n->info.date.ticks = 7;
            if (f % 3 == 0) { strcpy(n->info.comment, "Gr\374\337e"); n->info.comment_len = 5; }
            if (f % 4 == 1) { n->info.has_owner = 1; n->info.uid = 3; n->info.gid = 65535; }
            nfiles++;
        }
    }
    n = madd("S/d2/softlink", AF_KIND_LINK, 0, 0); n->link = malloc(9); strcpy(n->link, "SYS:d1/x");
}

static int samefile(const struct node *a, const struct node *b)
{ return a->size == b->size && (!a->size || !memcmp(a->data, b->data, (size_t)a->size)); }

/* every file below R must be correct; missing ones must have been reported.
 * -> number of intact files */
static int compare(int keep)
{
    struct node *n; int good = 0; char p[AA_FULLPATH];
    for (n = nodes; n; n = n->next) {
        struct node *m;
        if (strncmp(n->path, "S/", 2)) continue;
        sprintf(p, "R/%s", n->path + 2);
        m = mfind(p);
        if (n->info.kind == AF_KIND_FILE) {
            if (m) {
                CHECK(samefile(n, m)); CHECK(!isreported(n->path + 2));
                CHECK(m->info.prot == n->info.prot && m->info.date.mins == n->info.date.mins && m->info.date.ticks == n->info.date.ticks);
                CHECK(!strcmp(m->info.comment, n->info.comment) && m->info.has_owner == n->info.has_owner && m->info.gid == n->info.gid);
                good++;
            } else CHECK(isreported(n->path + 2) == 1);
        } else if (m) CHECK(m->info.kind == n->info.kind && (!n->link || !strcmp(n->link, m->link)) &&
                            (n->link || (m->info.prot == n->info.prot && m->info.date.mins == n->info.date.mins)));
        else CHECK(n->link && isreported(n->path + 2) == 1);
    }
    for (n = nodes; n; n = n->next) {
        if (strncmp(n->path, "R/", 2)) continue;
        CHECK(!strstr(n->path, "amiarca.t"));
        if (!keep) CHECK(!strstr(n->path, ".damaged"));
    }
    return good;
}

static struct aa_backup_opt bo;
static struct aa_extract_opt xo;
static struct aa_result res;
static void opts(void)
{
    memset(&bo, 0, sizeof bo); memset(&xo, 0, sizeof xo);
    bo.src = "S"; bo.dst = "A"; bo.segsize = 840000; bo.blocksize = 16384; bo.codec = AF_LZ4;
    xo.src = "A"; xo.dst = "R";
}
static void clean(void) { CHECK(handles == 0); CHECK(membytes == 0); }
static void emptydir(const char *d) { mclear(d); madd(d, AF_KIND_DIR, 0, 0); }

static aa_u32 archivecrc(void)
{
    aa_u32 c = 0; struct node *n;
    for (n = nodes; n; n = n->next) if (!strncmp(n->path, "A/", 2)) c = aa_crc32(c, n->data, n->size);
    return c;
}

static const aa_u32 golden[] = {
#include "golden.h"
0 };

static void t_round(void)
{
    static const aa_u32 bs[] = { 16384, 32768, 65536 }, ss[] = { 1024, 5000, 40000, 840000 };
    int b, s, m, g = 0, e;
    for (b = 0; b < 3; b++) for (s = 0; s < 4; s++) for (m = 0; m < 3; m++) {
        aa_u32 c;
        if (SMALL && (b + s + m) % 5) { g++; continue; }
        source(6, 9000); opts(); reset();
        bo.blocksize = bs[b]; bo.segsize = ss[s]; bo.codec = m ? AF_LZ4 : 0; bo.level = m == 2; bo.name83 = s == 2;
        e = aa_backup(&mfs, &menv, &bo, &res);
        CHECK(e == AA_OK); CHECK(res.verified && !res.warnings && res.files == (aa_u32)nfiles && res.links == 1);
        CHECK(mcount("A") == (int)res.segments + 1);
        CHECK(mfind(s == 2 ? "A/ARCA0001.ACA" : "A/backup_0001.arca") != 0 && !mfind("A/backup.tmp") && !mfind("A/backup.new"));
        clean();
        c = archivecrc();
        if (g < (int)(sizeof golden / sizeof *golden) - 1) CHECK(c == golden[g]);
        else printf("0x%08Xu, /* %d %d %d */\n", (unsigned)c, b, s, m);
        g++;
        e = aa_extract(&mfs, &menv, &xo, &res);
        CHECK(e == AA_OK && AA_CLEAN(&res) && res.verified && compare(0) == nfiles);
        clean();
    }
}

/* whole archives with the method arca */
static void t_arcafile(void)
{
    static const aa_u32 bs[] = { 16384, 32768, 65536 };
    int b, lv, e; char t[40];
    for (b = 0; b < 3; b++) for (lv = 0; lv < 3; lv++) {
        if (SMALL && b != lv) continue;
        source(6, 9000); opts(); reset();
        bo.blocksize = bs[b]; bo.segsize = 40000; bo.codec = AF_ARCA; bo.level = lv;
        e = aa_backup(&mfs, &menv, &bo, &res);
        CHECK(e == AA_OK && res.verified && !res.warnings && res.files == (aa_u32)nfiles);
        CHECK(res.methods == (1u | 1u << AF_ARCA));
        aa_compression_text(t, res.methods, res.detail);
        CHECK(!strcmp(t, lv == 0 ? "arca fast" : lv == 1 ? "arca normal" : "arca best"));
        clean();
        e = aa_extract(&mfs, &menv, &xo, &res);
        CHECK(e == AA_OK && AA_CLEAN(&res) && res.verified && compare(0) == nfiles);
        clean();
    }
}

static int shown;
static void show(void *c, const struct aa_listed *e) { (void)c; if (mfind("S")) { char p[AA_FULLPATH]; sprintf(p, "S/%s", e->path); CHECK(mfind(p) != 0); } shown++; }

static void t_select(void)
{
    static const char *const sel[] = { "D1/deep", "d2/f3" };
    int e; struct node *n;
    source(6, BIG); opts(); reset(); bo.segsize = 5000;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
    shown = 0; CHECK(aa_list(&mfs, &menv, "A", 0, show, 0, &res) == AA_OK); CHECK(shown == nfiles + 5); clean();
    xo.select = sel; xo.nselect = 2;
    e = aa_extract(&mfs, &menv, &xo, &res);
    CHECK(e == AA_OK && AA_CLEAN(&res) && res.files == 7 && res.dirs == 1); clean();
    CHECK(mfind("R/d1/deep/f2") && mfind("R/d2/f3") && !mfind("R/d2/f2") && !mfind("R/d1/f1"));
    /* existing files */
    answer = AA_NO; e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && res.skipped == 7 && !res.files);
    n = mfind("R/d2/f3"); n->size /= 2; n->info.prot = 15; n->info.comment[0] = 'o';
    xo.overwrite = AA_OVER_REPLACE; e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && res.files == 7);
    CHECK(samefile(mfind("S/d2/f3"), mfind("R/d2/f3")));
    clean();
    /* a link used as a folder in the target must not be followed */
    emptydir("R"); n = madd("R/d1", AF_KIND_LINK, 0, 0); n->link = calloc(1, 4);
    xo.nselect = 0; e = aa_extract(&mfs, &menv, &xo, &res);
    CHECK(e == AA_OK && res.failed && !mfind("R/d1/f1") && mfind("R/d2/f3")); clean();
    /* exclusions, target inside source, errors of the source */
    source(6, BIG); reset(); mclear("A"); madd("S/A", AF_KIND_DIR, 0, 0); madd("S/amiarca.cfg", AF_KIND_FILE, "x", 1);
    madd("S/hl", AA_KIND_DIRLINK, 0, 0);
    mfind("S/d1/f2")->badfrom = 5000; mfind("S/d1/f2")->badto = 99999; mfind("S/d1/f3")->noopen = 1; mfind("S/d1/f4")->grow = 1;
    { struct aa_ignore ig; aa_ignore_init(&ig); aa_ignore_line(&ig, &menv, "/d2/", 4); bo.ignore = &ig; bo.dst = "S/A"; xo.src = "S/A";
      e = aa_backup(&mfs, &menv, &bo, &res); aa_ignore_free(&ig, &menv); }
    CHECK(e == AA_OK && res.verified && res.warnings == 4 && res.files == 13); clean();
    CHECK(notes[AA_N_READERR] == 1 && notes[AA_N_UNREADABLE] == 1 && notes[AA_N_CHANGED] == 1 && notes[AA_N_SKIPPED_LINK] == 1 && notes[AA_N_SKIPPED_TARGET] == 1);
    reset(); xo.overwrite = 0; emptydir("R"); e = aa_extract(&mfs, &menv, &xo, &res);
    CHECK(e == AA_OK && AA_CLEAN(&res) && notes[AA_N_INCOMPLETE_SRC] == 3 && res.warnings == 3 && !mfind("R/d1/f2") && !mfind("R/d1/f3") && mfind("R/d1/f4"));
    CHECK(!mfind("R/d2") && mfind("R/amiarca.cfg") && !mfind("R/A")); clean();
    /* second archive into the same folder: rejected, nothing damaged */
    { int c = mcount("S/A"); CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_E_EXISTS); CHECK(mcount("S/A") == c); } clean();
}

static struct node *segnode(int k)
{ struct node *n; for (n = nodes; n; n = n->next) if (!strncmp(n->path, "A/backup_", 9) && !k--) return n; return 0; }

static void t_damage(void)
{
    int round, rounds = SMALL ? 12 : 600, total = 0, saved = 0;
    aa_u32 r = 99;
    for (round = 0; round < rounds; round++) {
        int what = round % 6, keep, e, k, nseg; struct node *n; long i;
        source(6, BIG); opts(); reset(); bo.no_verify = 1; bo.codec = round & 8 ? AF_LZ4 : 0;
        bo.segsize = round & 1 ? 5000 : 30000; bo.blocksize = round & 16 ? 16384 : 65536;
        CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
        nseg = (int)res.segments; seed = r; r = rnd32() + 1; seed = r;
        k = (int)(rnd32() % (aa_u32)nseg); n = segnode(k);
        if (what == 0) mdel(n);
        else if (what == 1) n->data[rnd32() % (aa_u32)n->size] ^= 0x10;
        else if (what == 2) n->size = (long)(rnd32() % (aa_u32)n->size);
        else if (what == 3) { n->badfrom = (long)(rnd32() % (aa_u32)n->size); n->badto = n->badfrom + 700; }
        else if (what == 4) { i = (long)(rnd32() % (aa_u32)n->size); while (i < n->size && rnd() % 500) n->data[i++] = (aa_u8)rnd(); }
        else { mdel(n); if ((n = segnode((int)(rnd32() % (aa_u32)nseg))) != 0) mdel(n); if (!segnode(0)) continue; }
        for (keep = 0; keep < 2; keep++) {
            struct aa_result v; int good;
            emptydir("R"); reset(); xo.keep_damaged = keep;
            e = aa_extract(&mfs, &menv, &xo, &res);
            if (e == AA_E_NOARCHIVE && nseg == 1) break;
            CHECK(e == AA_OK); clean();
            if (!res.has_end || notes[AA_N_NOCATALOG]) {
                /* losses cannot all be named: only check contents */
                struct node *a; char p[200];
                CHECK(!AA_CLEAN(&res));
                for (good = 0, a = nodes; a; a = a->next) if (!strncmp(a->path, "S/", 2) && a->info.kind == AF_KIND_FILE) {
                    struct node *m; sprintf(p, "R/%s", a->path + 2); m = mfind(p);
                    if (m) { good++; CHECK(samefile(a, m)); }
                }
            } else good = compare(keep);
            if (good < nfiles) CHECK(!AA_CLEAN(&res));
            if (what && what != 5) CHECK(!AA_CLEAN(&res));
            total += nfiles; saved += good;
            if (!keep) {
                struct aa_extract_opt vo = xo; reset(); vo.dst = 0;
                CHECK(aa_extract(&mfs, &menv, &vo, &v) == AA_OK && v.damaged == res.damaged && v.lost == res.lost && v.files == res.files); clean();
            }
            if (fails) { printf("  round %d kind %d segment %d/%d keep %d\n", round, what, k, nseg, keep); if (fails > 5) return; }
        }
    }
    printf("Damage: %d rounds, %d of %d files saved\n", rounds, saved, total);
}

/* Long paths and names, protection bits, stack. */
#define DEEP 18
static void t_long(void)
{
    char *p = malloc(AA_FULLPATH), *name = malloc(120); int i, e; struct node *n; long len;
    source(3, 3000); opts(); reset();
    strcpy(p, "S");
    for (i = 0; i < DEEP; i++) {        /* 107 characters, the most dos.library can handle */
        memset(name, 'a' + i, 107); name[107] = 0; strcat(p, "/"); strcat(p, name);
        madd(p, AF_KIND_DIR, 0, 0);
    }
    strcat(p, "/"); memset(name, 'z', 60); name[60] = 0; strcat(p, name);
    len = (long)strlen(p) - 2; CHECK(len > 1990);
    madd(p, AF_KIND_FILE, "deep", 4)->info.prot = 0x52; nfiles++;
    e = aa_backup(&mfs, &menv, &bo, &res); CHECK(e == AA_OK && res.verified && !res.warnings); clean();
    e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && AA_CLEAN(&res) && compare(0) == nfiles); clean();
    p[0] = 'R'; n = mfind(p); CHECK(n && n->size == 4 && n->info.prot == 0x52);
    /* too long even for the format: reported, never silent */
    p[0] = 'S'; strcat(p, "/"); memset(name, 'y', 107); name[107] = 0;
    n = mfind("S/d1"); strcpy(p + len + 2, ""); mfind(p)->info.kind = AF_KIND_DIR; strcat(p, "/"); strcat(p, name); madd(p, AF_KIND_FILE, "x", 1);
    emptydir("A"); reset(); e = aa_backup(&mfs, &menv, &bo, &res); CHECK(e == AA_OK && res.warnings == 1 && notes[AA_N_BADNAME] == 1); clean();
    /* target with 30 characters per name: nothing cut off, every loss reported */
    source(3, 3000); madd("S/d1/abcdefghijklmnopqrstuvwxyz0123456789", AF_KIND_FILE, "x", 1); emptydir("A"); reset(); namemax = 30;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
    e = aa_extract(&mfs, &menv, &xo, &res); namemax = 255;
    CHECK(e == AA_OK && res.failed == 1 && notes[AA_N_CREATE] == 1 && !AA_CLEAN(&res) && res.files == (aa_u32)nfiles); clean();
    /* replacing fails: the old file keeps contents and protection */
    source(3, 3000); emptydir("A"); CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
    CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_OK);
    n = mfind("R/d1/f1"); n->info.prot = 0x0F; n->data[0] ^= 1; xo.overwrite = AA_OVER_REPLACE;
    for (i = 0; ; i++) {
        aa_u8 old = mfind("R/d1/f1")->data[0]; static const char *const sel[] = { "d1/f1" };
        xo.select = sel; xo.nselect = 1; ops = 0; failop = i; failcode = AA_E_WRITE;
        e = aa_extract(&mfs, &menv, &xo, &res); failop = -1; clean();
        n = mfind("R/d1/f1"); CHECK(n != 0); if (!n) break;
        CHECK((n->data[0] == old && n->info.prot == 0x0F) || samefile(n, mfind("S/d1/f1")));
        if (ops <= i) { CHECK(e == AA_OK && samefile(n, mfind("S/d1/f1")) && n->info.prot == 0x11); break; }
        if (samefile(n, mfind("S/d1/f1"))) { n->info.prot = 0x0F; n->data[0] ^= 1; }
        if (fails > 5) break;
        for (n = nodes; n; n = n->next) CHECK(!strstr(n->path, "amiarca.t"));
    }
    free(p); free(name);
}

/* Stack used by the core including memfs: paint, run, look how deep it got. */
#define PAINT 12000
static aa_u8 *low;
static void paint(void) { volatile aa_u8 a[PAINT]; long i; for (i = 0; i < PAINT; i++) a[i] = 0x5C; low = (aa_u8 *)a; }
static long used(void) { long i = 0; while (i < PAINT && low[i] == 0x5C) i++; return PAINT - i; }
static void t_stack(void)
{
#ifdef AMIGA
    long a, b, c;
    source(6, BIG); opts(); bo.no_verify = 1; bo.segsize = 30000;
    paint(); CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK); a = used();
    paint(); CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_OK); b = used();
    segnode(1)->data[500] ^= 1; emptydir("R"); xo.keep_damaged = 1;
    paint(); CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_OK); c = used();
    printf("Stack: backup %ld, restore %ld, damaged %ld bytes\n", a, b, c);
    CHECK(a < 2000 && b < 2000 && c < 2000);
#else
    (void)paint; (void)used;
#endif
}

/* Any part must do as a starting point: each segment alone, and every segment
 * once with a destroyed header. */
static void t_anypart(void)
{
    int k, e, n, good; struct node *a; aa_u64 id; char t[40];
    long sizes[] = { 5000, 30000, 1000000 }; int z;
    for (z = 0; z < 3; z++) for (k = 0, n = 1; k < n; k += SMALL && z == 0 ? 5 : 1) {
        source(6, BIG); opts(); bo.no_verify = 1; bo.segsize = (aa_u32)sizes[z]; bo.level = z == 1;
        CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK); n = (int)res.segments;
        /* header destroyed: everything can still be restored */
        a = segnode(k); memset(a->data, 0xEE, 64); reset();
        CHECK(aa_identify(&mfs, a->path, &id) == AA_OK && id == 0);
        e = aa_extract(&mfs, &menv, &xo, &res);
        CHECK(e == AA_OK && res.has_end && notes[AA_N_SEGMENT_HEAD] == 1 && res.defects == 1 && compare(0) == nfiles); clean();
        /* only this segment left */
        source(6, BIG); CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
        { struct node *q, *w; a = segnode(k); for (q = nodes; q; q = w) { w = q->next; if (q != a && !strncmp(q->path, "A/", 2)) mdel(q); } }
        CHECK(aa_identify(&mfs, a->path, &id) == AA_OK && id == e_random(0));
        reset(); xo.id = id; e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK); clean();
        aa_compression_text(t, res.methods, res.detail); CHECK(!strcmp(t, z == 1 ? "lz4 best" : "lz4 fast"));
        for (good = 0, a = nodes; a; a = a->next) if (!strncmp(a->path, "R/", 2) && a->info.kind == AF_KIND_FILE) {
            char p[100]; struct node *m; sprintf(p, "S/%s", a->path + 2); m = mfind(p); CHECK(m && samefile(a, m)); good++; }
        if (z == 1) CHECK(good > 0);
        if (n > 1) CHECK(!AA_CLEAN(&res)); else CHECK(AA_CLEAN(&res) && good == nfiles);
    }
}

/* every segment in its own folder: one that is lost must not cost the others */
static void t_disks(void)
{
    aa_u32 start, lost, segs, i;
    long worst = 1000000;
    source(6, BIG); opts(); reset(); bo.segsize = 5000;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
    segs = res.segments; CHECK(segs >= 4 && segs < 60);
    for (i = 1; i <= segs; i++) {
        char from[60], to[60], dir[20];
        sprintf(dir, "disk%lu", (unsigned long)i); emptydir(dir);
        sprintf(from, "A/backup_%04lu.arca", (unsigned long)i); sprintf(to, "%s/seg", dir);
        CHECK(f_rename(0, from, to) == AA_OK);
    }
    for (start = 1; start <= segs; start++) for (lost = 0; lost <= segs; lost++) {
        char dir[20]; long good = 0;
        if (lost == start) continue;
        sprintf(dir, "disk%lu", (unsigned long)start);
        emptydir("R"); xo.src = dir; shelf = segs; lostseg = lost; nask = 0;
        CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_OK);
        if (!lost) CHECK(AA_CLEAN(&res));
        else CHECK(!AA_CLEAN(&res));
        good = (long)res.files;
        CHECK(good >= nfiles - 12);              /* the files in one segment */
        if (good < worst) worst = good;
        for (i = 0; i < (aa_u32)nask; i++) { int k, n = 0; for (k = 0; k < nask; k++) n += asked[k] == asked[i]; CHECK(n == 1); }
        CHECK(nask >= (int)segs - 1);
        clean();
    }
    printf("%lu segments, %d files, at least %ld restored\n", (unsigned long)segs, nfiles, worst);
    shelf = lostseg = 0;
}

static void t_deliver(void)
{
    int e; struct node *n;
    /* every segment on its own disk: only the first one is there */
    source(6, BIG); opts(); reset(); bo.codec = 0; bo.no_verify = 1;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK); emptydir("A"); bo.segsize = (aa_u32)res.packed / 2 + 2000;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && res.segments == 2);
    madd("B", AF_KIND_DIR, 0, 0); f_rename(0, "A/backup_0002.arca", "B/x");
    deliver = "B"; e = aa_extract(&mfs, &menv, &xo, &res);
    CHECK(e == AA_OK && AA_CLEAN(&res) && compare(0) == nfiles && !notes[AA_N_NOEND]); clean();
    f_rename(0, "B/x", "A/backup_0002.arca");
    /* second archive next to it: ambiguous without an ID */
    madd("C", AF_KIND_DIR, 0, 0); bo.dst = "C"; rndid = 42; CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK); rndid = 0;
    f_rename(0, "C/backup_0001.arca", "A/foreign");
    emptydir("R"); CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_E_AMBIGUOUS); clean();
    xo.id = e_random(0); reset(); e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && AA_CLEAN(&res) && notes[AA_N_FOREIGN] == 1 && compare(0) == nfiles); clean();
    n = segnode(0); put16(n->data + 8, 2); put32(n->data + 60, aa_crc32(0, n->data, 60)); mdel(mfind("A/foreign")); mdel(mfind("A/backup_0002.arca"));
    CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_E_VERSION); clean();
}

/* every single call fails once */
static void t_inject(void)
{
    static const int codes[] = { AA_E_READ, AA_E_FULL, AA_E_ABORT };
    int k, c, phase, step = SMALL ? 23 : 1, e, over; long n = 0;
    for (phase = 0; phase < 2; phase++) for (c = 0; c < 5; c++) for (k = 0, over = 0; !over; k += step) {
        long base;
        source(3, 9000); opts(); reset(); bo.segsize = 5000;
        if (phase) { e = aa_backup(&mfs, &menv, &bo, &res); CHECK(e == AA_OK); }
        ops = allocs = polls = 0; base = membytes;
        if (c < 3) { failop = k; failcode = codes[c]; } else if (c == 3) failalloc = k; else abortat = k;
        e = phase ? aa_extract(&mfs, &menv, &xo, &res) : aa_backup(&mfs, &menv, &bo, &res);
        over = c < 3 ? ops <= failop : c == 3 ? allocs <= failalloc : polls <= abortat;
        failop = failalloc = abortat = -1; n++;
        CHECK(handles == 0 && membytes == base);
        if (over) CHECK(e == AA_OK);
        if (c == 3 && !over) CHECK(e == AA_E_MEMORY);
        if (c == 4 && !over) CHECK(e == AA_E_ABORT);
        if (!phase) {
            /* backup.sum only on success; an archive with write errors disappears */
            CHECK((mfind("A/backup.sum") != 0) == (e == AA_OK)); CHECK(!mfind("A/backup.tmp") && !mfind("A/backup.new"));
            if (e == AA_OK && !res.warnings) { CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_OK && AA_CLEAN(&res) && compare(0) == nfiles); }
        } else {
            struct node *a; char p[100];
            for (a = nodes; a; a = a->next) if (!strncmp(a->path, "S/", 2) && a->info.kind == AF_KIND_FILE) {
                struct node *m; sprintf(p, "R/%s", a->path + 2); m = mfind(p);
                if (m) CHECK(samefile(a, m)); else CHECK(e != AA_OK || !AA_CLEAN(&res));
            }
            for (a = nodes; a; a = a->next) CHECK(!strstr(a->path, "amiarca.t"));
        }
        if (fails > 5) { printf("  phase %d kind %d call %d error %d\n", phase, c, k, e); return; }
    }
    /* target runs full */
    source(6, BIG); opts(); bo.codec = 0; diskfree = SMALL ? 20000 : 60000; e = aa_backup(&mfs, &menv, &bo, &res); diskfree = -1;
    CHECK(e == AA_E_FULL && mcount("A") == 0); clean();
    printf("Failure injection: %ld runs\n", n);
}

/* change contents on purpose and fix all checksums */
static void t_fuzz(void)
{
    int round, rounds = SMALL ? 40 : 20000, e, ok = 0;
    struct node *n; aa_u8 *keep; long size;
    aa_u32 r = 5;
    source(3, 3000); opts(); bo.codec = 0; bo.no_verify = 1; bo.segsize = 1000000;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && res.segments == 1);
    n = segnode(0); size = n->size; keep = malloc((size_t)size); memcpy(keep, n->data, (size_t)size);
    for (round = 0; round < rounds; round++) {
        long p; int i, m;
        seed = r; r = rnd32() + 1; seed = r;
        emptydir("R"); reset(); n = segnode(0); memcpy(n->data, keep, (size_t)size);
        m = 1 + (int)(rnd() % 3);
        for (i = 0; i < m; i++) {
            /* prefer record headers and fields */
            long o = 64 + (long)(rnd32() % (aa_u32)(size - 80)); int t;
            for (t = 0; t < 400 && rnd() % 8 && n->data[o] != 0xAA; t++) if (++o >= size - 16) o = 64;
            o += rnd() % 60; if (o >= size - 16) continue;
            n->data[o] = (aa_u8)(rnd() % 3 ? rnd() : rnd() % 2 ? 0 : 255);
        }
        if (round % 7 == 0) n->data[8 + rnd() % 52] = (aa_u8)rnd();
        for (p = 64; p + 48 <= size; ) {
            aa_u32 st = get32(keep + p + 16);
            if (get32(n->data + p + 16) == st && get32(n->data + p + 12) == st) put32(n->data + p + 24, aa_crc32(0, n->data + p + 32, (long)st));
            put32(n->data + p + 28, aa_crc32(0, n->data + p, 28));
            p += 32 + (long)st;
        }
        put32(n->data + 60, aa_crc32(0, n->data, 60)); put32(n->data + size - 4, aa_crc32(0, n->data, size - 4));
        xo.keep_damaged = round & 1; xo.nselect = 0;
        if (round % 5 == 0) { static const char *const s[] = { "d1" }; xo.select = s; xo.nselect = 1; }
        e = aa_extract(&mfs, &menv, &xo, &res);
        CHECK(e == AA_OK || e == AA_E_NOARCHIVE || e == AA_E_VERSION || e == AA_E_UNSUPPORTED);
        ok += e == AA_OK; clean();
        for (n = nodes; n; n = n->next) CHECK((n->path[1] == '/' || !n->path[1]) && n->size < 400000L && !strstr(n->path, "..") && !strstr(n->path, "amiarca.t"));
        if (round % 3 == 0) { mclear("S"); aa_list(&mfs, &menv, "A", 0, show, 0, &res); clean(); }
        if (fails > 5) { printf("  fuzz round %d\n", round); break; }
    }
    free(keep); printf("Fuzz: %d rounds, %d readable\n", rounds, ok);
}

/* external method: stand-in for XPK, packs away zeros at the end */
static long x_work(long b, int l) { (void)l; return b / 4; }
static long x_uwork(long b) { return b / 8; }
static long x_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *w, int lv, const char *par)
{ (void)lv; memset(w, 1, 4096); CHECK(par && !strcmp(par, "TEST")); while (n > 1 && !s[n - 1]) n--; if (n > cap) return 0; memcpy(d, s, (size_t)n); return n; }
static long x_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *w)
{ memset(w, 2, 2048); if (n > cap) return -1; memcpy(d, s, (size_t)n); memset(d + n, 0, (size_t)(cap - n)); memset(d + cap, 0x55, 256); return cap; }
static const struct aa_codec xcodec = { AF_XPK, 1, "dummy", 0, 256, x_work, x_uwork, x_pack, x_unpack, 0 };

static void t_external(void)
{
    int e;
    CHECK(aa_codec_register(&xcodec) == AA_OK && aa_codec_register(&xcodec) == AA_E_PARAM);
    source(6, BIG); opts(); reset(); bo.codec = AF_XPK; bo.codec_param = "TEST";
    pattern(scratch, 60000, 0); madd("S/zeros", AF_KIND_FILE, scratch, 60000); nfiles++;
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && res.verified); clean();
    e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && AA_CLEAN(&res) && compare(0) == nfiles); clean();
    aa_codec_unregister(AF_XPK); emptydir("R"); reset();
    e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && !AA_CLEAN(&res) && notes[AA_N_METHOD] == 1); { char t[40]; aa_compression_text(t, res.methods, res.detail); CHECK(!strcmp(t, "xpk TEST")); } clean();
    bo.dst = "R"; CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_E_PARAM); clean();
}

/* ---- exchange with tools/arca_spec.py ----------------------------------- */
static int spill(const char *dir)
{
    struct node *n; char p[600]; FILE *f;
    for (n = nodes; n; n = n->next) {
        if (n->info.kind != AF_KIND_FILE) continue;
        if (!strncmp(n->path, "A/", 2)) {
            sprintf(p, "%.500s/%s", dir, n->path + 2);
            if (!(f = fopen(p, "wb"))) return 20;
            fwrite(n->data, 1, (size_t)n->size, f); fclose(f);
        }
    }
    sprintf(p, "%.500s/contents.txt", dir);
    if (!(f = fopen(p, "w"))) return 20;
    for (n = nodes; n; n = n->next) if (n->info.kind == AF_KIND_FILE && !strncmp(n->path, "S/", 2))
        fprintf(f, "%08X %s\n", (unsigned)aa_crc32(0, n->data, n->size), n->path + 2);
    fclose(f); return 0;
}
static int slurp(const char *list)
{
    char l[700], name[40]; FILE *f = fopen(list, "r"), *g; int k = 0, want = 0, got = 0; struct node *n;
    if (!f) return 20;
    mclear(""); madd("A", AF_KIND_DIR, 0, 0); madd("R", AF_KIND_DIR, 0, 0); opts();
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\n")] = 0;
        if (l[0] == '+') {      /* segment file */
            long r; void *h;
            sprintf(name, "A/%d", k++); f_open(0, name, 1, &h);
            if (!(g = fopen(l + 1, "rb"))) return 20;
            while ((r = (long)fread(scratch, 1, 65536, g)) > 0) { f_write(0, h, scratch, r); }
            fclose(g); f_close(0, h); continue;
        }
        if (!want++) CHECK(aa_extract(&mfs, &menv, &xo, &res) == AA_OK && AA_CLEAN(&res));
        sprintf(name, "R/%.30s", l + 9); n = mfind(name);
        CHECK(n && strtoul(l, 0, 16) == aa_crc32(0, n->data, n->size)); got += n != 0;
    }
    fclose(f); printf("%d files from %d segments\n", got, k);
    return want ? 0 : 20;
}

int main(int ac, char **av)
{
    int rc = 0;
    if (!(scratch = malloc(ac > 1 ? 100000 : 70000))) return 20;
    if (ac == 5 && !strcmp(av[1], "dump")) {
        source(9, 90000); opts(); bo.segsize = (aa_u32)atol(av[4]); bo.blocksize = 65536;
        bo.codec = av[3][0] != '0'; bo.level = av[3][0] == '2';
        rc = aa_backup(&mfs, &menv, &bo, &res) ? 20 : spill(av[2]);
    } else if (ac == 3 && !strcmp(av[1], "load")) rc = slurp(av[2]);
    else {
        t_crc(); printf("CRC\n"); t_codec(); t_arca(); printf("LZ4\n"); t_path(); t_ignore(); printf("Paths, rules\n");
        t_round(); printf("Round trip\n"); t_arcafile(); t_select(); printf("Selection\n"); t_damage(); t_anypart(); printf("Any part\n"); t_long(); printf("Long paths, protection\n"); t_stack(); t_deliver(); t_disks(); printf("Supplying segments\n");
        t_external(); printf("External method\n"); t_inject();
        printf("Peak memory of the core: %ld bytes\n", mempeak); t_fuzz();
        printf("%ld checks, %ld failures\n", checks, fails);
    }
    mclear(""); free(scratch); free(reported);
    return fails ? 20 : rc;
}
