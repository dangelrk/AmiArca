/* SPDX-License-Identifier: MIT
 * Copyright (C) 2027 Ronny Krueger
 *
 * rle1.c -- example of a plugin that packs: run length encoding. Simple and weak; the
 * built-in methods are better in every respect. See docs/plugins.md.
 *
 * Data: a byte c. 0 to 127: c + 1 bytes follow as they are. 128 to 255: the next byte
 * is repeated c - 125 times (3 to 130).
 */
#include "amiarca_plugin.h"

/* Nothing to remember from block to block, but open() must not return 0 */
static void *rle_open(const struct aap_host *host, const struct aap_open *o, aap_s32 *err)
{
    (void)o; (void)err;
    return (void *)host;
}
static void rle_close(void *state) { (void)state; }

static aap_s32 rle_pack(void *state, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    aap_s32 i = 0, o = 0, from = 0, k;
    (void)state; (void)b;
    while (i < n) {
        aap_s32 run = 1;
        while (run < 130 && i + run < n && s[i + run] == s[i]) run++;
        if (run < 3 && i + run < n) { i += run; continue; }
        if (run < 3) { i += run; run = 0; }             /* end of the block: only what is left */
        while (from < i) {
            k = i - from > 128 ? 128 : i - from;
            if (o + 1 + k > cap) return 0;              /* does not fit: stored by AmiArca */
            d[o++] = (aap_u8)(k - 1);
            while (k--) d[o++] = s[from++];
        }
        if (run) {
            if (o + 2 > cap) return 0;
            d[o++] = (aap_u8)(run + 125);
            d[o++] = s[i];
            i += run;
            from = i;
        }
    }
    return o;
}

static aap_s32 rle_unpack(void *state, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    aap_s32 i = 0, o = 0;
    (void)state; (void)b;
    /* never trust a length, even though AmiArca has checked the data for defects */
    while (i < n) {
        aap_s32 k = s[i++];
        if (k < 128) {
            k++;
            if (k > n - i || k > cap - o) return AAP_E_DATA;
            while (k--) d[o++] = s[i++];
        } else {
            k -= 125;
            if (i >= n || k > cap - o) return AAP_E_DATA;
            while (k--) d[o++] = s[i];
            i++;
        }
    }
    return o;
}

const struct aap_plugin aap_plugin = {
    AAP_MAGIC, AAP_API, sizeof(struct aap_plugin),
    { 'R', 'L', 'E', '1' },
    0, 0,                       /* flags, expand */
    AAP_CPU_68000, 1,           /* processor, version */
    "Run length", "Example from AmiArca, MIT licence",
    0, 0,                       /* levels */
    rle_open, rle_pack, rle_unpack, rle_close
};
AAP_ENTRY
