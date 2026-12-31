/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * test_faults.c -- cases found in a review: nothing may be missing while the
 * result says success, and intact data must be found.
 */
#define main core_main
#include "test_core.c"
#undef main

static void load(int id) { if (id == AF_XPK) aa_codec_register(&xcodec); }
static int extract(void) { reset(); return aa_extract(&mfs, &menv, &xo, &res); }
static void archive(int files) { source(files, BIG); opts(); reset(); bo.no_verify = 1; CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK); }

int main(void)
{
    static const char *const big[] = { "big" }, *const one[] = { "d1/f1" }, *const typo[] = { "d1/f1", "d1/f1", "nosuch", "nosuch" };
    static const char alt[] = { 0, 1, 0, 1 };
    struct node *n;
    int i, e;
    scratch = malloc(100000);

    /* backup.new in the way: say so before the work */
    source(3, 3000); opts(); reset(); madd("A/backup.new", AF_KIND_FILE, "x", 1);
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_E_EXISTS && !segnode(0) && mfind("A/backup.new"));
    CHECK(!strcmp(res.exists, "backup.new"));

    /* the segments were moved away, backup.sum stayed behind: not in the way */
    source(3, 3000); opts(); reset(); CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && res.verified);
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_E_EXISTS && !strcmp(res.exists, "backup_0001.arca"));
    CHECK(segnode(0) && mfind("A/backup.sum"));
    segnode(0)->path[2] = 'X'; CHECK(!mfind("A/backup_0001.arca"));
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_E_EXISTS && mfind("A/backup.sum"));     /* renamed is not moved */
    for (n = nodes; n; n = n->next) if (!strncmp(n->path, "A/X", 3)) n->path[0] = 'B';
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && res.verified && !*res.exists);
    xo.nselect = 0; e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && AA_CLEAN(&res) && res.verified);
    /* somebody else's backup.sum is never touched */
    source(3, 3000); opts(); reset(); madd("A/backup.sum", AF_KIND_FILE, "not from this program", 21);
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_E_EXISTS && !strcmp(res.exists, "backup.sum") && mfind("A/backup.sum")->size == 21);
    /* an icon called backup.info is not in the way and stays; nothing ending in .info is made */
    source(3, 3000); opts(); reset(); madd("A/backup.info", AF_KIND_FILE, "an icon", 7);
    CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && res.verified && mfind("A/backup.info")->size == 7);
    for (i = 0, n = nodes; n; n = n->next) if (strlen(n->path) > 5 && !strcmp(n->path + strlen(n->path) - 5, ".info")) i++;
    CHECK(i == 1);
    /* archives made before the file was renamed still count as verified */
    source(3, 3000); opts(); reset(); CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK);
    strcpy(scratch, "A/backup.info"); n = mfind("A/backup.sum"); n->path = realloc(n->path, 20); strcpy(n->path, scratch);
    e = aa_extract(&mfs, &menv, &xo, &res); CHECK(e == AA_OK && AA_CLEAN(&res) && res.verified);

    /* segment cut off exactly between two catalog blocks */
    {
        struct reader *r = calloc(1, sizeof *r);
        struct aa_result v;
        char p[80];
        long cut = 0;
        int k = 0;
        source(1, 10); madd("S/big", AF_KIND_DIR, 0, 0);
        for (i = 0; i < 900; i++) { sprintf(p, "S/big/file_with_long_name_%04d", i); madd(p, AF_KIND_FILE, "hello", 5); }
        opts(); reset(); bo.codec = 0; bo.segsize = 1000000; bo.no_verify = 1; aa_backup(&mfs, &menv, &bo, &res);
        rd_open(r, &mfs, &menv, "A", 0, &v); rd_seek(r, 0);
        while (rd_block(r) == AA_OK) if (r->type == AF_BLK_CATALOG && ++k == 2) cut = (long)r->blkpos;
        rd_close(r); free(r);
        CHECK(cut > 0);
        emptydir("A"); bo.segsize = (aa_u32)(cut + 80 + 9000); aa_backup(&mfs, &menv, &bo, &res);
        CHECK(res.segments == 2);
        segnode(0)->size = 64 + cut;
        xo.select = big; xo.nselect = 1; e = extract(); CHECK(e == AA_OK && !AA_CLEAN(&res));
        reset(); shown = 0; e = aa_list(&mfs, &menv, "A", 0, show, 0, &res); CHECK(e == AA_OK && !AA_CLEAN(&res));
        xo.nselect = 0; emptydir("R"); e = extract(); CHECK(e == AA_OK && !AA_CLEAN(&res));
    }
    /* external method, header with the list of methods destroyed */
    aa_codec_loader(load);
    source(6, BIG); opts(); reset(); aa_codec_register(&xcodec); bo.codec = AF_XPK; bo.codec_param = "TEST"; bo.no_verify = 1;
    pattern(scratch, 60000, 0); madd("S/zeros", AF_KIND_FILE, scratch, 60000);
    aa_backup(&mfs, &menv, &bo, &res); i = (int)res.files; aa_codec_unregister(AF_XPK);
    memset(segnode(0)->data, 0xEE, 64); e = extract();
    CHECK(e == AA_OK && (int)res.files == i && !res.damaged && !res.lost);
    aa_codec_unregister(AF_XPK); aa_codec_loader(0);

    /* the last footer is damaged: links and selection still work */
    archive(6); i = (int)res.links; n = segnode(0); n->data[n->size - 16] ^= 1;
    e = extract(); CHECK(e == AA_OK && (int)res.links == i && !res.failed && res.defects);

    /* metadata cannot be set: visible in the result */
    archive(6); setfail = 1; e = extract(); setfail = 0; CHECK(e == AA_OK && res.meta && notes[AA_N_META]);

    /* changed during backup: said when restoring and verifying */
    source(6, BIG); opts(); mfind("S/d1/f4")->grow = 1; aa_backup(&mfs, &menv, &bo, &res);
    e = extract(); CHECK(e == AA_OK && res.warnings == 1 && notes[AA_N_INCOMPLETE_SRC] == 1 && mfind("R/d1/f4"));
    xo.dst = 0; e = extract(); CHECK(e == AA_OK && res.warnings == 1);

    /* replacing: whatever fails, the old file is there or its new name is told */
    source(3, 3000); opts(); aa_backup(&mfs, &menv, &bo, &res); extract();
    xo.select = one; xo.nselect = 1; xo.overwrite = AA_OVER_REPLACE;
    for (i = 0; i < 200; i++) {
        ops = 0; failfrom = i; failcode = AA_E_WRITE; extract(); failfrom = -1;
        CHECK(mfind("R/d1/f1") || notes[AA_N_OLDNAME]);
        if (!mfind("R/d1/f1")) break;
        if (ops <= i) break;
    }
    /* one of several paths does not exist */
    xo.select = typo; xo.nselect = 4; xo.select_alt = alt; xo.overwrite = AA_OVER_REPLACE; emptydir("R"); e = extract();
    CHECK(e == AA_OK && res.files == 1 && res.warnings == 1 && notes[AA_N_NOMATCH] == 1);

    /* forged entry number */
    source(3, 3000); opts(); bo.codec = 0; bo.no_verify = 1; aa_backup(&mfs, &menv, &bo, &res); n = segnode(0);
    {
        aa_u32 o = 0, rl = get32(n->data + 64 + 12);
        struct rec rc;
        aa_u8 *b = n->data + 64 + 32;
        rec_next(b, rl, &o, &rc); put32(b + o + 4, AF_NONE);
        put32(n->data + 64 + 24, aa_crc32(0, b, (long)rl)); put32(n->data + 64 + 28, aa_crc32(0, n->data + 64, 28));
        put32(n->data + n->size - 4, aa_crc32(0, n->data, n->size - 4));
    }
    e = extract(); CHECK(e < 0 || (e == AA_OK && !AA_CLEAN(&res)));

    /* a read error gives nothing at all: same result as with a part of the data */
    {
        aa_u32 got[2];
        for (whole = 0; whole < 2; whole++) {
            source(1, 10); madd("S/x", AF_KIND_DIR, 0, 0);
            for (i = 0; i < 40; i++) { char p[40]; sprintf(p, "S/x/f%d", i); pattern(scratch, 4000, 1); madd(p, AF_KIND_FILE, scratch, 4000); }
            opts(); bo.codec = 0; bo.no_verify = 1; bo.blocksize = 16384; aa_backup(&mfs, &menv, &bo, &res);
            n = segnode(0); n->data[64 + 16416 + 3] ^= 1; n->badfrom = 64 + 16416 * 2 + 8700; n->badto = n->badfrom + 512;
            e = extract(); CHECK(e == AA_OK); got[whole] = res.files;
        }
        whole = 0;
        CHECK(got[0] == got[1]);
    }
    /* counting beforehand agrees with the backup */
    source(6, BIG); opts(); { struct aa_result c; CHECK(aa_count(&mfs, &menv, &bo, &c) == AA_OK && !segnode(0));
        CHECK(aa_backup(&mfs, &menv, &bo, &res) == AA_OK && c.files == res.files && c.dirs == res.dirs && c.bytes == res.bytes); }
    printf("test_faults: %ld checks, %ld failures\n", (long)checks, (long)fails);
    return fails != 0;
}
