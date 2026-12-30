/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * alz4 -- kleiner eigener Packer/Entpacker fuer das LZ4-Blockformat
 * (Prototyp Phase 1). Nur Byte-Zugriffe bzw. gerade Adressen, daher auf dem
 * 68000 zulaessig, und auf allen Plattformen dieselben Ausgabebytes.
 * Eingabe hoechstens 65535+1 Byte.
 */
#ifndef ALZ4_H
#define ALZ4_H
#define ALZ4_HASHLOG 13
#define ALZ4_WORKSIZE ((1L << ALZ4_HASHLOG) * 2)
/* Rueckgabe: gepackte Laenge oder 0, wenn dstcap nicht reicht */
long alz4_pack(const unsigned char *src, long n, unsigned char *dst, long dstcap,
               unsigned short *work);
/* Rueckgabe: entpackte Laenge oder -1 bei defekten Daten */
long alz4_unpack(const unsigned char *src, long n, unsigned char *dst, long dstcap);
#ifdef AMIGA
long alz4_pack_68k(const unsigned char *src, long n, unsigned char *dst, long dstcap,
                   unsigned short *work);
long alz4_unpack_68k(const unsigned char *src, long n, unsigned char *dst, long dstcap);
unsigned long crc32_68k(unsigned long crc, const unsigned char *p, long words,
                        const unsigned long *tab);
#endif
#endif
