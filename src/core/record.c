/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * record.c -- reading records. No length is trusted.
 */
#include "core.h"

int rec_next(const aa_u8 *raw, aa_u32 rawlen, aa_u32 *off, struct rec *rc)
{
    const aa_u8 *p = raw + *off;
    aa_u32 left = rawlen - *off;
    if (*off > rawlen) return -1;       /* forged reference in the catalog */
    if (!left) return 0;
    if (left < AF_RECHEAD || p[0] != AF_RECMARK) return -1;
    rc->kind = p[1];
    rc->num = get32(p + 4);
    rc->len = get32(p + 8);
    rc->body = p + AF_RECHEAD;
    if (rc->len > left - AF_RECHEAD) return -1;
    if (rc->kind != AF_REC_DATA && rc->len > AF_RECMAX - AF_RECHEAD) return -1;
    if (rc->kind < 128 && rc->kind != AF_REC_INFO && rc->kind != AF_REC_ENTRY &&
        rc->kind != AF_REC_DATA && rc->kind != AF_REC_FILEEND && rc->kind != AF_REC_CATALOG)
        return -1;
    *off += AF_RECHEAD + rc->len;
    return 1;
}

static int getpath(struct entry *e, const aa_u8 *p, aa_u32 n)
{
    if (!aa_path_ok((const char *)p, (long)n)) return 0;
    memcpy(e->path, p, n);
    e->path[n] = 0;
    return 1;
}

int rec_entry(const struct rec *rc, struct entry *e)
{
    const aa_u8 *b = rc->body;
    aa_u32 pl, o, left = rc->len;
    memset(&e->info, 0, sizeof e->info);
    e->link[0] = 0; e->status = 0; e->path[0] = 0;
    if (left < AF_ENTRYFIX) return 0;
    e->info.kind = b[0];
    e->info.enc = b[1];
    pl = get16(b + 2);
    e->info.prot = get32(b + 4);
    e->info.date.days = get32(b + 8);
    e->info.date.mins = get32(b + 12);
    e->info.date.ticks = get32(b + 16);
    e->info.size = get64(b + 20);
    if (e->info.kind < AF_KIND_FILE || e->info.kind > AF_KIND_LINK || e->info.enc > AF_ENC_UTF8 ||
        pl > left - AF_ENTRYFIX || !getpath(e, b + AF_ENTRYFIX, pl)) return 0;
    for (o = AF_ENTRYFIX + pl; o < left; ) {
        aa_u32 id, n;
        if (left - o < 4) return 0;
        id = get16(b + o); n = get16(b + o + 2); o += 4;
        if (n > left - o) return 0;
        if (id == AF_TLV_LINK) {
            if (!n || n > AF_LINKMAX || memchr(b + o, 0, n)) return 0;
            memcpy(e->link, b + o, n); e->link[n] = 0;
        } else if (id == AF_TLV_COMMENT) {
            if (n > AF_COMMENTMAX || memchr(b + o, 0, n)) return 0;
            memcpy(e->info.comment, b + o, n); e->info.comment[n] = 0;
            e->info.comment_len = (aa_u8)n;
        } else if (id == AF_TLV_OWNER && n == 4) {
            e->info.has_owner = 1;
            e->info.uid = (aa_u16)get16(b + o); e->info.gid = (aa_u16)get16(b + o + 2);
        } else if (id == AF_TLV_MODE && n == 2) {
            e->info.has_mode = 1;
            e->info.mode = (aa_u16)(get16(b + o) & 0777);
        } else if (!(id & 0x8000)) return 0;
        o += n;
    }
    return e->info.kind != AF_KIND_LINK || e->link[0];
}

int rec_catalog(const struct rec *rc, struct entry *e)
{
    const aa_u8 *b = rc->body;
    memset(&e->info, 0, sizeof e->info);
    if (rc->kind != AF_REC_CATALOG || rc->len < AF_CATFIX) return 0;
    e->link[0] = 0;
    e->blkpos = get64(b);
    e->off = get32(b + 8);
    e->status = get32(b + 12);
    e->info.size = get64(b + 16);
    e->info.prot = get32(b + 24);
    e->info.date.days = get32(b + 28);
    e->info.date.mins = get32(b + 32);
    e->info.date.ticks = get32(b + 36);
    e->info.kind = b[40];
    e->info.enc = b[41];
    if (e->info.kind < AF_KIND_FILE || e->info.kind > AF_KIND_LINK || e->info.enc > AF_ENC_UTF8)
        return 0;
    return get16(b + 42) <= rc->len - AF_CATFIX && getpath(e, b + AF_CATFIX, get16(b + 42));
}
