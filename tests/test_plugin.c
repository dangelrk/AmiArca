/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 *
 * test_plugin.c -- method 5: src/plugin/plugin.c with the two example plugins, which are
 * linked in here instead of being loaded from files.
 *   test_plugin                       all tests
 *   test_plugin dump FOLDER ID SIZE   write an archive for the Python reader
 */
#define main core_main
#include "test_core.c"
#undef main
#include "plugin.h"

extern const struct aap_plugin rle_plugin, xor_plugin;
static struct aap_plugin faulty;        /* changed by the tests */
static const struct aap_plugin *have[3] = { &rle_plugin, &xor_plugin, 0 };
static int loads, unloads, asks, asksfresh, giveup, cpu;
static const char *password = "sesame", *wrong;        /* wrong: answer before the right one */
static int wrongs;

static void *p_load(const char *id, const struct aap_plugin **p, const char **why)
{
    int i;
    for (i = 0; i < 3; i++) if (have[i] && !memcmp(have[i]->id, id, 4)) { *p = have[i]; loads++; return &loads; }
    *why = "not found";
    return 0;
}
static void p_unload(void *h) { (void)h; unloads++; }
static int p_cpu(void) { return cpu; }
static aap_s32 p_random(void *b, aap_u32 n) { aap_u8 *d = b; while (n--) *d++ = (aap_u8)(rnd() >> 3); return 0; }
static int p_secret(const char *id, int fresh, int again, char *b, const char **why)
{
    (void)id; (void)again; (void)why;
    asks++; asksfresh += fresh;
    if (giveup) return 0;
    strcpy(b, wrongs-- > 0 ? wrong : password);
    return (int)strlen(b);
}
static const struct plugin_os os_ = { p_load, p_unload, p_cpu, p_random, p_secret };

static void done(void) { plugin_free(); CHECK(loads == unloads); clean(); asks = asksfresh = wrongs = giveup = 0; }
static int contains(const char *t)      /* anywhere in the archive */
{
    struct node *n; long i, k = (long)strlen(t);
    for (n = nodes; n; n = n->next) if (!strncmp(n->path, "A/", 2)) for (i = 0; i + k <= n->size; i++) if (!memcmp(n->data + i, t, (size_t)k)) return 1;
    return 0;
}
static int save(const char *id, long lv)
{
    emptydir("A"); emptydir("R"); reset();
    if (!plugin_use(&bo, id, lv)) return 99;
    return aa_backup(&mfs, &menv, &bo, &res);
}
static int restore(void) { emptydir("R"); reset(); return aa_extract(&mfs, &menv, &xo, &res); }
static int number;
static void count(void *c, const struct aa_listed *e) { (void)c; (void)e; number++; }
static int saw;
static void seen(const char *id) { saw += !strcmp(id, "RLE1") || !strcmp(id, "XOR1") ? 1 : 100; }

static void t_trip(void)
{
    static const aa_u32 bs[] = { 16384, 32768, 65536 }, ss[] = { 1024, 5000, 40000, 840000 };
    static const char *const id[] = { "RLE1", "xor1" };
    int b, s, p, lv, e; char t[40];
    for (p = 0; p < 2; p++) for (lv = 0; lv < (p ? 3 : 1); lv++) for (b = 0; b < 3; b++) for (s = 0; s < 4; s++) {
        if (SMALL && (b + s + lv) % 5) continue;
        source(6, 9000); opts(); bo.blocksize = bs[b]; bo.segsize = ss[s];
        e = save(id[p], lv);
        CHECK(e == AA_OK && res.verified && !res.warnings && res.files == (aa_u32)nfiles);
        CHECK(res.methods == (1u | 1u << AF_PLUGIN | (p ? 0 : 1u << AF_LZ4)));
        CHECK(get32(segnode(0)->data + 12) == (p ? AF_FEAT_PLUGIN : 0));
        aa_compression_text(t, res.methods, res.detail); CHECK(!strcmp(t, p ? "plugin XOR1" : "plugin RLE1"));
        CHECK(asks == p && asksfresh == p);
        done();
        e = restore(); CHECK(e == AA_OK && AA_CLEAN(&res) && res.verified && compare(0) == nfiles); CHECK(asks == p && !asksfresh);
        done();
    }
}

static void t_hidden(void)
{
    int e, i;
    struct node *n;
    static const char text[] = "THE-TEXT-NOBODY-MAY-SEE";
    source(3, 3000); opts(); bo.segsize = 1000000;
    madd("S/SECRETNAME", AF_KIND_FILE, text, sizeof text - 1); nfiles++;
    /* data that cannot be packed is hidden all the same */
    pattern(scratch, 60000, 1); memcpy(scratch + 30000, text, sizeof text - 1); madd("S/noise", AF_KIND_FILE, scratch, 60000); nfiles++;
    for (i = 1; i < 3; i++) {
        CHECK(save("XOR1", i) == AA_OK && res.verified); done();
        CHECK(!contains(text) && !contains("SECRETNAME") && !contains("deep"));
        /* not even in a checksum */
        for (n = segnode(0), e = 64; e + 96 < n->size - 16; e += 32 + (int)get32(n->data + e + 16)) { CHECK(!memcmp(n->data + e, "AAbk", 4) && n->data[e + 5] == AF_PLUGIN && !get32(n->data + e + 24)); }
    }
    /* without the flags the list stays readable, also without the plugin */
    CHECK(save("RLE1", 0) == AA_OK); CHECK(contains("SECRETNAME")); done();
    have[0] = 0; number = 0; CHECK(aa_list(&mfs, &menv, "A", 0, count, 0, &res) == AA_OK && number == nfiles + 5 && !res.defects); done();
    have[0] = &rle_plugin;
}

static void t_wrong(void)
{
    int e;
    source(6, BIG); opts(); bo.segsize = 30000;
    CHECK(save("XOR1", 0) == AA_OK); done();
    wrong = "open"; wrongs = 2;
    e = restore(); CHECK(e == AA_OK && AA_CLEAN(&res) && compare(0) == nfiles && asks == 3); done();
    wrongs = 3;                         /* never again after three times; nothing is written */
    e = restore(); CHECK(e == AA_OK && !AA_CLEAN(&res) && !res.files && asks == 3 && notes[AA_N_METHOD] == 1 && !mcount("R"));
    CHECK(!strcmp(plugin_problem(), "plugin XOR1: wrong password")); done();
    giveup = 1;
    e = restore(); CHECK(e == AA_OK && !AA_CLEAN(&res) && asks == 1 && !strcmp(plugin_problem(), "plugin XOR1: no password")); done();
    number = 0; giveup = 1; e = aa_list(&mfs, &menv, "A", 0, count, 0, &res); CHECK(e == AA_OK && !number && res.defects); done();
    giveup = 1; CHECK(save("XOR1", 0) == 99 && !mcount("A")); done();
    /* plugin missing */
    source(6, BIG); opts(); CHECK(save("XOR1", 0) == AA_OK); done(); have[1] = 0;
    e = restore(); CHECK(e == AA_OK && !AA_CLEAN(&res) && !res.files && !asks && !strcmp(plugin_problem(), "plugin XOR1: not found")); done();
    have[1] = &xor_plugin;
    /* one segment, its header destroyed: the blocks say what they need */
    memset(segnode(0)->data, 0xEE, 64);
    e = restore(); CHECK(e == AA_OK && (int)res.files == nfiles && !res.damaged && !res.lost); done();
}

/* ---- plugins with faults --------------------------------------------------------- */
static long after;
static aap_s32 bad_pack(void *t, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{ return after-- > 0 ? rle_plugin.pack(t, b, s, n, d, cap) : AAP_E_MEMORY; }
/* an error, then blocks that only do not fit */
static aap_s32 once_pack(void *t, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{ (void)t; (void)b; (void)s; (void)n; (void)d; (void)cap; return after-- == 0 ? AAP_E_MEMORY : 0; }
static aap_s32 liar_unpack(void *t, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{ aap_s32 k = rle_plugin.unpack(t, b, s, n, d, cap); d[0] ^= 1; return k; }
static long left;                       /* not enough memory for one block, later there is */
static aap_s32 tight_unpack(void *t, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{ return left-- == 0 ? AAP_E_MEMORY : rle_plugin.unpack(t, b, s, n, d, cap); }
static void *bad_open(const struct aap_host *h, const struct aap_open *o, aap_s32 *err) { (void)h; (void)o; *err = AAP_E_MEMORY; return 0; }

static void t_faulty(void)
{
    static const char *const ids[] = { "../X", "AB/C", "ABC", "ABCDE", "A:BC", "", "A.BC", "A\344BC" };
    char id[5]; int i, e;
    for (i = 0; i < 8; i++) CHECK(!plugin_id(id, ids[i]));
    CHECK(plugin_id(id, "aB09") && !strcmp(id, "AB09"));
    source(4, 9000); opts();
    have[2] = &faulty;
#define FRESH (faulty = rle_plugin, memcpy(faulty.id, "BAD1", 4))
#define REFUSED(text) (!plugin_use(&bo, "BAD1", 0) && strstr(plugin_problem(), text) != 0)
    FRESH; CHECK(plugin_use(&bo, "BAD1", 0)); done();
    FRESH; faulty.magic++; CHECK(REFUSED("not a plugin")); done();
    FRESH; faulty.api = 2; CHECK(REFUSED("another version")); done();
    FRESH; faulty.size -= 4; CHECK(REFUSED("another version")); done();
    FRESH; faulty.flags = 8; CHECK(REFUSED("another version")); done();
    FRESH; faulty.expand = 241; CHECK(REFUSED("not valid")); done();
    FRESH; faulty.flags = AAP_SECRET; CHECK(REFUSED("not hide everything")); done();
    FRESH; faulty.size += 8; CHECK(plugin_use(&bo, "BAD1", 0)); done();     /* more members at the end */
    FRESH; faulty.deflevel = 1; CHECK(REFUSED("not valid")); done();
    FRESH; faulty.close = 0; CHECK(REFUSED("not valid")); done();
    FRESH; faulty.cpu = 20; CHECK(REFUSED("processor")); cpu = 20; CHECK(plugin_use(&bo, "BAD1", 0)); cpu = 0; done();
    FRESH; faulty.open = bad_open; CHECK(REFUSED("not enough memory")); done();
    CHECK(!plugin_use(&bo, "RLE1", 1) && !plugin_use(&bo, "XOR1", 3) && !plugin_use(&bo, "NONE", 0)); done();

    /* fails in the middle: stored instead, or with AAP_ALWAYS nothing is left behind */
    FRESH; faulty.pack = bad_pack; after = 2;
    CHECK(save("BAD1", 0) == AA_OK && res.verified && plugin_failures() > 0 && strstr(plugin_problem(), "memory")); done();
    CHECK(!plugin_failures());
    FRESH; faulty.pack = once_pack; after = 0;
    CHECK(save("BAD1", 0) == AA_OK && plugin_failures() == 1 && strstr(plugin_failure(), "memory")); done();
    CHECK(save("RLE1", 0) == AA_OK && !plugin_failures()); done();      /* does not fit is no error */
    /* only the files in this block are lost */
    opts(); source(0, 0); for (i = 0; i < 6; i++) { char t[16]; sprintf(t, "S/many%d", i); pattern(scratch, 60000, 0); madd(t, AF_KIND_FILE, scratch, 60000); nfiles++; }
    FRESH; CHECK(save("BAD1", 0) == AA_OK); done();
    FRESH; faulty.unpack = tight_unpack; left = 1;
    e = restore(); CHECK(e == AA_OK && !AA_CLEAN(&res) && res.unusable && res.files >= 3 && (int)res.files < nfiles && notes[AA_N_METHOD] == 1); done();
    source(4, 9000);
    for (i = 0; i < 3; i++) {           /* at the first data block, at the catalog, never */
        FRESH; faulty.pack = bad_pack; faulty.flags = AAP_ALWAYS | AAP_CATALOG; faulty.expand = 200;
        source(1, 10); after = i < 2 ? i : 1000;
        e = save("BAD1", 0);
        CHECK(i == 2 ? e == AA_OK && res.verified : e == AA_E_PLUGIN && !mcount("A")); done();
    }
    source(4, 9000);
    FRESH; faulty.unpack = liar_unpack;         /* found by reading everything back */
    pattern(scratch, 60000, 0); madd("S/zeros", AF_KIND_FILE, scratch, 60000);
    e = save("BAD1", 0); CHECK(e != AA_OK || !res.verified || res.defects); done();
    /* data of a newer version */
    FRESH; faulty.version = 2; madd("S/zero2", AF_KIND_FILE, scratch, 60000); CHECK(save("BAD1", 0) == AA_OK); done();
    FRESH; e = restore(); CHECK(e == AA_OK && !AA_CLEAN(&res) && strstr(plugin_problem(), "newer version")); done();
    have[2] = 0;
}

/* forged lengths and IDs, with correct checksums */
static void t_forged(void)
{
    int p, round, e; long size, at; aa_u8 *keep; struct node *n;
    for (p = 0; p < 2; p++) {
        source(3, 3000); opts(); bo.no_verify = 1; bo.segsize = 1000000; bo.blocksize = 16384;
        CHECK(save(p ? "XOR1" : "RLE1", 0) == AA_OK); done();
        n = segnode(0); size = n->size; keep = malloc((size_t)size); memcpy(keep, n->data, (size_t)size);
        for (round = 0; round < (SMALL ? 20 : 3000); round++) {
            n = segnode(0); memcpy(n->data, keep, (size_t)size);
            at = 64;
            while (at + 48 < size) {
                long st = (long)get32(keep + at + 16);
                if (n->data[at + 5] == AF_PLUGIN && rnd() % 2) {
                    aa_u8 *q = n->data + at;
                    switch (rnd() % 5) {
                    case 0: put32(q + 12, rnd32() % 70000); break;
                    case 1: put32(q + 16, (aa_u32)st + rnd() % 600); break;
                    case 2: q[32 + 4 + rnd() % 8] = (aa_u8)rnd(); break;
                    default: { int i; for (i = rnd() % 5; i >= 0; i--) q[32 + 4 + (long)rnd() % (st - 4)] = (aa_u8)rnd(); }
                    }
                    put32(q + 32, aa_crc32(0, q + 36, st - 4)); put32(q + 28, aa_crc32(0, q, 28));
                }
                at += 32 + st;
            }
            e = restore(); CHECK(e == AA_OK); for (n = nodes; n; n = n->next) CHECK(!strstr(n->path, "..") && !strstr(n->path, "amiarca.t")); done();
        }
        free(keep);
    }
}

/* the same password, so only the plugin can notice that a block is from another archive */
static void t_moved(void)
{
    int e; long size; aa_u8 *other; struct node *n; aa_u32 st;
    source(3, 3000); opts(); bo.segsize = 1000000;
    rndid = 42; CHECK(save("XOR1", 1) == AA_OK); rndid = 0; done();
    n = segnode(0); size = n->size; other = malloc((size_t)size); memcpy(other, n->data, (size_t)size);
    CHECK(save("XOR1", 1) == AA_OK); done();
    n = segnode(0); CHECK(n->size == size && memcmp(other + 64 + 20, n->data + 64 + 20, 4));
    /* the block under the head of the other one, all checksums right */
    st = get32(n->data + 64 + 16);
    CHECK(st == get32(other + 64 + 16));
    memcpy(n->data + 64 + 32, other + 64 + 32, st);
    e = restore(); CHECK(e == AA_OK && !AA_CLEAN(&res) && !res.files); done();
    free(other);
}

static void t_password(void)
{
    static const struct { const char *in; int n; const char *out; } t[] = {
        { "sesame", 6, "sesame" }, { "sesame\nmore", 11, "sesame" }, { "sesame\r\n", 8, "sesame" }, { "\xEF\xBB\xBFsesame\n", 10, "sesame" },
        { " a b \n", 6, " a b " }, { "Schl\xC3\xBCssel", 10, "Schl\xFCssel" }, { "Schl\xFCssel\n", 10, "Schl\xFCssel" }, { "\xC3\xBF", 2, "\xFF" },
        { "\xC2\xA7", 2, "\xA7" }, { "ab\xC3", 3, "ab\xC3" },
        { "\xFF\xFEs\0e\0", 6, 0 }, { "\xFE\xFF\0s", 4, 0 }, { "s\0e\0s\0", 6, 0 }, { "\xE2\x82\xAC", 3, 0 }, { "o\xCC\x88", 3, 0 }, { "", 0, 0 }, { "\nx", 2, 0 } };
    char b[256], big[600]; const char *why; int i, n;
    for (i = 0; i < (int)(sizeof t / sizeof *t); i++) {
        why = 0; n = plugin_password(b, t[i].in, t[i].n, &why);
        if (t[i].out) CHECK(!why && n == (int)strlen(t[i].out) && !memcmp(b, t[i].out, (size_t)n)); else CHECK(!n && why);
    }
    memset(big, 'x', sizeof big);
    why = 0; CHECK(plugin_password(b, big, 255, &why) == 255 && !why); CHECK(!plugin_password(b, big, 256, &why) && why);
    for (i = 0; i < 256; i++) { big[2 * i] = (char)0xC3; big[2 * i + 1] = (char)0xA4; }
    why = 0; CHECK(plugin_password(b, big, 510, &why) == 255 && !why); CHECK(!plugin_password(b, big, 512, &why) && why);
}

/* memory and files fail at every single point */
static void t_fail(void)
{
    long i; int e, p;
    for (p = 0; p < 2; p++) for (i = 0; i < 400; i += SMALL ? 37 : 1) {
        source(2, 3000); opts(); emptydir("A"); reset();
        allocs = 0; failalloc = i;
        e = plugin_use(&bo, p ? "XOR1" : "RLE1", 0) ? aa_backup(&mfs, &menv, &bo, &res) : 99;
        failalloc = -1;
        CHECK(e == AA_OK || e == 99 || mcount("A") == 0 || res.has_end); done();
        if (e != AA_OK) { CHECK(save(p ? "XOR1" : "RLE1", 0) == AA_OK); done(); }
        allocs = 0; failalloc = i; e = restore(); failalloc = -1;
        CHECK(e != AA_OK || !AA_CLEAN(&res) || compare(0) == nfiles); done();
    }
}

int main(int ac, char **av)
{
    int rc = 0;
    plugin_init(&menv, &os_);
    aa_codec_loader(plugin_codec);
    if (!(scratch = malloc(100000))) return 20;
    if (ac == 5) {
        source(9, 90000); opts(); bo.segsize = (aa_u32)atol(av[4]); bo.blocksize = 65536;
        rc = save(av[3], 0) ? 20 : spill(av[2]); done();
    } else {
        t_trip(); printf("Round trip\n"); t_hidden(); printf("Hidden\n"); t_wrong(); printf("Passwords\n");
        t_faulty(); printf("Faulty plugins\n"); t_forged(); printf("Forged\n"); t_moved(); t_password(); printf("Moved, passwords from files\n"); t_fail();
        madd("P", AF_KIND_DIR, 0, 0); madd("P/RLE1.aap", AF_KIND_FILE, "x", 1); madd("P/xor1.AAP", AF_KIND_FILE, "x", 1);
        madd("P/..A1.aap", AF_KIND_FILE, "x", 1); madd("P/LONG1.aap", AF_KIND_FILE, "x", 1);
        CHECK(plugin_find(&mfs, "P", seen) == 2 && saw == 2); done();
        printf("test_plugin: %ld checks, %ld failures\n", checks, fails);
    }
    mclear(""); free(scratch); free(reported);
    return fails ? 20 : rc;
}
