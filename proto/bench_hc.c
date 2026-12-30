/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * bench_hc.c -- Tempo der gruendlichen LZ4-Stufe nach Suchtiefe (Amiga).
 *   bench_hc DATEI [MAXTIEFE]      Bloecke zu 64 KB; Tiefe 0 = schnelle Stufe
 */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "core.h"
#include "lz4.h"
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/timer.h>
struct Device *TimerBase;
static struct timerequest tr;

int main(int ac, char **av)
{
    aa_u8 *a = malloc(65536), *b = malloc(65536);
    aa_u16 *w = malloc((size_t)AA_LZ4_HCWORK(65536L));
    struct EClockVal e; unsigned long hz, t; int d, max = ac > 2 ? atoi(av[2]) : 16;
    if (!a || !b || !w || ac < 2) { printf("zu wenig Speicher\n"); return 20; }
    if (OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device; hz = ReadEClock(&e);
    for (d = 0; d <= max; d = d ? d * 2 : 1) {
        FILE *f = fopen(av[1], "rb"); long n, in = 0, out = 0; unsigned long sum = 0;
        if (!f) return 20;
        while ((n = (long)fread(a, 1, 65536, f)) > 0) {
            long r;
            ReadEClock(&e); t = e.ev_lo;
            r = d ? aa_lz4_pack_hc(a, n, b, n - 1, w, d) : alz4_pack_68k(a, n, b, n - 1, w);
            ReadEClock(&e); sum += e.ev_lo - t;
            in += n; out += r ? r : n;
        }
        fclose(f);
        printf("Tiefe %2d: %3ld.%ld %%  %5ld KB/s\n", d, out * 100 / in, out * 1000 / in % 10, in / (sum / (hz / 100) + 1) * 100 / 1024);
        fflush(stdout);
    }
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
