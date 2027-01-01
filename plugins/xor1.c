/* SPDX-License-Identifier: MIT
 * Copyright (C) 2027 Ronny Krueger
 *
 * xor1.c -- example of a plugin that needs a password and hides the list of files.
 *
 *     THIS IS NO ENCRYPTION. IT PROTECTS NOTHING.
 *
 * The data is only mixed with numbers from a simple generator; anybody can undo that
 * without the password. The example shows how a real cipher is connected: the flags, the
 * password, a random number per backup, a check of the password, and the checksum.
 *
 * Data: salt (4 bytes), then mixed: how it is packed (1 byte: 0 not, 2 Arca), 3 bytes 0,
 * CRC32 of the raw data (4 bytes), the data.
 */
#include "amiarca_plugin.h"

#define HEAD 12

struct state {
    const struct aap_host *host;
    aap_u32 key;
    aap_u8  salt[4];
    aap_s32 level;
};

/* On an Amiga, a plugin has no C library unless it links one */
static aap_u32 step(aap_u32 x)
{
    x ^= (x << 13) & 0xFFFFFFFFUL; x ^= x >> 17; x ^= (x << 5) & 0xFFFFFFFFUL;
    return x;
}

static void mix(const struct state *t, const aap_u8 *salt, const struct aap_block *b, const aap_u8 *s, aap_u8 *d, aap_s32 n)
{
    /* the same for no two blocks: otherwise equal blocks would look equal */
    aap_u32 x = t->key ^ ((aap_u32)salt[0] << 24 | (aap_u32)salt[1] << 16 | (aap_u32)salt[2] << 8 | salt[3]);
    x = step(x ? x : 1) ^ b->number;
    /* ... and a block from another archive is noticed. A real cipher puts number, type and
     * archive into the data that is authenticated */
    x = step(x ? x : 1) ^ b->archive ^ b->type << 28;
    if (!x) x = 1;
    while (n--) { x = step(x); *d++ = (aap_u8)(*s++ ^ (x >> 11)); }
}

static void *xor_open(const struct aap_host *host, const struct aap_open *o, aap_s32 *err)
{
    struct state *t = host->alloc(sizeof *t);
    aap_s32 i;
    if (!t) { *err = AAP_E_MEMORY; return 0; }
    t->host = host;
    t->level = o->level;
    t->key = 0x12345678UL;
    for (i = 0; i < o->secretlen; i++) t->key = step(t->key ^ o->secret[i]) + 1;
    host->random(t->salt, 4);
    return t;
}

static void xor_close(void *state)
{
    struct state *t = state;
    t->key = 0;                 /* a real cipher leaves no key behind in memory */
    t->host->free(t, sizeof *t);
}

static aap_s32 xor_pack(void *state, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    struct state *t = state;
    aap_s32 k = 0, i;
    if (cap < n + HEAD) return 0;       /* cannot happen: expand has room for the head */
    /* mixed data cannot be packed any more, so pack first, with what AmiArca offers */
    if (t->level) k = t->host->pack(2, 0, s, n, d + HEAD, n - 1);
    for (i = 0; i < 4; i++) d[i] = t->salt[i];
    d[4] = (aap_u8)(k ? 2 : 0); d[5] = d[6] = d[7] = 0;
    /* the checksum of the raw data would tell something about them: hide it, too */
    for (i = 0; i < 4; i++) d[8 + i] = (aap_u8)(b->crc >> (24 - 8 * i));
    b->crc = 0;
    if (!k) for (k = 0; k < n; k++) d[HEAD + k] = s[k];
    mix(t, t->salt, b, d + 4, d + 4, k + HEAD - 4);
    return k + HEAD;
}

static aap_s32 xor_unpack(void *state, struct aap_block *b, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    struct state *t = state;
    aap_u8 *tmp;
    aap_s32 k = n - HEAD;
    if (k < 1) return AAP_E_DATA;
    if (!(tmp = t->host->alloc((aap_u32)n))) return AAP_E_MEMORY;
    mix(t, s, b, s + 4, tmp, n - 4);
    /* AmiArca has checked that the data is undamaged. So it is the password. */
    if (tmp[1] || tmp[2] || tmp[3] || (tmp[0] && tmp[0] != 2)) k = AAP_E_SECRET;
    else {
        b->crc = (aap_u32)tmp[4] << 24 | (aap_u32)tmp[5] << 16 | (aap_u32)tmp[6] << 8 | tmp[7];
        if (tmp[0]) k = t->host->unpack(2, tmp + HEAD - 4, k, d, cap);
        else if (k > cap) k = AAP_E_DATA;
        else { aap_s32 i; for (i = 0; i < k; i++) d[i] = tmp[HEAD - 4 + i]; }
    }
    t->host->free(tmp, (aap_u32)n);
    return k;
}

static const char *const levels[] = { "plain", "packed", 0 };

const struct aap_plugin aap_plugin = {
    AAP_MAGIC, AAP_API, sizeof(struct aap_plugin),
    { 'X', 'O', 'R', '1' },
    AAP_ALWAYS | AAP_CATALOG | AAP_SECRET, HEAD,
    AAP_CPU_68000, 1,
    "INSECURE demo with password", "Example from AmiArca, MIT licence. Protects nothing!",
    levels, 1,
    xor_open, xor_pack, xor_unpack, xor_close
};
AAP_ENTRY
