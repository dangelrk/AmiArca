/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * test_mid.c -- packs files in blocks, unpacks, compares; damages every packed block.
 *   test_mid ROUNDS FILE...
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mid.h"
static u32 seed = 1;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static struct mid_work w;
static const int lv[4] = { 0, 1, 4, 4 + 256 };
/* buffers with guard zones, the Amiga has no sanitizer */
#define G 64
static u32 sum;
static long guard;
static u8 *get(long n) { u8 *p = malloc((size_t)n + 2 * G); memset(p, 0xA5, (size_t)n + 2 * G); return p + G; }
static void done(u8 *p, long n) { int i; for (i = 0; i < G; i++) if (p[-1 - i] != 0xA5 || p[n + i] != 0xA5) { guard++; break; } free(p - G); }
static long total, out[4], bad, came;
static void block(const u8 *s, long n, int rounds)
{
    u8 *in = get(n), *u = get(MID_UNWORK);
    int l, k, i;
    memcpy(in, s, (size_t)n);
    total += n;
    for (l = 1; l < 4; l++) {
        u8 *p = get(n), *c, *d = get(n);
        long r = mid_pack(in, n, p, n - 1, &w, lv[l]), z;
        out[l] += r ? r : n;
        if (r) {
            for (z = 0; z < r; z++) sum = (sum << 5 | sum >> 27) ^ p[z];
            c = get(r); memcpy(c, p, (size_t)r);
            if (mid_unpack(c, r, d, n, u) != n || memcmp(d, in, (size_t)n)) { if (bad++ < 5) printf("WRONG: level %d, %ld bytes\n", l, n); }
            done(c, r);
            for (k = 0; k < rounds; k++) {
                z = rnd() % 4 ? r : (long)(rnd() % (u32)r) + 1;
                c = get(z); memcpy(c, p, (size_t)z);
                for (i = (int)(rnd() % 3); i >= 0; i--) c[rnd() % (u32)(rnd() & 1 && z > 60 ? 60 : z)] ^= (u8)(1 << rnd() % 8);
                came += mid_unpack(c, z, d, rnd() % 8 ? n : (long)(rnd() % (u32)n), u) >= 0;
                done(c, z);
            }
        }
        done(p, n); done(d, n);
    }
    done(in, n); done(u, MID_UNWORK);
}
int main(int ac, char **av)
{
    static u8 b[65536]; int i; long n;
    for (i = 2; i < ac; i++) { FILE *f = fopen(av[i], "rb"); if (!f) continue; while ((n = (long)fread(b, 1, sizeof b, f)) > 0) block(b, n, atoi(av[1])); fclose(f); }
    for (i = 0; i < 3000 && atoi(av[1]); i++) {         /* small and odd ones */
        long k; int m = (int)(rnd() % 3) + 1; n = (long)(rnd() % 3000) + 1;
        for (k = 0; k < n; k++) b[k] = m == 1 ? (u8)(rnd() % 3) : m == 2 ? (u8)(k / 100) : (k > 40 && rnd() % 9) ? b[k - 1 - (long)(rnd() % 4) * 13] : (u8)rnd();
        block(b, n, 3);
    }
    for (i = 1; i < 4; i++) printf("level %d: %ld of %ld bytes, %ld permille\n", i, out[i], total, out[i] / (total / 1000));
    printf("%ld wrong, %ld damaged ones came to an end\n", bad, came);
    printf("packed data %08lx, %ld broken guard zones\n", (unsigned long)sum, guard);
    return bad || guard;
}
