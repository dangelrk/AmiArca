/* SPDX-License-Identifier: MIT
 * Copyright (C) 2027 Ronny Krueger
 *
 * aaptest.c -- tests a plugin without AmiArca. Compile it together with the plugin:
 *     cc -I../include -o aaptest aaptest.c myplugin.c && ./aaptest
 * Works on a PC and on the Amiga. On a PC, add -fsanitize=address,undefined if you can.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "amiarca_plugin.h"

#ifdef AAP_AMIGA
extern const struct aap_plugin aap_plugin;
#define ROUNDS 20
#else
const struct aap_plugin *aap_get(void);
#define ROUNDS 2000
#endif

#define MAXN  65536L
#define GUARD 64
static long checks, fails, inuse, calls, failat = -1;
static const struct aap_plugin *p;
#define CHECK(c, what) do { checks++; if (!(c) && fails++ < 20) printf("FAILED: %s (line %d)\n", what, __LINE__); } while (0)

static unsigned long seed = 1;
static unsigned rnd(void) { seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL; return (unsigned)(seed >> 16) & 0x7FFF; }

static void *t_alloc(aap_u32 n) { void *q = calls++ == failat ? 0 : malloc(n); if (q) { inuse += (long)n; memset(q, 0xA5, n); } return q; }
static void t_free(void *q, aap_u32 n) { if (q) { inuse -= (long)n; free(q); } }
static aap_s32 t_random(void *b, aap_u32 n) { aap_u8 *d = b; while (n--) *d++ = (aap_u8)(rnd() >> 3); return 0; }
/* stand-in for the methods of AmiArca: leaves out zeros at the end. Like them, it fails at times */
static aap_s32 t_pack(aap_s32 m, aap_s32 lv, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    (void)lv;
    while (n > 1 && !s[n - 1]) n--;
    if (m < 1 || m > 2 || n + 1 > cap) return 0;
    d[0] = 0x77; memcpy(d + 1, s, (size_t)n);
    return n + 1;
}
static aap_s32 t_unpack(aap_s32 m, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    (void)m;
    if (n < 2 || s[0] != 0x77 || n - 1 > cap) return AAP_E_DATA;
    memcpy(d, s + 1, (size_t)(n - 1)); memset(d + n - 1, 0, (size_t)(cap - n + 1));
    return cap;
}
static const struct aap_host host = { AAP_API, sizeof(struct aap_host), t_alloc, t_free, t_random, t_pack, t_unpack };

static void *start(int packing, int level, const char *pw, aap_s32 *err)
{
    struct aap_open o;
    char b[256];
    void *t;
    memset(&o, 0, sizeof o);
    o.size = sizeof o; o.blocksize = MAXN; o.packing = packing; o.level = packing ? level : 0; o.version = p->version;
    strcpy(b, pw);
    if (p->flags & AAP_SECRET) { o.secret = (const aap_u8 *)b; o.secretlen = (aap_s32)strlen(b); }
    *err = 0;
    t = p->open(&host, &o, err);
    memset(b, 0, sizeof b);             /* the plugin may not use it any more */
    return t;
}

static void fill(aap_u8 *d, long n, int kind)
{
    long i;
    for (i = 0; i < n; i++)
        d[i] = (aap_u8)(kind == 0 ? 0 : kind == 1 ? rnd() >> 3 : kind == 2 ? (unsigned)"abcabd"[rnd() % 6] : i / 700 & 1 ? rnd() >> 3 : 7);
}
static int guarded(const aap_u8 *d, long n) { int i; for (i = 0; i < GUARD; i++) if (d[n + i] != 0xEE) return 0; return 1; }

static aap_u8 *raw, *pk, *out;

/* one block there and back */
static void trip(void *a, void *b, long n, aap_u32 number)
{
    struct aap_block x;
    int always = (p->flags & AAP_ALWAYS) != 0;
    long cap = always ? n + (long)p->expand : n - 1, k, r;
    aap_u32 crc = (aap_u32)rnd() << 15 ^ rnd();
    if (cap < 1) return;
    memset(pk, 0xEE, (size_t)(cap + GUARD)); memset(out, 0xEE, (size_t)(n + GUARD));
    memcpy(out, raw, (size_t)n);
    memset(&x, 0, sizeof x);
    x.number = number; x.crc = crc; x.type = AAP_DATA; x.archive = 0x12345678;
    k = p->pack(a, &x, raw, (aap_s32)n, pk, (aap_s32)cap);
    CHECK(!memcmp(raw, out, (size_t)n), "pack() changed its input");
    CHECK(guarded(pk, cap), "pack() wrote beyond cap");
    CHECK(k >= 0 && k <= cap, "pack() returned a wrong length");
    CHECK(k > 0 || !always, "AAP_ALWAYS, but pack() failed");
    if (k <= 0 || k > cap) return;
    memset(out, 0xEE, (size_t)(n + GUARD));
    r = p->unpack(b, &x, pk, (aap_s32)k, out, (aap_s32)n);
    CHECK(guarded(out, n), "unpack() wrote beyond cap");
    CHECK(r == n && !memcmp(raw, out, (size_t)n), "the data came back different");
    CHECK(x.crc == crc, "unpack() did not put the checksum back");
}

int main(void)
{
    static const long sizes[] = { 1, 2, 3, 4, 7, 8, 9, 127, 128, 129, 130, 131, 255, 256, 257, 1000, 16384, 32768, 65535, 65536 };
    int i, kind, lv, n = 0;
    aap_s32 err;
    void *a, *b;
#ifdef AAP_AMIGA
    p = &aap_plugin;
#else
    p = aap_get();
#endif
    while (p->levels && p->levels[n]) n++;
    CHECK(p->magic == AAP_MAGIC && p->api == AAP_API && p->size == sizeof *p, "magic, api or size");
    for (i = 0; i < 4; i++) CHECK((p->id[i] >= 'A' && p->id[i] <= 'Z') || (p->id[i] >= '0' && p->id[i] <= '9'), "id");
    CHECK(p->expand <= AAP_EXPANDMAX && p->version <= 65535 && p->name && p->info, "description");
    CHECK(!(p->flags & AAP_SECRET) || p->flags & AAP_ALWAYS, "AAP_SECRET without AAP_ALWAYS");
    CHECK(!p->deflevel || (p->deflevel > 0 && p->deflevel < n), "deflevel");
    raw = malloc(MAXN + GUARD); out = malloc(MAXN + GUARD); pk = malloc(MAXN + AAP_EXPANDMAX + GUARD);
    if (!raw || !out || !pk) { printf("not enough memory\n"); return 20; }
    printf("%.4s: %s\n", p->id, p->name);

    for (lv = 0; lv < (n ? n : 1); lv++) {
        a = start(1, lv, "secret", &err); b = start(0, 0, "secret", &err);
        CHECK(a && b, "open() failed");
        if (!a || !b) return 20;
        for (kind = 0; kind < 4; kind++) for (i = 0; i < (int)(sizeof sizes / sizeof *sizes); i++) {
            fill(raw, sizes[i], kind);
            /* numbers up and down: blocks must not depend on each other */
            trip(a, b, sizes[i], (aap_u32)(i & 1 ? 1000 - i : i));
        }
        p->close(a); p->close(b);
        CHECK(!inuse, "close() did not free everything");
    }

    /* data nobody made: an error or nonsense, but no crash and nothing beyond cap */
    a = start(1, 0, "secret", &err); b = start(0, 0, "secret", &err);
    for (i = 0; i < ROUNDS; i++) {
        struct aap_block x;
        long len = 1 + rnd() % 3000, cap = p->flags & AAP_ALWAYS ? len + (long)p->expand : len, k, r;
        aap_u8 *in;
        fill(raw, len, i & 3); memset(pk, 0, (size_t)cap);
        memset(&x, 0, sizeof x);
        x.number = (aap_u32)i; x.crc = 1; x.type = AAP_DATA;
        k = p->pack(a, &x, raw, (aap_s32)len, pk, (aap_s32)cap);
        if (k <= 0 || i % 5 == 0) { k = len; fill(pk, k, 1); }
        else if (i % 5 == 1) k = 1 + rnd() % k;
        else for (r = 1 + rnd() % 4; r; r--) pk[(long)rnd() % k] = (aap_u8)(rnd() >> 3);
        if (!(in = malloc((size_t)k))) break;           /* of exactly this size, for the sanitizer */
        memcpy(in, pk, (size_t)k); memset(out, 0xEE, (size_t)(len + GUARD));
        r = p->unpack(b, &x, in, (aap_s32)k, out, (aap_s32)len);
        CHECK(guarded(out, len) && r <= len, "damaged data: written beyond cap");
        free(in);
    }
    p->close(a); p->close(b);

    if (p->flags & AAP_SECRET) {
        struct aap_block x;
        int noticed = 0;
        fill(raw, 1000, 2);
        for (i = 0; i < 20; i++) {
            char w[16];
            sprintf(w, "wrong%d", i);
            a = start(1, 0, "secret", &err); b = start(0, 0, w, &err);
            memset(&x, 0, sizeof x);
            x.number = 5; x.crc = 1; x.type = AAP_DATA;
            if (!b) noticed += err == AAP_E_SECRET;
            else {
                long k = p->pack(a, &x, raw, 1000, pk, 1000 + (aap_s32)p->expand);
                noticed += k > 0 && p->unpack(b, &x, pk, (aap_s32)k, out, 1000) == AAP_E_SECRET;
                p->close(b);
            }
            p->close(a);
        }
        CHECK(noticed >= 19, "a wrong password does not give AAP_E_SECRET");
        /* the same password, but the block is from another archive, another place or the other list */
        a = start(1, 0, "secret", &err); b = start(0, 0, "secret", &err);
        for (noticed = i = 0; a && b && i < 3; i++) {
            long k;
            memset(&x, 0, sizeof x);
            x.number = 5; x.crc = 1; x.type = AAP_DATA; x.archive = 77;
            k = p->pack(a, &x, raw, 1000, pk, 1000 + (aap_s32)p->expand);
            if (!i) x.archive++;
            if (i == 1) x.number++;
            if (i == 2) x.type = AAP_LIST;
            noticed += k > 0 && p->unpack(b, &x, pk, (aap_s32)k, out, 1000) < 0;
        }
        if (a) p->close(a);
        if (b) p->close(b);
        if (noticed < 3) printf("Note: blocks can be moved to another place or archive without being noticed\n");
    }

    /* every request for memory fails once */
    for (i = 0; i < 50; i++) {
        struct aap_block x;
        long k = 0;
        calls = 0; failat = i;
        fill(raw, 5000, 2); memset(&x, 0, sizeof x); x.number = 1; x.crc = 1; x.type = AAP_DATA;
        if ((a = start(1, 0, "secret", &err)) != 0) { k = p->pack(a, &x, raw, 5000, pk, 5000 + (aap_s32)p->expand); p->close(a); }
        else CHECK(err < 0, "open() failed without an error");
        if ((b = start(0, 0, "secret", &err)) != 0) { if (k > 0) p->unpack(b, &x, pk, (aap_s32)k, out, 5000); p->close(b); }
        else CHECK(err < 0, "open() failed without an error");
        CHECK(!inuse, "memory lost after an error");
        if (calls <= i) break;
    }
    free(raw); free(pk); free(out);
    printf("%ld checks, %ld failures\n", checks, fails);
    return fails ? 20 : 0;
}
