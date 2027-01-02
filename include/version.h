/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026-2027 Ronny Krueger
 *
 * version.h -- the only place for name and version number. AA_BUILD_DATE
 * (dd.mm.yyyy) comes from the Makefile.
 */
#ifndef AA_VERSION_H
#define AA_VERSION_H
#define AA_NAME     "AmiArca"
#define AA_VERSION  "0.3"
#define AA_STR2(x)  #x
#define AA_STR(x)   AA_STR2(x)
#ifdef AA_BUILD_DATE
#define AA_DATE     AA_STR(AA_BUILD_DATE)
#else
#define AA_DATE     "unknown"
#endif
#endif
