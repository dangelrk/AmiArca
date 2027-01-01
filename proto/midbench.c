/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * midbench.c -- times methods on the Amiga: midbench FILE OUTPUT METHOD...
 * lz4f lz4b mid1 mid2 mid3 or the name of an XPK module. Blocks of 64 KB, only
 * computing time.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include "core.h"
#include "lz4.h"
#define u8 mu8
#define u16 mu16
#define u32 mu32
#include "mid.h"
struct Device *TimerBase;
static struct timerequest treq;
static struct Library *xpk;
LONG XPack(__reg("a6") struct Library *, __reg("a0") struct TagItem *) = "\tjsr\t-42(a6)";
LONG XUnpack(__reg("a6") struct Library *, __reg("a0") struct TagItem *) = "\tjsr\t-48(a6)";
static unsigned long now(void) { struct EClockVal e; ReadEClock(&e); return e.ev_lo; }
#define BS 65536L
static u8 *a, *c, *d; static void *w, *uw;
static long pack(const char *m, long n)
{
    if (!strcmp(m, "lz4f")) return alz4_pack_68k(a, n, c, n - 1, w);
    if (!strcmp(m, "lz4b")) return aa_lz4_pack_hc(a, n, c, n - 1, w, 8);
    if (!strncmp(m, "mid", 3)) return mid_pack(a, n, c, n - 1, w, atoi(m + 3) + (strchr(m, 'h') ? 256 : 0));
    return -1;
}
static long unpack(const char *m, long r, long n)
{
    if (!strncmp(m, "lz4", 3)) return alz4_unpack_68k(c, r, d, n);
    if (!strncmp(m, "mid", 3)) return mid_unpack(c, r, d, n, uw);
    return -1;
}
#define XT(k, v) t->ti_Tag = 0x80005850UL + (k); t++->ti_Data = (ULONG)(v)
static long xp(int pk, const void *s, long n, void *o, long cap, const char *m)
{
    struct TagItem g[8], *t = g; static LONG got; LONG err;
    got = 0;
    XT(0x03, s); XT(0x20, n); XT(0x12, o); XT(0x21, cap); XT(0x22, &got);
    if (pk) { XT(0x2a, m); }
    t->ti_Tag = TAG_DONE;
    err = pk ? XPack(xpk, g) : XUnpack(xpk, g);
    return err ? 0 : got;
}
int main(int ac, char **av)
{
    unsigned long hz; struct EClockVal e; int i; FILE *o;
    if (ac < 4 || OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&treq, 0)) return 20;
    TimerBase = treq.tr_node.io_Device; hz = ReadEClock(&e);
    a = AllocMem(BS, 0); c = AllocMem(BS + 4096, 0); d = AllocMem(BS + 1024, 0); uw = AllocMem(MID_UNWORK, 0);
    if (!a || !c || !d || !uw || !(o = fopen(av[2], "w"))) return 20;
    for (i = 3; i < ac; i++) {
        const char *m = av[i]; int x = strncmp(m, "lz4", 3) && strncmp(m, "mid", 3), bad = 0;
        long ws = x ? 0 : m[0] == 'l' ? AA_LZ4_HCWORK(BS) : (long)sizeof(struct mid_work);
        unsigned long tp = 0, tu = 0, t; aa_u32 crc = 0; long in = 0, out = 0, n, r; FILE *f = fopen(av[1], "rb");
        if (!f) return 20;
        w = 0;
        if (ws && !(w = AllocMem(ws, 0))) { fprintf(o, "%s: no memory\n", m); fclose(f); continue; }
        if (x && !xpk && !(xpk = OpenLibrary("xpkmaster.library", 2))) { fprintf(o, "no XPK\n"); fclose(f); continue; }
        while ((n = (long)fread(a, 1, BS, f)) > 0) {
            Forbid();
            t = now();
            if (x) {
                r = xp(1, a, n, c, BS + 4096, m);
            } else r = pack(m, n);
            tp += now() - t;
            if (r > 0 && r < n) {
                crc = aa_crc32(crc, c, r);
                t = now();
                if (x) bad |= xp(0, c, r, d, BS + 1024, 0) != n;
                else bad |= unpack(m, r, n) != n;
                tu += now() - t;
                bad |= memcmp(a, d, n) != 0;
            } else r = n;
            Permit();
            in += n; out += r;
        }
        fclose(f);
        /* no floating point: its library is on disk */
#define KBS(t) ((t) >> 8 ? (unsigned long)in / 1024 * (hz >> 8) / ((t) >> 8) : 0)
        fprintf(o, "%-6s %8ld %3ld.%ld%%  pack %5lu KB/s  unpack %5lu KB/s  %08lx%s\n", m, out, out / (in / 1000) / 10, out / (in / 1000) % 10,
            KBS(tp), KBS(tu), crc, bad ? "  WRONG" : ""); fflush(o);
        if (w) FreeMem(w, ws);
    }
    fclose(o);
    if (xpk) CloseLibrary(xpk);
    return 0;
}
