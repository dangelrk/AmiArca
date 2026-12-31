/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * lab.c -- what would which building block of a method of our own bring? Runs on the
 * host. Sizes are exact sums of code lengths plus tables, there is no real packer yet.
 *   lab FILE...      everything is joined and cut into blocks of 64 KB, like the archive
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8; typedef unsigned int u32;
#define BS 65536
#define HB 14
static int head[1 << HB], prev_[BS];
struct seq { int lit, len, off; };
static struct seq q[BS];
static u8 lits[BS];
static int nq, nl;
static long probes;             /* positions compared: stands for the time of the search */

static u32 h3(const u8 *p) { return ((u32)(p[0] << 16 | p[1] << 8 | p[2]) * 2654435761u) >> (32 - HB); }
static int mlen(const u8 *s, int a, int b, int n) { int k = 0; while (b + k < n && s[a + k] == s[b + k]) k++; return k; }

static int best(const u8 *s, int i, int n, int depth, int win, int rep, int *off)
{
    int c, bl = 0, gain = 0;
    *off = 0;
    if (i + 3 > n) return 0;
    if (rep && rep <= i) { int l = mlen(s, i - rep, i, n); probes++; if (l >= 2) { bl = l; *off = rep; gain = l * 8 - 4; } }
    for (c = head[h3(s + i)]; c >= 0 && depth-- && i - c <= win; c = prev_[c]) {
        int l = mlen(s, c, i, n), g, d = i - c, b = 0;
        probes++;
        while (d >> b) b++;
        g = l * 8 - b - 5;
        if (l >= 3 && (l > 3 || d < 2048) && g > gain) { gain = g; bl = l; *off = d; }
    }
    return bl;
}
static void put(const u8 *s, int i) { u32 h = h3(s + i); prev_[i] = head[h]; head[h] = i; }

static void parse(const u8 *s, int n, int depth, int lazy, int win, int userep, int skip)
{
    int i = 0, a = 0, rep = 0, k;
    memset(head, -1, sizeof head); nq = nl = 0;
    while (i + 3 <= n) {
        int o, l = best(s, i, n, depth, win, userep ? rep : 0, &o);
        put(s, i);
        if (l && lazy && l < 32 && i + 4 <= n) {
            int o2, l2 = best(s, i + 1, n, depth, win, userep ? rep : 0, &o2);
            if (l2 > l) l = 0;
        }
        if (!l) { i += 1 + (skip ? (i - a) >> 6 : 0); continue; }
        q[nq].lit = i - a; q[nq].len = l; q[nq].off = o == rep && userep ? 0 : o; nq++;
        memcpy(lits + nl, s + a, (size_t)(i - a)); nl += i - a;
        rep = o;
        for (k = 1; k < l; k++) if (i + k + 3 <= n && (depth > 1 || k == l - 2)) put(s, i + k);
        i += l; a = i;
    }
    q[nq].lit = n - a; q[nq].len = 0; q[nq].off = 0; nq++;
    memcpy(lits + nl, s + a, (size_t)(n - a)); nl += n - a;
}

/* bits of a Huffman code for these counts, lengths unlimited */
static long huff(const int *cnt, int n)
{
    long w[600], sum = 0; int k = 0, i;
    for (i = 0; i < n; i++) if (cnt[i]) w[k++] = cnt[i];
    if (k == 1) return w[0];
    while (k > 1) {
        int a = 0, b = 1; if (w[b] < w[a]) { a = 1; b = 0; }
        for (i = 2; i < k; i++) if (w[i] < w[a]) { b = a; a = i; } else if (w[i] < w[b]) b = i;
        w[a] += w[b]; sum += w[a]; w[b] = w[--k];
    }
    return sum;
}
static int cls(int v) { int b = 0; while (v >> b) b++; return b; }     /* 0 0, 1 1, 2-3 2, ... */
static int gamma_(int v) { return 2 * cls(v + 1) - 1; }
/* finer: two classes for each power of two from 4 on */
static int fine(int v, int *x) { int b = cls(v); if (v < 4) { *x = 0; return v; } *x = b - 2; return 2 * b - 2 + (v >> (b - 2) & 1); }

enum { FIXED, SEQ, FULL };
static long cost(int mode, int n)
{
    long bits = 0; int i, x;
    if (mode == FIXED) {        /* raw literals, fixed codes, offset low byte raw */
        for (i = 0; i < nq; i++) {
            bits += 1 + (q[i].lit ? gamma_(q[i].lit - 1) : 0);
            if (!q[i].len) break;
            bits += gamma_(q[i].len - 2) + 2;
            bits += !q[i].off ? 0 : q[i].off <= 256 ? 8 : q[i].off <= 4096 + 256 ? 12 : 16;
        }
        bits += 8L * nl;
    } else {
        int a[40] = {0}, b[40] = {0}, c[40] = {0}, l[256] = {0};
        for (i = 0; i < nq; i++) {
            a[fine(q[i].lit, &x)]++; bits += x;
            if (!q[i].len) break;
            b[fine(q[i].len - 2, &x)]++; bits += x;
            c[fine(q[i].off, &x)]++; bits += x;
        }
        bits += huff(a, 40) + huff(b, 40) + huff(c, 40) + 3 * 34 * 4;
        if (mode == FULL) {
            long h;
            for (i = 0; i < nl; i++) l[lits[i]]++;
            h = huff(l, 256) + 256 * 4;
            bits += h < 8L * nl ? h : 8L * nl;
        } else bits += 8L * nl;
    }
    bits = bits / 8 + 9;
    return bits < n ? bits : n;
}
/* LZ4 with the same matches, to compare */
static long lz4size(int n)
{
    long r = 0; int i;
    for (i = 0; i < nq; i++) { r += 1 + q[i].lit + (q[i].lit >= 15 ? 1 + (q[i].lit - 15) / 255 : 0);
        if (q[i].len) r += 2 + (q[i].len >= 19 ? 1 + (q[i].len - 19) / 255 : 0); }
    return r < n ? r : n;
}

int main(int ac, char **av)
{
    static const struct { const char *name; int depth, lazy, rep, skip; } P[] = {
        { "one try, skipping", 1, 0, 0, 1 }, { "one try", 1, 0, 0, 0 }, { "one try + repeat", 1, 0, 1, 0 }, { "2 tries + repeat", 2, 0, 1, 0 },
        { "4 tries + repeat", 4, 0, 1, 0 }, { "4 tries lazy", 4, 1, 1, 0 }, { "8 tries lazy", 8, 1, 1, 0 }, { "32 tries lazy", 32, 1, 1, 0 } };
    u8 *d = 0; long n = 0, p; int i, m;
    for (i = 1; i < ac; i++) { FILE *f = fopen(av[i], "rb"); long k; if (!f) continue; fseek(f, 0, SEEK_END); k = ftell(f); rewind(f);
        d = realloc(d, (size_t)(n + k + 1)); n += (long)fread(d + n, 1, (size_t)k, f); fclose(f); }
    printf("%ld bytes\n%-20s %8s %8s %8s %8s %8s %8s %9s\n", n, "search", "fixed", "seq", "full", "literal%", "seqs/KB", "tries/B", "(lz4)");
    for (i = 0; i < (int)(sizeof P / sizeof *P); i++) {
        long s[3] = {0}, z = 0, L = 0, Q = 0; probes = 0;
        for (p = 0; p < n; p += BS) {
            int k = (int)(n - p < BS ? n - p : BS);
            parse(d + p, k, P[i].depth, P[i].lazy, BS, P[i].rep, P[i].skip);
            for (m = 0; m < 3; m++) s[m] += cost(m, k);
            z += lz4size(k); L += nl; Q += nq;
        }
        printf("%-20s %7.1f%% %7.1f%% %7.1f%% %7.1f%% %8.1f %8.2f %8.1f%%\n", P[i].name, 100. * s[0] / n, 100. * s[1] / n, 100. * s[2] / n, 100. * L / n, 1024. * Q / n, (double)probes / n, 100. * z / n);
    }
    return 0;
}
