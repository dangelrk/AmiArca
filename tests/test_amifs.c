/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * test_amifs.c -- the Amiga file system layer on real file systems. Formats a
 * RAM disk (ramdrive.device) as OFS, FFS and FFS with long names, then uses
 * RAM: and the boot drive.
 */
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/expansion.h>
#include <libraries/expansion.h>
#include <libraries/expansionbase.h>
#include <string.h>
#include "../src/amiga/amifs.h"

unsigned long __stack = 200000;    /* wipe() and compare() are recursive */
struct ExpansionBase *ExpansionBase;
extern struct ExecBase *SysBase;

static struct aa_fs fs;
static struct amifs *c;
static LONG checks, fails, notes[64], renames;
static char base[8], a[AA_FULLPATH], b[AA_FULLPATH], deep[AA_FULLPATH];
#define CHECK(x) do { checks++; if (!(x)) { fails++; Printf("FAILED %s line %ld: %s (IoErr %ld)\n", base, (LONG)__LINE__, #x, IoErr()); } } while (0)

static void *mem(void *v, long n) { (void)v; return AllocMem(n, MEMF_ANY); }
static void unmem(void *v, void *p, long n) { (void)v; if (p) FreeMem(p, n); }
static void note(void *v, int code, const char *p, aa_u32 n) { (void)v; (void)n; notes[code]++; if (p && code != AA_N_SKIPPED_LINK && c->forceread) Printf("  note %ld: ...%s\n", (LONG)code, strlen(p) > 60 ? p + strlen(p) - 60 : p); }
static void now(void *v, struct aa_date *d) { (void)v; d->days = 10000; d->mins = 1; d->ticks = 2; }
static aa_u64 rnd(void *v) { static aa_u64 n = 77; (void)v; return ++n; }
static struct aa_env env = { 0, mem, unmem, 0, note, 0, now, rnd };
static int fresh_extract(struct aa_fs *f, struct aa_env *v, struct aa_extract_opt *o, struct aa_result *r)
{
    int e;
    amifs_forget(f->ctx);
    e = aa_extract(f, v, o, r);
    amifs_forget(f->ctx);       /* the comparison wants to see the new files as ordinary ones */
    return e;
}
static LONG asked;
static int refuse(void *v, int what, const char *p, aa_u32 n, char *o, long cap)
{
    (void)v; (void)p; (void)n; (void)o; (void)cap;
    if (what == AA_ASK_OVERWRITE) asked++;
    return AA_NO;
}
static void renamed(const char *f, const char *t) { (void)f; (void)t; renames++; }
static void unrestored(const char *p) { Printf("unrestored %s\n", p); fails++; }

static char *at(char *o, const char *rel) { CHECK(!fs.join(c, o, AA_FULLPATH, base, rel, AF_ENC_AMIGA)); return o; }

static void put(const char *rel, const char *data, ULONG prot, const char *comment)
{
    void *h;
    struct aa_info in;
    at(a, rel);
    if (fs.open(c, a, 1, &h)) { CHECK(!"create"); return; }
    CHECK(fs.write(c, h, data, (long)strlen(data)) == (long)strlen(data));
    CHECK(!fs.close(c, h));
    memset(&in, 0, sizeof in);
    in.prot = prot; in.date.days = 5000 + prot % 1000; in.date.mins = 77; in.date.ticks = 150;
    strcpy(in.comment, comment); in.comment_len = (aa_u8)strlen(comment);
    CHECK(!fs.set_info(c, a, &in, AA_SET_COMMENT | AA_SET_DATE | AA_SET_PROT));
}
static void dir(const char *rel) { CHECK(!fs.mkdir(c, at(a, rel))); }

/* is there still a lock on the RAM disk? */
static void unlocked(int line)
{
    if (strcmp(base, "TST:")) return;
    amifs_leave(c);
    checks++;
    Delay(200);         /* FFS refuses while it still has something to write */
    if (!Inhibit("TST:", DOSTRUE)) { fails++; Printf("FAILED line %ld: volume still in use\n", (LONG)line); }
    Inhibit("TST:", DOSFALSE);
    Delay(25);
}
#define UNLOCKED unlocked(__LINE__)

/* delete a tree, whatever its protection is */
static void wipe(char *path)
{
    void *h;
    char name[260];
    struct aa_info in;
    long n = (long)strlen(path);
    int k;
    if (fails > 25 || fs.dir_open(c, path, &h)) return;
    while ((k = fs.dir_next(c, h, name, &in)) > 0) {
        path[n] = '/'; strcpy(path + n + 1, name);
        if (in.kind == AF_KIND_DIR) wipe(path);
        else {
            struct aa_info z;
            memset(&z, 0, sizeof z);
            if (in.kind != AF_KIND_LINK) { fs.set_info(c, path, &z, AA_SET_PROT); fs.info(c, path, &in); if (!SetProtection((STRPTR)name, 0)) Printf("SetProtection %s: IoErr %ld\n", name, IoErr()); }
            if (fs.remove(c, path)) { Printf("cannot delete %s, IoErr %ld\n", path, IoErr()); fails++; path[n] = 0; break; }
        }
        path[n] = 0;
        /* the list may have changed: start again */
        fs.dir_close(c, h);
        if (fs.dir_open(c, path, &h)) return;
    }
    fs.dir_close(c, h);
    {
        struct aa_info z;
        memset(&z, 0, sizeof z);
        fs.set_info(c, path, &z, AA_SET_PROT);
    }
    amifs_leave(c);
    CHECK(!fs.remove(c, path));
}

/* number of entries of x that exist in y with the same data; reports others */
static LONG compare(char *x, char *y)
{
    void *h, *f, *g;
    char name[260], p[64], q[64];
    struct aa_info i, j;
    long n = (long)strlen(x), m = (long)strlen(y), u, w;
    LONG same = 0;
    if (fs.dir_open(c, x, &h)) { CHECK(!"dir_open"); return 0; }
    while (fs.dir_next(c, h, name, &i) > 0) {
        x[n] = y[m] = '/'; strcpy(x + n + 1, name); strcpy(y + m + 1, name);
        if (fs.info(c, y, &j)) Printf("missing: %s kind %ld, IoErr %ld\n", y + (strlen(y) > 50 ? strlen(y) - 50 : 0), (LONG)i.kind, IoErr());
        else if (i.kind == AF_KIND_LINK) same += j.kind == AF_KIND_LINK;
        else if (i.kind != j.kind || i.size != j.size || i.prot != j.prot || i.date.days != j.date.days ||
            i.date.mins != j.date.mins || i.date.ticks != j.date.ticks || i.comment_len != j.comment_len ||
            strcmp(i.comment, j.comment) || i.uid != j.uid || i.gid != j.gid)
            Printf("different: %s kind %ld/%ld prot %08lx/%08lx days %ld/%ld mins %ld/%ld ticks %ld/%ld\n", y, i.kind, j.kind, i.prot, j.prot, i.date.days, j.date.days, i.date.mins, j.date.mins, i.date.ticks, j.date.ticks);
        else if (i.kind == AF_KIND_FILE) {
            u = w = -1;
            if (!fs.open(c, x, 0, &f)) { u = fs.read(c, f, p, sizeof p); fs.close(c, f); }
            if (!fs.open(c, y, 0, &g)) { w = fs.read(c, g, q, sizeof q); fs.close(c, g); }
            if (u >= 0 && u == w && !memcmp(p, q, (size_t)u)) same++; else Printf("contents: %s %ld %ld IoErr %ld\n", y, u, w, IoErr());
        } else same += 1 + (i.kind == AF_KIND_DIR ? compare(x, y) : 0);
        x[n] = y[m] = 0;
    }
    fs.dir_close(c, h);
    return same;
}

static void test(const char *vol, int names, int links)
{
    struct aa_backup_opt bo;
    struct aa_extract_opt xo;
    struct aa_result r;
    struct aa_info in;
    static const ULONG prot[] = { 0, 1, 2, 4, 5, 15, 0x10, 0x20, 0x40, 0x52, 0x80, 0xF7 };
    char n[260], s[AA_FULLPATH], t[AA_FULLPATH], src[16], arc[16], back[16];
    LONG count = 0, i, unreadable = 0, e, ffs = !strcmp(vol, "TST:"), hard = 0;
    void *h;
    BPTR l;
    strcpy(base, vol);
    Printf("%s names of %ld characters\n", base, (LONG)names);
    memset(notes, 0, sizeof notes);
    c->limit = 0; c->forceread = 1; renames = 0;
    strcpy(src, base); strcat(src, "Src"); strcpy(arc, base); strcat(arc, "Arc"); strcpy(back, base); strcat(back, "Back");
    for (i = 0; i < 3; i++) { strcpy(s, i == 0 ? src : i == 1 ? arc : back); wipe(s); }
    amifs_leave(c);
    dir("Src"); dir("Arc"); dir("Back"); dir("Src/empty"); count++;
    dir("Src/d"); count++;
    for (i = 0; i < (LONG)(sizeof prot / sizeof *prot); i++) {
        strcpy(n, "Src/d/file-00"); n[11] = (char)('0' + i / 10); n[12] = (char)('0' + i % 10);
        put(n, n, prot[i], i & 1 ? "a comment with \xe4\xf6\xfc" : ""); count++;
        if (prot[i] & 8) unreadable++;
    }
    if (ffs) { put("Src/allbits", "x", 0xFF00F05FUL, "all bits"); count++; unreadable++; }
    put("Src/d/nothing", "", 0, "1234567890123456789012345678901234567890123456789012345678901234567890123456789"); count++;
    memset(n, 'n', 200); memcpy(n, "Src/", 4); n[4 + names] = 0;
    put(n, "longest name", 0x40, ""); count++;
    /* a path of more than 1900 characters; not on the boot drive (limit of the host) */
    if (strcmp(vol, "DH0:")) {
        strcpy(deep, "Src");
        for (i = 0; strlen(deep) + (size_t)names < 1900 && i < 120; i++) {
            strcat(deep, "/"); memset(n, 'a' + (int)(i % 26), (size_t)names); n[names] = 0; strcat(deep, n);
            dir(deep); count++;
        }
        strcat(deep, "/bottom"); put(deep, "deep down", 0x42, "deep"); count++;
        for (i = 0; deep[i]; i++) if (deep[i] == '/' && deep[i + 1] != 'b') {
            int k;
            deep[i] = 0; at(a, deep);
            k = fs.info(c, a, &in);
            if (k) Printf("  length %ld: info %ld IoErr %ld\n", (LONG)strlen(a), (LONG)k, IoErr());
            else if (!(k = fs.dir_open(c, a, &h))) { k = fs.dir_next(c, h, n, &in); if (k < 0) Printf("  length %ld: next %ld IoErr %ld\n", (LONG)strlen(a), (LONG)k, IoErr()); fs.dir_close(c, h); }
            else Printf("  length %ld: open %ld IoErr %ld\n", (LONG)strlen(a), (LONG)k, IoErr());
            deep[i] = '/';
        }
        i = 0;
        Printf("  path of %ld characters\n", (LONG)strlen(deep));
    }
    UNLOCKED;
    /* protected folders */
    memset(&in, 0, sizeof in); in.kind = AF_KIND_DIR; in.prot = 5; in.date.days = 4000; in.date.mins = 3;
    CHECK(!fs.set_info(c, at(a, "Src/d"), &in, AA_SET_DATE | AA_SET_PROT));
    if (links) {
        CHECK(!fs.makelink(c, at(a, "Src/soft"), "d/file-00")); count++;
        CHECK(!fs.info(c, a, &in) && in.kind == AF_KIND_LINK);
        CHECK(fs.readlink(c, a, s, 300) == 9 && !strcmp(s, "d/file-00"));
        CHECK(!fs.makelink(c, at(a, "Src/away"), "/Arc")); count++;
        l = Lock((STRPTR)at(b, "Src/d"), SHARED_LOCK);
        if (l) { hard = MakeLink((STRPTR)at(a, "Src/hard"), (LONG)l, LINK_HARD) != 0; UnLock(l); }
        if (!hard) Printf("  no hard links here\n");
        UNLOCKED;
    }

    UNLOCKED;
    memset(&bo, 0, sizeof bo); memset(&xo, 0, sizeof xo);
    bo.src = src; bo.dst = arc; bo.segsize = 9000; bo.blocksize = 16384; bo.codec = AF_LZ4;
    e = aa_backup(&fs, &env, &bo, &r);
    if (e || r.warnings > 1) { int q; Printf("  backup: error %ld, warnings %ld, notes", e, r.warnings); for (q = 0; q < 40; q++) if (notes[q]) Printf(" %ld:%ld", (LONG)q, notes[q]); Printf("\n"); }
    CHECK(e == AA_OK && r.verified && r.warnings == (aa_u32)hard && notes[AA_N_SKIPPED_LINK] == hard);
    UNLOCKED;
    CHECK(!fs.info(c, at(a, "Src/d/file-05"), &in) && in.prot == 15);   /* put back after reading */
    xo.src = arc; xo.dst = back;
    e = fresh_extract(&fs, &env, &xo, &r);
    CHECK(e == AA_OK && AA_CLEAN(&r) && !notes[AA_N_META] && !notes[AA_N_CREATE]);
    /* PFS3 gives a folder a new date when the protection of a file in it changes (FORCEREAD) */
    memset(&in, 0, sizeof in); in.date.days = 4000; in.date.mins = 3;
    CHECK(!fs.set_info(c, at(a, "Src/d"), &in, AA_SET_DATE));
    strcpy(s, src); strcpy(t, back);
    /* a hard link to a folder is not restored */
    i = compare(s, t);
    if (i != count) Printf("  same %ld of %ld\n", i, count);
    CHECK(i == count);
    UNLOCKED;
    /* again over the protected files */
    xo.overwrite = AA_OVER_REPLACE;
    e = fresh_extract(&fs, &env, &xo, &r);
    CHECK(e == AA_OK && AA_CLEAN(&r) && r.files && !notes[AA_N_LEFTOVER]);
    CHECK(!fs.set_info(c, at(a, "Src/d"), &in, AA_SET_DATE));
    CHECK(compare(s, t) == i);
    UNLOCKED;
    /* files that are there already: asked for each of them, whatever was written before */
    {
        struct aa_extract_opt y = xo;
        y.overwrite = AA_OVER_ASK;
        asked = 0; env.ask = refuse;
        memset(notes, 0, sizeof notes);
        e = fresh_extract(&fs, &env, &y, &r);
        CHECK(e == AA_OK && !r.failed && !r.files && asked && r.skipped >= (aa_u32)asked && !notes[AA_N_CREATE]);
        strcpy(t, back); strcat(t, "/d"); wipe(t);      /* some are new, some are not */
        asked = 0;
        e = fresh_extract(&fs, &env, &y, &r);
        env.ask = 0;
        CHECK(e == AA_OK && !r.failed && r.files && asked && !notes[AA_N_CREATE]);
        CHECK(!fs.set_info(c, at(a, "Src/d"), &in, AA_SET_DATE));
        strcpy(t, back);
        CHECK(compare(s, t) == i);
    }
    /* the same name twice in one archive, as on a PC: the second one is not the old file */
    {
        static const char *const twin[] = { "Back/Twin", "Back/TWIN" };
        int q;
        amifs_forget(c);
        for (q = 0; q < 2; q++) {
            put("Back/twin.new", "x", 0, "");
            e = fs.info(c, at(a, twin[q]), &in);
            CHECK(q ? e == AA_OK && in.kind == AA_KIND_OTHER : e == AA_E_NOTFOUND);
            if (!q) CHECK(!fs.rename(c, at(b, "Back/twin.new"), at(a, twin[q])));
        }
        amifs_forget(c);
        CHECK(!fs.info(c, at(a, twin[1]), &in) && in.kind == AF_KIND_FILE);
        CHECK(!fs.remove(c, a) && !fs.remove(c, at(b, "Back/twin.new")));
        c->forgetful = 1;           /* out of memory: the restore stops, nothing is replaced */
        CHECK(aa_extract(&fs, &env, &xo, &r) == AA_E_MEMORY && !r.files);
        amifs_forget(c);
        memset(&in, 0, sizeof in); in.date.days = 4000; in.date.mins = 3;      /* PFS3, see above */
        CHECK(!fs.set_info(c, at(a, "Src/d"), &in, AA_SET_DATE));
        strcpy(t, back);
        CHECK(compare(s, t) == i);
    }
    UNLOCKED;
    /* a link in the way must not be followed */
    if (links) {
        struct aa_extract_opt y = xo;
        static const char *const sel[] = { "d/file-00" };
        strcpy(s, back); strcat(s, "/d"); wipe(s);
        CHECK(!fs.makelink(c, at(a, "Back/d"), "/Src/d"));
        y.select = sel; y.nselect = 1;
        e = fresh_extract(&fs, &env, &y, &r);
        CHECK(e == AA_OK && r.failed == 1 && !r.files);
    }

    UNLOCKED;
    /* names that are too long: error, nothing left behind, nothing cut off */
    if (names < 107) {
        CHECK(amifs_measure(c, base, 107) == names);
        memset(n, 'x', 200); memcpy(n, "Arc/", 4); n[4 + names + 1] = 0;
        CHECK(fs.mkdir(c, at(a, n)) != AA_OK);
        n[4 + names] = 0;
        CHECK(fs.info(c, at(a, n), &in) == AA_E_NOTFOUND);
        put("Arc/short", "1", 0, "");
        n[4 + names] = 'x';
        CHECK(fs.rename(c, at(b, "Arc/short"), at(a, n)) != AA_OK);
        CHECK(!fs.info(c, b, &in) && in.size == 1);
        CHECK(!fs.remove(c, b));
        c->limit = names;
        CHECK(!fs.mkdir(c, at(a, n)) && renames == 1);
        CHECK(!fs.info(c, at(a, n), &in) && in.kind == AF_KIND_DIR);
        c->limit = 0;
    } else CHECK(amifs_measure(c, base, 107) == 107);

    UNLOCKED;
    /* unreadable files are reported, not skipped quietly */
    strcpy(s, arc); wipe(s); dir("Arc");
    memset(notes, 0, sizeof notes);
    c->forceread = 0; bo.no_verify = 1;
    e = aa_backup(&fs, &env, &bo, &r);
    if (e || r.warnings > 1) { int q; Printf("  backup: error %ld, warnings %ld, notes", e, r.warnings); for (q = 0; q < 40; q++) if (notes[q]) Printf(" %ld:%ld", (LONG)q, notes[q]); Printf("\n"); }
    CHECK(e == AA_OK && (r.warnings == (aa_u32)(unreadable + hard) || !strcmp(vol, "DH0:")));
    Printf("  %ld of %ld read-protected files reported\n", notes[AA_N_UNREADABLE], unreadable);
    memset(&in, 0, sizeof in);          /* a hard link to it could not be deleted */
    fs.set_info(c, at(a, "Src/d"), &in, AA_SET_PROT);
    for (i = 0; i < 3; i++) { strcpy(s, i == 0 ? src : i == 1 ? arc : back); wipe(s); }
    amifs_leave(c);
}

static int mount(const char *file, ULONG type)
{
    static ULONG pkt[21];
    struct DeviceNode *dn;
    pkt[0] = (ULONG)"TST"; pkt[1] = (ULONG)"ramdrive.device"; pkt[2] = 5; pkt[3] = 0;
    pkt[4] = 16; pkt[5] = 128; pkt[6] = 0; pkt[7] = 2; pkt[8] = 1; pkt[9] = 11; pkt[10] = 2; pkt[11] = 0; pkt[12] = 0;
    pkt[13] = 0; pkt[14] = file ? 899 : 59; pkt[15] = 10; pkt[16] = 0; pkt[17] = 0x7FFFFFFF; pkt[18] = ~1UL; pkt[19] = 0;
    pkt[20] = type;
    if (type >> 8 == 0x534653) { pkt[1] = (ULONG)"uaehf.device"; pkt[2] = 1; pkt[15] = 100; }  /* SFS wants a real disk */
    if (type >> 8 == 0x4D5344) { pkt[9] = 9; pkt[10] = 1; pkt[14] = 79; }      /* FAT, 720 KB */
    if (!(dn = MakeDosNode(pkt))) return 0;
    dn->dn_StackSize = 4096; dn->dn_Priority = 5; dn->dn_GlobalVec = -1;
    if (file && !(dn->dn_SegList = LoadSeg((STRPTR)file))) return 0;
    return AddDosNode(-1, ADNF_STARTPROC, dn);
}

int main(int argc, char **argv)
{
    static const ULONG type[] = { 0x444F5300, 0x444F5301, 0x444F5303, 0x444F5305, 0x444F5307 };
    int i;
    ULONG ext = 0;
    if (argc > 2) for (i = 0; argv[2][i]; i++) ext = ext << 4 | (argv[2][i] & 15) + (argv[2][i] > '9' ? 9 : 0);
    ((struct Process *)FindTask(0))->pr_WindowPtr = (APTR)-1;
    ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 36);
    if (argc == 2) {    /* only mount TST: as FFS, for tests/test_amiga.py */
        if (!ExpansionBase || !mount(0, 0x444F5303)) return 20;
        Inhibit("TST:", DOSTRUE);
        i = Format("TST:", "Test", 0x444F5303);
        Inhibit("TST:", DOSFALSE);
        Delay(150);
        return i ? 0 : 20;
    }
    if (!(c = amifs_new(&fs))) return 20;
    c->renamed = renamed; c->unrestored = unrestored;
    if (!ExpansionBase || !mount(argc > 2 ? argv[1] : 0, argc > 2 ? ext : 0x444F5301)) Printf("FAILED: no RAM disk\n"), fails++;
    else if (argc > 2) {
        int n, k;
        char t[40];
        if (argc > 3) SystemTagList(argv[3], 0);        /* own format program */
        else if (!Inhibit("TST:", DOSTRUE) || !Format("TST:", "Test", ext)) { Printf("format failed, IoErr %ld\n", IoErr()); fails++; }
        Inhibit("TST:", DOSFALSE);
        Delay(250);
        { BPTR l = Lock("TST:", SHARED_LOCK); if (l) UnLock(l); else { Printf("no volume: IoErr %ld\n", IoErr()); fails++; } }
        n = amifs_measure(c, "TST:", 107); k = amifs_missing(c, "TST:");
        aa_fstype_text(t, fs.fstype(c, "TST:"));
        Printf("--- %s: %ld characters, not stored: %ld\n", t, (LONG)n, (LONG)k);
        if (n >= 30 && !k) test("TST:", n, 1);
        amifs_free(c);
        Printf("%ld checks, %ld failures\n", checks, fails);
        return fails ? 20 : 0;
    }
    else for (i = 0; i < (int)(sizeof type / sizeof *type); i++) {
        LONG ok;
        Delay(200);
        if (!Inhibit("TST:", DOSTRUE)) Printf("Inhibit: IoErr %ld\n", IoErr());
        ok = Format("TST:", "Test", type[i]);
        Inhibit("TST:", DOSFALSE);
        Delay(100);
        Printf("--- DOS\\%ld: ", type[i] & 255);
        if (!ok) { Printf("format failed, IoErr %ld\n", IoErr()); fails++; continue; }
        if (type[i] == 0x444F5307 && SysBase->LibNode.lib_Version < 46) { Printf("not known to this Kickstart\n"); continue; }
        Delay(50);
        CHECK(fs.fstype(c, "TST:") == type[i] && !amifs_missing(c, "TST:"));
        test("TST:", type[i] == 0x444F5307 ? 106 : 30, 1);
    }
    test("RAM:", amifs_measure(c, "RAM:", 107), 1);
    test("DH0:", 107, 0);
    amifs_free(c);
    Printf("%ld checks, %ld failures\n", checks, fails);
    if (ExpansionBase) CloseLibrary((struct Library *)ExpansionBase);
    return fails ? 20 : 0;
}
