/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * crc32.c -- CRC32 as in ZIP/gzip/PNG. On the Amiga crc32_68k() (aa_68k.s)
 * works on words, with the intermediate value byte-swapped.
 */
#include "core.h"

static aa_u32 tab[256];
static int ready;

#ifdef AMIGA
aa_u32 crc32_68k(aa_u32 crc, const aa_u8 *p, long words, const aa_u32 *tab);
static aa_u32 tab2[512];
static aa_u32 swab(aa_u32 v)
{ return (v << 24) | ((v & 0xff00) << 8) | ((v >> 8) & 0xff00) | (v >> 24); }
#endif

static void init(void)
{
    aa_u32 i, c;
    int k;
    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
        tab[i] = c;
    }
#ifdef AMIGA
    for (i = 0; i < 256; i++) {
        tab2[256 + i] = swab(tab[i]);
        tab2[i] = swab((tab[i] >> 8) ^ tab[tab[i] & 255]);
    }
#endif
    ready = 1;
}

aa_u32 aa_crc32(aa_u32 crc, const void *q, long n)
{
    const aa_u8 *p = q;
    if (!ready) init();
    crc = ~crc;
#ifdef AMIGA
    if (n > 0 && ((unsigned long)p & 1)) { crc = tab[(crc ^ *p++) & 255] ^ (crc >> 8); n--; }
    if (n >= 2) {
        long w = n >> 1;
        crc = swab(crc);
        while (w) {             /* the loop counter has 16 bits */
            long k = w > 32768 ? 32768 : w;
            crc = crc32_68k(crc, p, k, tab2);
            p += k * 2; w -= k;
        }
        crc = swab(crc);
        n &= 1;
    }
#endif
    while (n-- > 0) crc = tab[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}
