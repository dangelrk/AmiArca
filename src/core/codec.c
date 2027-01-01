/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * codec.c -- table of compression methods. A new method needs one line here
 * and a number in docs/archive-format.md, section 4.
 */
#include "core.h"
#include "lz4.h"
#include "arca.h"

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

static const char *const lz4_levels[] = { "fast", "best", 0 };

static long arca_pack_work(long bs, int level) { (void)level; return aa_arca_work(bs); }
static long arca_unpack_work(long bs) { (void)bs; return ARCA_UNWORK; }
static long arca_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work, int level,
                      const char *param)
{ (void)param; return aa_arca_pack(s, n, d, cap, work, level); }
static const char *const arca_levels[] = { "fast", "normal", "best", 0 };

static const struct aa_codec table[] = {
    { AF_LZ4, 0, "lz4", lz4_levels, 0, lz4_work, none_work, lz4_pack, lz4_unpack, 0 },
    { AF_ARCA, 0, "arca", arca_levels, 0, arca_pack_work, arca_unpack_work, arca_pack, aa_arca_unpack, 0 },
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

static void (*loader)(int id);
void aa_codec_loader(void (*load)(int id)) { loader = load; }
void aa_codec_need(aa_u32 methods)
{
    int m;
    for (m = 1; loader && m < AF_METHODS; m++) if (methods >> m & 1 && !aa_codec_find(m)) loader(m);
}

void aa_codec_unregister(int id)
{
    int i;
    for (i = 0; i < nextra; i++)
        if (extra[i]->id == id) { extra[i] = extra[--nextra]; return; }
}

void aa_compression_text(char *out, aa_u32 methods, aa_u32 detail)
{
    const struct aa_codec *c;
    int m = AF_METHODS - 1, i;
    aa_u8 d[4];
    /* the highest one; next to another method, LZ4 only packs the catalog */
    while (m && !(methods >> m & 1)) m--;
    if (!m) { strcpy(out, "store"); return; }
    c = aa_codec_find(m);
    if (c && strlen(c->name) < 24) strcpy(out, c->name);
    else if (m == AF_XPK) strcpy(out, "xpk");
    else if (m == AF_POWERPACKER) strcpy(out, "powerpacker");
    else if (m == AF_PLUGIN) strcpy(out, "plugin");
    else {
        strcpy(out, "method 00");
        out[7] = (char)('0' + m / 10); out[8] = (char)('0' + m % 10);
    }
    out += strlen(out);
    put32(d, detail);
    if (d[0]) {                         /* four characters */
        *out++ = ' ';
        for (i = 0; i < 4 && d[i] > ' ' && d[i] < 127; i++) *out++ = (char)d[i];
        *out = 0;
    } else if (c && c->levels) {
        for (i = 0; c->levels[i] && (aa_u32)i < detail; i++) ;
        if (c->levels[i] && strlen(c->levels[i]) < 12) { *out++ = ' '; strcpy(out, c->levels[i]); }
    }
}
