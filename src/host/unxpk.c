/* SPDX-License-Identifier: GPL-3.0-only AND BSD-2-Clause
 * Copyright (C) 2026 Ronny Krueger
 *
 * unxpk.c -- unpacks on a PC what xpkmaster.library (modules RAKE and NUKE) and
 * powerpacker.library have packed on the Amiga. Packing is not possible here.
 * The formats were taken from "ancient" (https://github.com/temisu/ancient),
 * rewritten in C. Its licence:
 *
 * BSD 2-Clause License
 *
 * Copyright (c) 2017-2026, Teemu Suutari
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * * Redistributions of source code must retain the above copyright notice, this
 *   list of conditions and the following disclaimer.
 *
 * * Redistributions in binary form must reproduce the above copyright notice,
 *   this list of conditions and the following disclaimer in the documentation
 *   and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#include "core.h"
#include "unxpk.h"

/* ---- streams: an error yields zeros and sets bad, every loop looks at it ---------- */
struct in { const aa_u8 *p; long lo, hi; int bad; };    /* unread: p[lo] to p[hi - 1] */
struct bits { aa_u32 v; int n; };

static aa_u32 front(struct in *i)
{
    if (i->lo >= i->hi) { i->bad = 1; return 0; }
    return i->p[i->lo++];
}
static aa_u32 back(struct in *i)
{
    if (i->lo >= i->hi) { i->bad = 1; return 0; }
    return i->p[--i->hi];
}
/* bits from big endian words of w bits, the highest one first */
static aa_u32 high(struct in *i, struct bits *b, int w, int count)
{
    aa_u32 r = 0;
    int k;
    while (count) {
        if (!b->n) { b->v = 0; for (k = 0; k < w; k += 8) b->v = b->v << 8 | front(i); b->n = w; }
        k = count < b->n ? count : b->n;
        b->n -= k; count -= k;
        r = r << k | (b->v >> b->n & ((1u << k) - 1));
    }
    return r;
}

/* ---- RAKE: one byte stream backwards, one bit stream forwards; output backwards ------ */
static const aa_u8 rake_len[255 * 2] = {        /* bits of the code, value; codes in rising order */
    1,0x01, 3,0x03, 5,0x05, 6,0x09, 7,0x0C, 9,0x13, 12,0x34, 18,0xC0, 18,0xC2, 18,0xC3, 18,0xC6, 16,0x79,
    18,0xC7, 18,0xD6, 18,0xD7, 18,0xD8, 17,0xA8, 17,0x92, 17,0x8A, 17,0x82, 16,0x6C, 17,0x94, 18,0xDA, 18,0xCA,
    16,0x7B, 13,0x36, 13,0x39, 13,0x48, 14,0x49, 14,0x50, 15,0x62, 15,0x5E, 16,0x6F, 17,0x83, 17,0x87, 15,0x56,
    11,0x21, 12,0x31, 13,0x38, 13,0x3D, 8,0x0F, 4,0x04, 6,0x08, 10,0x1C, 12,0x27, 13,0x42, 13,0x3A, 12,0x30,
    12,0x32, 9,0x16, 8,0x11, 7,0x0B, 5,0x06, 10,0x19, 10,0x1A, 10,0x18, 11,0x26, 17,0x98, 17,0x99, 17,0x9B,
    17,0x9E, 17,0x9F, 17,0xA6, 16,0x73, 17,0x7F, 17,0x81, 17,0x84, 17,0x85, 15,0x5D, 14,0x4D, 14,0x4F, 13,0x45,
    13,0x3C, 9,0x17, 10,0x1D, 12,0xFF, 13,0x41, 17,0x8C, 18,0xAA, 19,0xDB, 19,0xDC, 16,0x77, 15,0x63, 16,0x7C,
    16,0x76, 16,0x71, 16,0x7D, 12,0x2C, 13,0x3B, 16,0x7A, 16,0x75, 15,0x55, 15,0x60, 16,0x74, 17,0xA4, 18,0xAB,
    18,0xAC, 7,0x0A, 6,0x07, 9,0x15, 11,0x20, 11,0x24, 10,0x1B, 8,0x10, 9,0x12, 12,0x33, 14,0x4B, 15,0x53,
    19,0xDD, 19,0xDE, 18,0xAD, 19,0xDF, 19,0xE0, 18,0xAE, 17,0x88, 18,0xAF, 19,0xE1, 19,0xE2, 13,0x37, 12,0x2E,
    18,0xB0, 18,0xB1, 19,0xE3, 19,0xE4, 18,0xB2, 18,0xB3, 19,0xE5, 19,0xE6, 19,0xE7, 19,0xE8, 18,0xB4, 17,0x9A,
    18,0xB5, 18,0xB6, 18,0xB7, 19,0xE9, 19,0xEA, 18,0xB8, 19,0xEB, 19,0xEC, 19,0xED, 19,0xEE, 18,0xB9, 19,0xEF,
    19,0xF0, 18,0xBB, 18,0xBC, 19,0xF1, 19,0xF2, 18,0xBD, 18,0xBE, 19,0xF3, 19,0xF4, 18,0xBF, 18,0xC1, 19,0xF5,
    19,0xF6, 18,0xC4, 18,0xC5, 17,0x95, 18,0xC8, 18,0xC9, 19,0xF7, 19,0xF8, 18,0xCB, 18,0xCC, 19,0xF9, 19,0xFA,
    18,0xCD, 18,0xCE, 17,0x96, 18,0xCF, 18,0xD0, 19,0xFB, 19,0xFC, 18,0xD1, 18,0xD2, 18,0xD3, 17,0x9C, 17,0x9D,
    18,0xD4, 18,0xD5, 17,0xA0, 17,0xA1, 17,0xA2, 17,0xA3, 17,0xA5, 19,0xFD, 19,0xFE, 18,0xD9, 17,0xA7, 16,0x66,
    15,0x54, 15,0x57, 16,0x6B, 16,0x68, 14,0x4C, 14,0x4E, 12,0x28, 11,0x23, 8,0x0E, 7,0x0D, 10,0x1F, 13,0x47,
    15,0x64, 15,0x58, 15,0x59, 15,0x5A, 12,0x29, 13,0x3E, 15,0x5F, 17,0x8E, 18,0xBA, 18,0xA9, 16,0x70, 14,0x4A,
    12,0x2A, 9,0x14, 11,0x22, 12,0x2F, 16,0x7E, 16,0x67, 16,0x69, 16,0x65, 15,0x51, 16,0x78, 16,0x6A, 13,0x46,
    11,0x25, 16,0x72, 16,0x6E, 15,0x5B, 15,0x61, 15,0x52, 13,0x40, 13,0x43, 13,0x44, 13,0x3F, 15,0x5C, 17,0x93,
    17,0x80, 17,0x8D, 17,0x8B, 17,0x86, 17,0x89, 17,0x97, 17,0x8F, 17,0x90, 17,0x91, 16,0x6D, 12,0x2B, 12,0x2D,
    12,0x35, 10,0x1E, 3,0x02
};
static struct { short next[2]; aa_u8 value; } tree[509];

static void plant(void)
{
    aa_u32 code = 0;
    int i, k, used = 1, at;
    if (tree[0].next[0]) return;
    for (i = 0; i < 255; i++) {
        int len = rake_len[2 * i];
        for (at = 0, k = 31; k > 31 - len; k--) {
            short *n = &tree[at].next[code >> k & 1];
            if (!*n) *n = (short)used++;
            at = *n;
        }
        tree[at].value = rake_len[2 * i + 1];
        code += 1u << (32 - len);
    }
}

static int rake(const aa_u8 *s, long n, aa_u8 *d, long len)
{
    struct in by, bi;
    struct bits b;
    long o = len, mid;
    int skip;
    if (n < 4) return 0;
    skip = (int)get16(s); mid = (long)get16(s + 2);
    if (skip > 32 || mid < 4 || mid >= n) return 0;
    plant();
    by.p = bi.p = s; by.bad = bi.bad = 0;
    by.lo = 4; by.hi = mid;
    bi.lo = mid + (mid & 1); bi.hi = n;
    /* the first word is not full: its lowest bits do not count */
    for (b.v = 0, b.n = 0; b.n < 32; b.n += 8) b.v = b.v << 8 | front(&bi);
    b.v = skip < 32 ? b.v >> skip : 0; b.n = 32 - skip;
    while (o && !by.bad && !bi.bad) {
        long count, dist;
        int at = 0;
        if (!high(&bi, &b, 32, 1)) { d[--o] = (aa_u8)back(&by); continue; }
        do at = tree[at].next[high(&bi, &b, 32, 1)]; while (tree[at].next[0]);
        count = tree[at].value + 2L;
        if (!high(&bi, &b, 32, 1)) dist = (long)back(&by) + 1;
        else if (!high(&bi, &b, 32, 1)) { dist = (long)high(&bi, &b, 32, 3) << 8; dist += (long)back(&by) + 0x101; }
        else { dist = (long)high(&bi, &b, 32, 6) << 8; dist += (long)back(&by) + 0x901; }
        if (count > o || o + dist > len) return 0;
        while (count--) { o--; d[o] = d[o + dist]; }
    }
    return !o && !by.bad && !bi.bad;
}

/* ---- NUKE: bytes from the end, words from the start for four kinds of bits ------------ */
static int nuke(const aa_u8 *s, long n, aa_u8 *d, long len)
{
    static const aa_u8 width[16] = { 4, 6, 8, 9, 4, 7, 9, 11, 13, 14, 5, 7, 9, 11, 13, 14 };
    static const aa_u16 base[16] = { 0, 16, 80, 336, 0, 16, 144, 656, 2704, 10896, 0, 32, 160, 672, 2720, 10912 };
    struct in in;
    struct bits one = { 0, 0 }, two = { 0, 0 }, four = { 0, 0 }, any = { 0, 0 };
    long o = 0, count, dist;
    aa_u32 t;
    int k, i;
    in.p = s; in.lo = 0; in.hi = n; in.bad = 0;
#define FOUR(x) do { if (!four.n) { four.v = 0; for (i = 0; i < 4; i++) four.v = four.v << 8 | front(&in); four.n = 32; } \
                     x = four.v & 15; four.v >>= 4; four.n -= 4; } while (0)
    while (!in.bad) {
        if (!high(&in, &one, 16, 1)) {
            count = 1;
            if (!high(&in, &one, 16, 1)) {
                count = 0;
                do { t = high(&in, &two, 16, 2); count += t ? 5 - (long)t : 3; } while (!t && !in.bad && count <= len);
            }
            if (in.bad || count > len - o) return 0;
            while (count--) d[o++] = (aa_u8)back(&in);
        }
        if (in.bad) return 0;
        if (o == len) return 1;
        FOUR(k);
        dist = base[k] + (long)high(&in, &any, 16, width[k]);
        if (k < 4) count = 2;
        else if (k < 10) count = 3;
        else {
            t = high(&in, &two, 16, 2);
            if (t) count = 7 - (long)t;
            else {
                count = 6;
                do { FOUR(t); count += t ? 16 - (long)t : 15; } while (!t && !in.bad && count <= len);
            }
        }
        if (in.bad || !dist || dist > o || count > len - o) return 0;
        while (count--) { d[o] = d[o - dist]; o++; }
    }
    return 0;
#undef FOUR
}

/* ---- XPK: header of 36 bytes, then chunks with their own headers ------------------------- */
static long xpk_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work)
{
    int (*f)(const aa_u8 *, long, aa_u8 *, long);
    long at, o = 0, h;
    int i, wide;
    aa_u8 sum = 0;
    (void)work;
    if (n < 36 || memcmp(s, "XPKF", 4)) return -1;
    for (i = 0; i < 36; i++) sum ^= s[i];
    if (sum || get32(s + 4) > (aa_u32)n - 8 || get32(s + 12) != (aa_u32)cap) return -1;
    n = (long)get32(s + 4) + 8;
    f = !memcmp(s + 8, "RAKE", 4) ? rake : !memcmp(s + 8, "NUKE", 4) ? nuke : 0;
    if (!f || s[32] & 2) return AA_UNPACK_OTHER;        /* another module, or with a password */
    wide = s[32] & 1; h = wide ? 12 : 8;
    at = 36;
    if (s[32] & 4) { if (n < 38) return -1; at = 38 + (long)get16(s + 36); }
    for (;;) {
        aa_u32 pk, raw;
        if (at > n - h) return -1;
        for (sum = 0, i = 0; i < h; i++) sum ^= s[at + i];
        if (sum) return -1;
        i = s[at];
        pk = wide ? get32(s + at + 4) : get16(s + at + 4);
        raw = wide ? get32(s + at + 8) : get16(s + at + 6);
        if (i == 15) return o == cap ? o : -1;
        at += h;
        if (pk > (aa_u32)(n - at) || raw > (aa_u32)(cap - o)) return -1;
        if (i == 0) { if (pk != raw) return -1; memcpy(d + o, s + at, raw); }
        else if (i != 1 || !f(s + at, (long)pk, d + o, (long)raw)) return -1;
        o += (long)raw;
        at += (long)((pk + 3) & ~3u);
    }
}

/* ---- PowerPacker: everything backwards, bits in reverse order ------------------------------ */
static aa_u32 low(struct in *i, struct bits *b, int count)
{
    aa_u32 r = 0;
    int k;
    while (count--) {
        if (!b->n) { b->v = 0; for (k = 0; k < 32; k += 8) b->v |= back(i) << k; b->n = 32; }
        r = r << 1 | (b->v & 1);
        b->v >>= 1; b->n--;
    }
    return r;
}
static long pp_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work)
{
    struct in in;
    struct bits b = { 0, 0 };
    long o = cap, count, dist;
    aa_u32 t;
    int k;
    (void)work;
    if (n < 16 || memcmp(s, "PP20", 4) || get32(s + n - 4) >> 8 != (aa_u32)cap || s[n - 1] > 32) return -1;
    for (k = 4; k < 8; k++) if (s[k] < 8 || s[k] > 15) return -1;
    in.p = s; in.lo = 8; in.hi = n - 4; in.bad = 0;
    low(&in, &b, s[n - 1]);
    while (!in.bad) {
        if (!low(&in, &b, 1)) {
            count = 1;
            do { t = low(&in, &b, 2); count += (long)t; } while (t == 3 && !in.bad && count <= cap);
            if (count > o) return -1;
            while (count--) d[--o] = (aa_u8)low(&in, &b, 8);
        }
        if (in.bad) break;
        if (!o) return cap;
        k = (int)low(&in, &b, 2);
        count = k + 2;
        if (k < 3) dist = (long)low(&in, &b, s[4 + k]) + 1;
        else {
            dist = (long)low(&in, &b, low(&in, &b, 1) ? s[7] : 7) + 1;
            do { t = low(&in, &b, 3); count += (long)t; } while (t == 7 && !in.bad && count <= cap);
        }
        if (in.bad || count > o || o + dist > cap) return -1;
        while (count--) { o--; d[o] = d[o + dist]; }
    }
    return -1;
}

/* ---- registration ------------------------------------------------------------------------------ */
static long no_work(long bs) { (void)bs; return 0; }
static long no_pack_work(long bs, int level) { (void)bs; (void)level; return 0; }
static long no_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *work, int level, const char *param)
{ (void)s; (void)n; (void)d; (void)cap; (void)work; (void)level; (void)param; return 0; }
static const char *const pp_levels[] = { "fast", "mediocre", "good", "very good", "best", 0 };
static const struct aa_codec xpk = { AF_XPK, 1, "xpk", 0, 0, no_pack_work, no_work, no_pack, xpk_unpack, 0 };
static const struct aa_codec pp = { AF_POWERPACKER, 1, "powerpacker", pp_levels, 0, no_pack_work, no_work, no_pack, pp_unpack, 0 };

void unxpk_load(int id)
{
    if (id == AF_XPK) aa_codec_register(&xpk);
    if (id == AF_POWERPACKER) aa_codec_register(&pp);
}
