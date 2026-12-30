/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * alz4 -- small own packer/unpacker for the LZ4 block format
 * (phase 1 prototype). Byte accesses or even addresses only, so it is valid
 * on the 68000, and the same output bytes on all platforms.
 * Input at most 65535+1 bytes. The current version is in src/core/lz4.c.
 */
#ifndef ALZ4_H
#define ALZ4_H
#define ALZ4_HASHLOG 13
#define ALZ4_WORKSIZE ((1L << ALZ4_HASHLOG) * 2)
/* returns the packed length, or 0 if dstcap is too small */
long alz4_pack(const unsigned char *src, long n, unsigned char *dst, long dstcap,
               unsigned short *work);
/* returns the unpacked length, or -1 for damaged data */
long alz4_unpack(const unsigned char *src, long n, unsigned char *dst, long dstcap);
#ifdef AMIGA
long alz4_pack_68k(const unsigned char *src, long n, unsigned char *dst, long dstcap,
                   unsigned short *work);
long alz4_unpack_68k(const unsigned char *src, long n, unsigned char *dst, long dstcap);
unsigned long crc32_68k(unsigned long crc, const unsigned char *p, long words,
                        const unsigned long *tab);
#endif
#endif
