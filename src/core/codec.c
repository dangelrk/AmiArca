/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * codec.c -- Tabelle der Kompressionsverfahren. Ein neues Verfahren braucht
 * hier eine Zeile und eine Nummer in docs/archive-format.md, Abschnitt 4.
 */
#include "core.h"
#include "lz4.h"

static long none_work(long bs) { (void)bs; return 0; }

static long lz4_work(long bs, int level)
{ return level > 0 ? AA_LZ4_HCWORK(bs) : AA_LZ4_FASTWORK; }

static long lz4_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work, int level,
                     const char *param)
{
    (void)param;
    if (level > 0) return aa_lz4_pack_hc(s, n, d, cap, work, 8);
#ifdef AMIGA
    return alz4_pack_68k(s, n, d, cap, work);
#else
    return aa_lz4_pack_c(s, n, d, cap, work);
#endif
}

static long lz4_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work)
{
    (void)work;
#ifdef AMIGA
    return alz4_unpack_68k(s, n, d, cap);
#else
    return aa_lz4_unpack_c(s, n, d, cap);
#endif
}

static const struct aa_codec table[] = {
    { AF_LZ4, 0, "lz4", 2, 0, lz4_work, none_work, lz4_pack, lz4_unpack },
};

#define BUILTIN  ((int)(sizeof table / sizeof *table))
#define EXTERNAL 4
static const struct aa_codec *extra[EXTERNAL];
static int nextra;

const struct aa_codec *aa_codec_at(int i)
{
    if (i < 0) return 0;
    if (i < BUILTIN) return &table[i];
    return i - BUILTIN < nextra ? extra[i - BUILTIN] : 0;
}

const struct aa_codec *aa_codec_find(int id)
{
    const struct aa_codec *c;
    int i;
    for (i = 0; (c = aa_codec_at(i)) != 0; i++) if (c->id == id) return c;
    return 0;
}

int aa_codec_register(const struct aa_codec *c)
{
    if (c->id == AF_STORE || c->id >= AF_METHODS || aa_codec_find(c->id)) return AA_E_PARAM;
    if (nextra == EXTERNAL) return AA_E_LIMIT;
    extra[nextra++] = c;
    return AA_OK;
}

void aa_codec_unregister(int id)
{
    int i;
    for (i = 0; i < nextra; i++)
        if (extra[i]->id == id) { extra[i] = extra[--nextra]; return; }
}
