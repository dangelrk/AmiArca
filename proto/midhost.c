/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 * midhost.c -- what midbench must give: midhost FILE LEVEL... (4 or 4h) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#define u8 mu8
#define u16 mu16
#define u32 mu32
#include "mid.h"
int main(int ac, char **av)
{
    static mu8 a[65536], c[65536]; static struct mid_work w; int i; long n, r;
    for (i = 2; i < ac; i++) { FILE *f = fopen(av[1], "rb"); long in = 0, out = 0; aa_u32 crc = 0;
        while ((n = (long)fread(a, 1, 65536, f)) > 0) { r = mid_pack(a, n, c, n - 1, &w, atoi(av[i]) + (strchr(av[i], 'h') ? 256 : 0));
            if (r) crc = aa_crc32(crc, c, r); else r = n; in += n; out += r; }
        fclose(f); printf("mid%-4s %8ld %5.1f%% %08lx\n", av[i], out, 100. * out / in, (unsigned long)crc); }
    return 0;
}
