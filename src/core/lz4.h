/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 */
#ifndef AA_LZ4_H
#define AA_LZ4_H
#define AA_LZ4_HASHLOG  13
#define AA_LZ4_FASTWORK ((1L << AA_LZ4_HASHLOG) * 2)
#define AA_LZ4_HCWORK(bs) (AA_LZ4_FASTWORK + (bs) * 2)
/* Packen: Laenge oder 0, wenn cap nicht reicht. Entpacken: Laenge oder -1. */
long aa_lz4_pack_c(const aa_u8 *src, long n, aa_u8 *dst, long cap, aa_u16 *work);
long aa_lz4_unpack_c(const aa_u8 *src, long n, aa_u8 *dst, long cap);
long aa_lz4_pack_hc(const aa_u8 *src, long n, aa_u8 *dst, long cap, aa_u16 *work, int depth);
#ifdef AMIGA
/* src gerade; dieselben Ergebnisse wie die C-Fassungen */
long alz4_pack_68k(const aa_u8 *src, long n, aa_u8 *dst, long cap, aa_u16 *work);
long alz4_unpack_68k(const aa_u8 *src, long n, aa_u8 *dst, long cap);
#endif
#endif
