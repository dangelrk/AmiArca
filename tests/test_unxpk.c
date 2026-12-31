/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * test_unxpk.c -- the unpackers for RAKE, NUKE and PowerPacker: blocks packed on the
 * Amiga (tests/data), then the same ones damaged. The buffers have exactly the right
 * size, so the sanitizers see every access outside.
 */
#include <stdio.h>
#include <stdlib.h>
#include "../src/host/unxpk.c"

static aa_u32 seed = 1;
static aa_u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static long checks, fails, survived;

static int try(int method, const aa_u8 *s, long n, long raw, aa_u32 crc)
{
    aa_u8 *a = malloc((size_t)n), *d = malloc((size_t)raw);
    long r;
    int ok;
    memcpy(a, s, (size_t)n);
    r = method == AF_XPK ? xpk_unpack(a, n, d, raw, 0) : pp_unpack(a, n, d, raw, 0);
    ok = r == raw && aa_crc32(0, d, raw) == crc;
    free(a); free(d);
    return ok;
}
/* only the packed data of a chunk, so that no checksum stops the damage */
static void chunk(int (*f)(const aa_u8 *, long, aa_u8 *, long), const aa_u8 *s, long n, long raw)
{
    aa_u8 *a, *d = malloc((size_t)raw);
    long k = rnd() % 4 ? n : (long)(rnd() % (aa_u32)n) + 1;
    int i;
    a = malloc((size_t)k);
    memcpy(a, s, (size_t)k);
    for (i = (int)(rnd() % 4); i >= 0; i--) a[rnd() % (rnd() & 1 ? (aa_u32)k : k < 8 ? (aa_u32)k : 8)] = (aa_u8)rnd();
    survived += f(a, k, d, raw);
    free(a); free(d);
}

int main(int ac, char **av)
{
    int i, round;
    for (i = 1; i < ac; i++) {
        static aa_u8 b[200000];
        FILE *f = fopen(av[i], "rb");
        long n, p = AF_SEGHEAD;
        if (!f) return 20;
        n = (long)fread(b, 1, sizeof b, f) - AF_SEGFOOT;
        fclose(f);
        while (p < n) {
            int method = b[p + 5];
            long raw = (long)get32(b + p + 12), st = (long)get32(b + p + 16);
            const aa_u8 *s = b + p + AF_BLKHEAD + 4;
            if (memcmp(b + p, "AAbk", 4)) return 20;
            if (method == AF_XPK || method == AF_POWERPACKER) {
                aa_u32 crc = get32(b + p + 24);
                checks++;
                if (!try(method, s, st - 4, raw, crc)) { fails++; printf("FAILED: %s at %ld\n", av[i], p); }
                for (round = 0; round < 3000; round++) {
                    if (method == AF_XPK) {
                        long at = 36, k = (long)get16(s + at + 4), rw = (long)get16(s + at + 6);
                        if (s[32] & 1 || s[at] != 1) break;
                        chunk(memcmp(s + 8, "RAKE", 4) ? nuke : rake, s + at + 8, k, rw);
                    } else {
                        aa_u8 *a = malloc((size_t)st - 4);
                        memcpy(a, s, (size_t)st - 4);
                        a[rnd() % (aa_u32)(st - 4)] = (aa_u8)rnd(); a[4 + rnd() % 8] ^= (aa_u8)(1u << rnd() % 3);
                        survived += try(method, a, st - 4, raw, crc);
                        free(a);
                    }
                    checks++;
                }
            }
            p += AF_BLKHEAD + st;
        }
    }
    printf("test_unxpk: %ld checks, %ld failures (%ld damaged ones came to an end)\n", checks, fails, survived);
    return fails || checks < 10000 ? 20 : 0;
}
