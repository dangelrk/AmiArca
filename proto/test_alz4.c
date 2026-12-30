/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * test_alz4.c -- prueft alz4 mit Randgroessen und defekten Daten.
 * Host: gegen die offizielle LZ4-Bibliothek. Amiga: C gegen Assembler.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "alz4.h"
#ifndef AMIGA
#include "lz4.h"
#endif
#define G 64
static unsigned long seed = 1;
static unsigned rnd(void) { seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL; return (unsigned)((seed >> 16) & 0x7fff); }
static long fails;
static void fail(const char *w, long n, int k) { if (fails++ < 10) printf("FEHLER %s n=%ld art=%d\n", w, n, k); }
static int guard(const unsigned char *p) { int i; for (i = 0; i < G; i++) if (p[i] != 0xA5) return 0; return 1; }

int main(int ac, char **av)
{
    static const long big[] = { 255, 256, 270, 1000, 4095, 16384, 32767, 32768, 65535, 65536 };
    unsigned char *a = malloc(65536), *c = malloc(65536 + 2 * G), *d = malloc(65536 + 2 * G);
    unsigned char *e = malloc(65536 + 2 * G);
    unsigned short *w = malloc(ALZ4_WORKSIZE);
    long n, i, r, u, cases = 0, bad; int k, s, rounds = ac > 1 ? atoi(av[1]) : 20;
    if (!a || !c || !d || !e || !w) { printf("zu wenig Speicher\n"); return 20; }
    for (s = 0; s < 80 + 10; s++) for (k = 0; k < 6; k++) {
        n = s < 80 ? s + 1 : big[s - 80];
        for (i = 0; i < n; i++)
            a[i] = k == 0 ? 0 : k == 1 ? (unsigned char)rnd() : k == 2 ? "abcabd"[rnd() % 6]
                 : k == 3 ? (unsigned char)(i & 7) : k == 4 ? (unsigned char)(rnd() % 40 ? (i > 300 ? a[i - 299] : i) : rnd())
                 : (unsigned char)((i / 700) & 1 ? rnd() : 7);
        memset(c, 0xA5, 65536 + 2 * G);
        r = alz4_pack(a, n, c + G, n - 1, w);
        cases++;
        if (!guard(c) || !guard(c + G + n - 1)) fail("pack schreibt ueber", n, k);
#ifdef AMIGA
        memset(e, 0xA5, 65536 + 2 * G);
        u = alz4_pack_68k(a, n, e + G, n - 1, w);
        if (u != r || memcmp(c, e, 65536 + 2 * G)) fail("asm-pack != c", n, k);
#endif
        if (!r) continue;
        memset(d, 0xA5, 65536 + 2 * G);
        if (alz4_unpack(c + G, r, d + G, n) != n || memcmp(d + G, a, n) || !guard(d) || !guard(d + G + n)) fail("unpack", n, k);
#ifdef AMIGA
        memset(d, 0xA5, 65536 + 2 * G);
        if (alz4_unpack_68k(c + G, r, d + G, n) != n || memcmp(d + G, a, n) || !guard(d) || !guard(d + G + n)) fail("asm-unpack", n, k);
#else
        if (LZ4_decompress_safe((char *)c + G, (char *)d + G, (int)r, (int)n) != n || memcmp(d + G, a, n)) fail("offizieller Entpacker", n, k);
        u = LZ4_compress_default((char *)a, (char *)e, (int)n, (int)(65536 + 2 * G));
        if (u > 0 && u < 65536 && (alz4_unpack(e, u, d + G, n) != n || memcmp(d + G, a, n))) fail("offizieller Packer", n, k);
#endif
        /* defekte Daten: nie ueber das Ziel hinaus schreiben */
        for (bad = 0; bad < rounds; bad++) {
            long cut = bad & 1 ? r : 1 + rnd() % r, r1;
            memcpy(e, c + G, r);
            for (i = 0; i < 1 + (bad & 3); i++) e[(rnd() * 32768UL + rnd()) % r] = (unsigned char)rnd();
            memset(d, 0xA5, 65536 + 2 * G);
            r1 = alz4_unpack(e, cut, d + G, n);
            if (!guard(d) || !guard(d + G + n)) fail("unpack defekt schreibt ueber", n, k);
#ifdef AMIGA
            memset(d, 0xA5, 65536 + 2 * G);
            if (alz4_unpack_68k(e, cut, d + G, n) != r1) fail("asm/c verschieden bei Defekt", n, k);
            if (!guard(d) || !guard(d + G + n)) fail("asm-unpack defekt schreibt ueber", n, k);
#else
            (void)r1;
#endif
            cases++;
        }
    }
    printf("alz4: %ld Faelle, %ld Fehler\n", cases, fails);
    return fails ? 20 : 0;
}
