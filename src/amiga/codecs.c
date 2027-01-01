/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * codecs.c -- external compression: xpkmaster.library (method 3) and
 * powerpacker.library (method 4). Both are optional and only opened when an
 * archive needs them. The few constants are taken from xpk/xpk.h 4.19 and
 * libraries/ppbase.h 1.6, so that building needs no further packages.
 */
#include <exec/memory.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <string.h>
#include "amifs.h"

int amicodec_error;

/* Both packers want more room than the block may take in the end */
static long pack_work(long bs, int level) { (void)level; return bs + bs / 32 + 1024; }
static long no_work(long bs) { (void)bs; return 0; }

/* ---- XPK ---------------------------------------------------------------------- */
#define XTAG(a)         (TAG_USER + ('X' << 8) + 'P' + (a))
#define XPK_InBuf       XTAG(0x03)
#define XPK_OutBuf      XTAG(0x12)
#define XPK_InLen       XTAG(0x20)
#define XPK_OutBufLen   XTAG(0x21)
#define XPK_GetOutLen   XTAG(0x22)
#define XPK_PackMethod  XTAG(0x2a)
#define XPK_PackMode    XTAG(0x2c)
#define XPK_PassRequest XTAG(0x42)
#define XPK_ChunkReport XTAG(0x44)
#define XPK_MARGIN      256

static struct Library *xpk;
LONG __XpkPack(__reg("a6") struct Library *, __reg("a0") struct TagItem *) = "\tjsr\t-42(a6)";
LONG __XpkUnpack(__reg("a6") struct Library *, __reg("a0") struct TagItem *) = "\tjsr\t-48(a6)";

static struct TagItem *tag(struct TagItem *t, ULONG id, ULONG data)
{
    t->ti_Tag = id; t->ti_Data = data;
    return t + 1;
}

static long x_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work, int level, const char *param)
{
    struct TagItem tags[10], *t = tags;
    LONG out = 0;
    t = tag(t, XPK_InBuf, (ULONG)s);
    t = tag(t, XPK_InLen, (ULONG)n);
    t = tag(t, XPK_OutBuf, (ULONG)work);
    t = tag(t, XPK_OutBufLen, (ULONG)(n + n / 32 + 1024));
    t = tag(t, XPK_GetOutLen, (ULONG)&out);
    t = tag(t, XPK_PackMethod, (ULONG)param);
    if (level) t = tag(t, XPK_PackMode, (ULONG)level);
    t = tag(t, XPK_ChunkReport, FALSE);
    tag(t, TAG_DONE, 0);
    amicodec_error = (int)__XpkPack(xpk, tags);
    if (amicodec_error || out <= 0 || out > cap) return 0;
    CopyMem(work, d, (ULONG)out);
    return out;
}

static long x_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work)
{
    struct TagItem tags[8], *t = tags;
    LONG out = 0;
    (void)work;
    if (n < 36 || memcmp(s, "XPKF", 4)) return -1;
    t = tag(t, XPK_InBuf, (ULONG)s);
    t = tag(t, XPK_InLen, (ULONG)n);
    t = tag(t, XPK_OutBuf, (ULONG)d);
    t = tag(t, XPK_OutBufLen, (ULONG)(cap + XPK_MARGIN));
    t = tag(t, XPK_GetOutLen, (ULONG)&out);
    t = tag(t, XPK_PassRequest, FALSE);
    tag(t, TAG_DONE, 0);
    amicodec_error = (int)__XpkUnpack(xpk, tags);
    return amicodec_error || out > cap ? -1 : out;
}

static const struct aa_codec xpk_codec =
    { AF_XPK, 1, "xpk", 0, XPK_MARGIN, pack_work, no_work, x_pack, x_unpack, 0 };

int amicodec_check_xpk(const char *module)
{
    static const char text[] = "AmiArca AmiArca AmiArca AmiArca AmiArca AmiArca AmiArca AmiArca "
                               "AmiArca AmiArca AmiArca AmiArca AmiArca AmiArca AmiArca AmiArca ";
    long n = pack_work(1024, 0);
    aa_u8 *w;
    int ok;
    amicodec_load(AF_XPK);
    if (!xpk || !(w = AllocMem(2 * n, MEMF_ANY))) return 0;
    memset(w, 0, 1024);
    memcpy(w, text, sizeof text);
    x_pack(w, 1024, w + n, 1, w + n, 0, module);        /* only the error code counts */
    ok = !amicodec_error;
    FreeMem(w, 2 * n);
    return ok;
}

/* ---- PowerPacker ------------------------------------------------------------------ */
static struct Library *pp;
static APTR crunch;             /* kept from block to block */
static int crunchlevel;
APTR __ppAlloc(__reg("a6") struct Library *, __reg("d0") ULONG, __reg("d1") ULONG, __reg("a0") APTR, __reg("a1") APTR) = "\tjsr\t-96(a6)";
void __ppFree(__reg("a6") struct Library *, __reg("a0") APTR) = "\tjsr\t-102(a6)";
ULONG __ppCrunch(__reg("a6") struct Library *, __reg("a0") APTR, __reg("a1") UBYTE *, __reg("d0") ULONG) = "\tjsr\t-108(a6)";
void __ppDecrunch(__reg("a6") struct Library *, __reg("a0") const UBYTE *, __reg("a1") UBYTE *, __reg("a2") const ULONG *, __reg("d0") ULONG) = "\tjsr\t-36(a6)";

/* offsets PowerPacker uses for its five levels, stored in the file */
static const ULONG efficiency[5] = { 0x09090909, 0x090A0A0A, 0x090A0B0B, 0x090A0C0C, 0x090A0C0D };
static const char *const pp_levels[] = { "fast", "mediocre", "good", "very good", "best", 0 };

static long p_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work, int level, const char *param)
{
    ULONG k;
    (void)param;
    if (level > 4) level = 4;
    if (n < 64) return 0;
    if (!crunch || crunchlevel != level) {
        if (crunch) __ppFree(pp, crunch);
        crunch = __ppAlloc(pp, (ULONG)level, 1 /* medium speedup buffer */, 0, 0);
        crunchlevel = level;
        if (!crunch) return 0;
    }
    CopyMem((APTR)s, work, (ULONG)n);
    k = __ppCrunch(pp, crunch, work, (ULONG)n);
    if (!k || k == ~0UL || k > (ULONG)n || (long)k + 8 > cap) return 0;
    memcpy(d, "PP20", 4);
    *(ULONG *)(d + 4) = efficiency[level];
    CopyMem(work, d + 8, k);
    return (long)k + 8;
}

static long p_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work)
{
    ULONG len;
    int i;
    (void)work;
    if (n < 16 || (n | (long)s) & 3 || memcmp(s, "PP20", 4)) return -1;
    for (i = 4; i < 8; i++) if (s[i] < 8 || s[i] > 15) return -1;
    len = *(const ULONG *)(s + n - 4) >> 8;
    if ((long)len != cap) return -1;
    __ppDecrunch(pp, s + n, d, (const ULONG *)(s + 4), 4 /* no colour effect */);
    return (long)len;
}

static const struct aa_codec pp_codec =
    { AF_POWERPACKER, 1, "powerpacker", pp_levels, 8, pack_work, no_work, p_pack, p_unpack, 0 };

/* ---- loading ------------------------------------------------------------------------ */
void amicodec_load(int id)
{
    if (id == AF_XPK && !xpk && (xpk = OpenLibrary("xpkmaster.library", 2)) != 0) aa_codec_register(&xpk_codec);
    if (id == AF_POWERPACKER && !pp && (pp = OpenLibrary("powerpacker.library", 35)) != 0) aa_codec_register(&pp_codec);
}

void amicodec_free(void)
{
    aa_codec_unregister(AF_XPK);
    aa_codec_unregister(AF_POWERPACKER);
    if (crunch) __ppFree(pp, crunch);
    if (pp) CloseLibrary(pp);
    if (xpk) CloseLibrary(xpk);
    crunch = 0; pp = xpk = 0;
}
