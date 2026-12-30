/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * version.h -- einzige Stelle fuer Name und Versionsnummer. AA_BUILD_DATE
 * (tt.mm.jjjj) kommt vom Makefile.
 */
#ifndef AA_VERSION_H
#define AA_VERSION_H
#define AA_NAME     "AmiArca"
#define AA_VERSION  "0.1"
#define AA_STR2(x)  #x
#define AA_STR(x)   AA_STR2(x)
#ifdef AA_BUILD_DATE
#define AA_DATE     AA_STR(AA_BUILD_DATE)
#else
#define AA_DATE     "unbekannt"
#endif
#endif
