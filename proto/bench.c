/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * bench.c -- Kompressionsprototyp Phase 1 (Host und Amiga).
 *   bench DATEI BLOCK_KB [VERFAHREN ...]
 * Misst je Verfahren nur die Rechenzeit fuer Packen, Entpacken (samt
 * Vergleich ausserhalb der Zeitmessung) und den angeforderten Speicher.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zlib.h"
#include "lz4.h"
#include "alz4.h"

#ifdef AMIGA
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/timer.h>
struct Device *TimerBase;
static struct timerequest treq;
static unsigned long hz;
static void t_init(void)
{
    struct EClockVal e;
    if (OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&treq, 0)) exit(20);
    TimerBase = treq.tr_node.io_Device;
    hz = ReadEClock(&e);
}
static unsigned long t_now(void) { struct EClockVal e; ReadEClock(&e); return e.ev_lo; }
#else
#include <time.h>
static unsigned long hz = 1000000;
static void t_init(void) {}
static unsigned long t_now(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)((t.tv_sec & 2047) * 1000000ul + t.tv_nsec / 1000);
}
#endif

static long mem_now, mem_peak;
static voidpf za(voidpf o, uInt n, uInt s)
{
    long *p = malloc(n * s + 8); (void)o;
    if (!p) return 0;
    p[0] = n * s; mem_now += p[0]; if (mem_now > mem_peak) mem_peak = mem_now;
    return (char *)p + 8;
}
static void zf(voidpf o, voidpf q)
{
    long *p = (long *)((char *)q - 8); (void)o; mem_now -= p[0]; free(p);
}

static unsigned long crctab[256];
static void crcinit(void)
{
    unsigned long i, c; int k;
    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
        crctab[i] = c;
    }
}
static unsigned long mycrc(const unsigned char *p, long n)
{
    unsigned long c = 0xFFFFFFFFUL;
    while (n--) c = crctab[(unsigned char)c ^ *p++] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}

#ifdef AMIGA
static unsigned long tab2[512];
static unsigned long bsw(unsigned long v)
{ return (v << 24) | ((v & 0xff00) << 8) | ((v >> 8) & 0xff00) | (v >> 24); }
static void crc2init(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        tab2[256 + i] = bsw(crctab[i]);
        tab2[i] = bsw((crctab[i] >> 8) ^ crctab[crctab[i] & 255]);
    }
}
static unsigned long acrc(const unsigned char *p, long n)   /* n gerade */
{ return bsw(crc32_68k(0xFFFFFFFFUL, p, n / 2, tab2)) ^ 0xFFFFFFFFUL; }
#endif

struct meth { const char *name; int kind, level, wb, ml; };
static const struct meth M[] = {
    { "crc32", 0 }, { "zcrc32", 1 }, { "memcpy", 2 },
    { "acrc32", 6 }, { "alz4", 3 }, { "alz4asm", 7 }, { "lz4", 4 },
    { "z1w13m6", 5, 1, 13, 6 }, { "z1w14m7", 5, 1, 14, 7 }, { "z1w15m8", 5, 1, 15, 8 },
    { "z3w14m7", 5, 3, 14, 7 }, { "z6w14m7", 5, 6, 14, 7 }, { "z6w15m8", 5, 6, 15, 8 },
};

int main(int ac, char **av)
{
    long bs, total; int m, i;
    unsigned char *a, *c, *d; void *work;
    if (ac < 3) return 10;
    bs = atol(av[2]) * 1024;
    t_init(); crcinit();
#ifdef AMIGA
    crc2init();
#endif
#ifdef AMIGA
    printf("frei vor Puffern: %ld\n", (long)AvailMem(MEMF_ANY));
#endif
    a = malloc(bs); c = malloc(bs + bs / 200 + 64); d = malloc(bs);
    if (!a || !c || !d) { printf("zu wenig Speicher\n"); return 20; }
    printf("%-9s %3s %9s %6s %9s %9s %7s\n", "Verfahren", "KB", "Bytes", "%", "pack KB/s", "unp. KB/s", "RAM");
    for (m = 0; m < (int)(sizeof M / sizeof *M); m++) {
        const struct meth *q = &M[m];
        unsigned long tp = 0, tu = 0, t; long in = 0, out = 0, n, r; FILE *f; int bad = 0;
        for (i = 3; i < ac && strcmp(av[i], q->name); i++) ;
        if (ac > 3 && i == ac) continue;
        f = fopen(av[1], "rb"); if (!f) return 20;
        mem_peak = 0; work = 0;
        if (q->kind == 3 || q->kind == 7) { mem_peak = ALZ4_WORKSIZE; work = malloc(mem_peak); }
        if (q->kind == 4) { mem_peak = LZ4_sizeofState(); work = malloc(mem_peak); }
        if (mem_peak && !work) { printf("%s: kein Speicher\n", q->name); fclose(f); continue; }
        while ((n = (long)fread(a, 1, bs, f)) > 0) {
            volatile unsigned long x; z_stream z; long cap = n - 1;
            memset(&z, 0, sizeof z); z.zalloc = za; z.zfree = zf;
            in += n; r = 0;
            t = t_now();
            switch (q->kind) {
            case 0: x = mycrc(a, n); break;
            case 1: x = crc32(0, a, (uInt)n); break;
            case 2: memcpy(c, a, n); break;
            case 3: r = alz4_pack(a, n, c, cap, work); break;
            case 4: r = LZ4_compress_fast_extState(work, (char *)a, (char *)c, (int)n, (int)cap, 1); break;
#ifdef AMIGA
            case 6: x = acrc(a, n); tp += t_now() - t; if (x != mycrc(a, n)) { printf("acrc FALSCH\n"); bad = 1; } t = t_now(); break;
            case 7: r = alz4_pack_68k(a, n, c, cap, work); break;
#endif
            case 5:
                if (deflateInit2(&z, q->level, Z_DEFLATED, -q->wb, q->ml, Z_DEFAULT_STRATEGY) != Z_OK) { bad = 1; break; }
                z.next_in = a; z.avail_in = (uInt)n; z.next_out = c; z.avail_out = (uInt)cap;
                r = deflate(&z, Z_FINISH) == Z_STREAM_END ? (long)z.total_out : 0;
                deflateEnd(&z);
            }
            tp += t_now() - t;
            (void)x;
#ifdef AMIGA
            if (q->kind == 7) {     /* bytegleich mit der C-Fassung? */
                unsigned short *w2 = malloc(ALZ4_WORKSIZE); long r2;
                if (w2) {
                    r2 = alz4_pack(a, n, d, cap, w2); free(w2);
                    if (r2 != r || memcmp(c, d, r)) { printf("ASM != C (%ld/%ld)\n", r, r2); bad = 1; }
                }
            }
#endif
            if (bad) break;
            out += r ? r : n;
            if (r) {
                long k = -1;
                memset(d, 0, n);
                t = t_now();
                if (q->kind == 3) k = alz4_unpack(c, r, d, n);
#ifdef AMIGA
                else if (q->kind == 7) k = alz4_unpack_68k(c, r, d, n);
#endif
                else if (q->kind == 4) k = LZ4_decompress_safe((char *)c, (char *)d, (int)r, (int)n);
                else {
                    memset(&z, 0, sizeof z); z.zalloc = za; z.zfree = zf;
                    if (inflateInit2(&z, -15) == Z_OK) {
                        z.next_in = c; z.avail_in = (uInt)r; z.next_out = d; z.avail_out = (uInt)n;
                        if (inflate(&z, Z_FINISH) == Z_STREAM_END) k = (long)z.total_out;
                        inflateEnd(&z);
                    }
                }
                tu += t_now() - t;
                if (k != n || memcmp(a, d, n)) { printf("%s: ENTPACKEN FALSCH\n", q->name); bad = 1; break; }
            }
        }
        fclose(f); free(work);
        if (bad) { printf("%s: Fehler\n", q->name); continue; }
        total = in / 1024;
        /* KB/s mit einer Nachkommastelle, ohne Fliesskomma */
        {
            unsigned long p10 = tp ? (unsigned long)(((unsigned long long)total * 10 * hz) / tp) : 0;
            unsigned long u10 = tu ? (unsigned long)(((unsigned long long)total * 10 * hz) / tu) : 0;
            unsigned long pc = (unsigned long)(((unsigned long long)out * 1000) / in);
            printf("%-9s %3ld %9ld %3lu.%lu %7lu.%lu %7lu.%lu %7ld\n", q->name, bs / 1024, out,
                   pc / 10, pc % 10, p10 / 10, p10 % 10, u10 / 10, u10 % 10, mem_peak);
        }
        fflush(stdout);
    }
    return 0;
}
