/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 * Additional permission for plugins of any licence: LICENSE-PLUGINS
 *
 * plugin.c -- plugins as method 5 of the core. The stored data of a block begins with the
 * ID and the version of the plugin, so every block says what it needs. The plugin is loaded
 * with the first block that needs it.
 */
#include "core.h"
#include "plugin.h"

#define HEAD 8                          /* ID, version, reserved */
#define SECRETMAX 255
/* a path of the PC may be in it */
#ifdef AMIGA
#define PROBLEMMAX 160
#else
#define PROBLEMMAX (AA_FULLPATH + 160)
#endif

static struct aa_env *env;
static const struct plugin_os *os;
static struct {
    char id[5];                         /* "" = nothing loaded */
    void *handle, *state;
    const struct aap_plugin *p;
    int packing;                        /* state is for pack() */
    aap_u32 version;                    /* ... for data of this version */
} cur;
static char refused[5];                 /* this one cannot be used in this job */
static char secret[SECRETMAX + 1];
static int secretlen, proven;           /* proven: a block was unpacked with this password */
static aap_u32 blocksize;
static int level;
static aa_u32 *crcp;
static struct aap_block blk;
static void *work;
static long worksize;
static char problem[PROBLEMMAX];
static const char *nosecret;            /* why there is no password */
static aa_u32 failures;
static char failure[80];                /* problem may say something else by now */

const char *plugin_problem(void) { return problem; }
int plugin_asks(void) { return cur.p && cur.p->flags & AAP_SECRET; }
aa_u32 plugin_failures(void) { return failures; }
const char *plugin_failure(void) { return failure; }

static void fail(const char *id, const char *why)
{
    strcpy(problem, "plugin ");
    strcat(problem, id);
    strcat(problem, ": ");
    strncat(problem, why, sizeof problem - strlen(problem) - 1);
}

static const char *reason(aap_s32 e)
{
    return e == AAP_E_MEMORY ? "not enough memory" : e == AAP_E_SECRET ? "wrong password" :
           e == AAP_E_VERSION ? "this data needs a newer version of the plugin" : "the plugin reports an error";
}

/* ---- what plugins may call -------------------------------------------------------- */
static void *h_alloc(aap_u32 n) { return n && n < 0x40000000u ? env->alloc(env->ctx, (long)n) : 0; }
static void h_free(void *p, aap_u32 n) { if (p) env->free(env->ctx, p, (long)n); }
static aap_s32 h_random(void *b, aap_u32 n) { return os->random(b, n); }

static int room(long n)
{
    if (n <= worksize) return 1;
    if (work) env->free(env->ctx, work, worksize);
    worksize = 0;
    if ((work = env->alloc(env->ctx, n)) != 0) worksize = n;
    return work != 0;
}
static const struct aa_codec *builtin(aap_s32 m) { return m == AF_LZ4 || m == AF_ARCA ? aa_codec_find((int)m) : 0; }

static aap_s32 h_pack(aap_s32 m, aap_s32 lv, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    const struct aa_codec *c = builtin(m);
    aap_s32 k = 0;
    if (!c || n < 1 || n > 65536 || cap < 1) return 0;
    while (k < lv && c->levels[k + 1]) k++;             /* not higher than there is */
    if (!room(c->pack_work(65536L, (int)k))) return 0;
    return (aap_s32)c->pack(s, (long)n, d, (long)cap, work, (int)k, 0);
}
static aap_s32 h_unpack(aap_s32 m, const aap_u8 *s, aap_s32 n, aap_u8 *d, aap_s32 cap)
{
    const struct aa_codec *c = builtin(m);
    long k;
    if (!c || n < 1 || cap < 1 || cap > 65536) return AAP_E_DATA;
    if (!room(c->unpack_work(65536L))) return AAP_E_MEMORY;
    k = c->unpack(s, (long)n, d, (long)cap, work);
    return k < 0 ? AAP_E_DATA : (aap_s32)k;
}
static const struct aap_host host = { AAP_API, sizeof(struct aap_host), h_alloc, h_free, h_random, h_pack, h_unpack };

/* ---- loading ------------------------------------------------------------------------ */
int plugin_id(char *out, const char *s)
{
    int i;
    for (i = 0; i < 4; i++) {
        char c = s[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        /* becomes a file name: nothing else may get through */
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
        out[i] = c;
    }
    out[4] = 0;
    return !s[4];
}

int plugin_levels(const struct aap_plugin *p)
{
    int n = 0;
    while (p->levels && n < 100 && p->levels[n]) n++;
    return n;
}

static void shut(void)
{
    if (cur.state) cur.p->close(cur.state);
    cur.state = 0;
}
static void unload(void)
{
    shut();
    if (cur.handle) os->unload(cur.handle);
    memset(&cur, 0, sizeof cur);
}

static const char *check(const struct aap_plugin *p, const char *id)
{
    if (!p || p->magic != AAP_MAGIC) return "this file is not a plugin for AmiArca";
    if (p->api != AAP_API || p->size < PLUGIN_SIZE1 || p->flags & ~(aap_u32)(AAP_ALWAYS | AAP_CATALOG | AAP_SECRET))
        return "made for another version of AmiArca";
    /* blocks that do not get smaller would be readable without the password */
    if (p->flags & AAP_SECRET && !(p->flags & AAP_ALWAYS)) return "asks for a password, but would not hide everything";
    if (os->cpu && p->cpu > (aap_u32)os->cpu()) return "needs a better processor";
    if (memcmp(p->id, id, 4)) return "the file has the name of another plugin";
    if (p->expand > AAP_EXPANDMAX || p->version > 65535 || !p->name || !p->info || !p->open || !p->pack || !p->unpack || !p->close ||
        p->deflevel < 0 || (p->deflevel && p->deflevel >= plugin_levels(p))) return "its description is not valid";
    return 0;
}

int plugin_password(char *out, const char *in, long n, const char **why)
{
    const unsigned char *s = (const unsigned char *)in;
    long i, k;
    int utf8 = 1, wide = 0, o = 0;
    if (n > 2 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) { s += 3; n -= 3; }
    /* also of the kind that has no mark: a password has no zeros */
    if (n > 1 && ((s[0] == 0xFF && s[1] == 0xFE) || (s[0] == 0xFE && s[1] == 0xFF))) wide = 1;
    for (i = 0; i < n && s[i] != 13 && s[i] != 10; i++) if (!s[i]) wide = 1;
    if (wide) { *why = "the password file is in UTF-16; please save it as UTF-8"; return 0; }
    n = i;
    for (i = 0; i < n && utf8; i += k) {
        k = s[i] < 0x80 ? 1 : s[i] >= 0xC2 && s[i] < 0xE0 ? 2 : s[i] >= 0xE0 && s[i] < 0xF0 ? 3 : s[i] >= 0xF0 && s[i] < 0xF5 ? 4 : 0;
        if (!k || i + k > n) { utf8 = 0; break; }
        if (k > 2 || s[i] > 0xC3) wide = 1;
        { long m; for (m = 1; m < k; m++) if ((s[i + m] & 0xC0) != 0x80) utf8 = 0; }
    }
    if (utf8 && wide) { *why = "the password has characters that do not exist on an Amiga (ISO-8859-1)"; return 0; }
    for (i = 0; i < n; i++) {
        unsigned c = s[i];
        if (o == SECRETMAX) { memset(out, 0, SECRETMAX); *why = "the password is too long, at most 255 characters"; return 0; }
        if (utf8 && c >= 0xC2) c = (c << 6 | (s[++i] & 63)) & 255;
        out[o++] = (char)c;
    }
    if (!o) *why = "the password is empty";
    return o;
}

static int load(const char *id)
{
    const char *why = "cannot be loaded";
    if (!strcmp(cur.id, id)) return 1;
    unload();
    if (!(cur.handle = os->load(id, &cur.p, &why)) || (why = check(cur.p, id)) != 0) {
        fail(id, why);
        unload();
        return 0;
    }
    strcpy(cur.id, id);
    return 1;
}
const struct aap_plugin *plugin_look(const char *id) { return load(id) ? cur.p : 0; }

static int ask(int fresh, int again)
{
    int n;
    memset(secret, 0, sizeof secret);
    nosecret = 0;
    n = os->secret(cur.id, fresh, again, secret, &nosecret);
    if (!nosecret) nosecret = "no password";
    secretlen = n > 0 && n <= SECRETMAX ? n : 0;
    return secretlen;
}

/* state for the wanted direction; AAP_E_... */
static aap_s32 start(int packing, aap_u32 version)
{
    struct aap_open o;
    aap_s32 e = AAP_E_DATA;
    if (cur.state && cur.packing == packing && cur.version == version) return 0;
    shut();
    memset(&o, 0, sizeof o);
    o.size = sizeof o; o.blocksize = blocksize; o.packing = packing; o.version = version;
    o.level = packing ? level : 0;
    if (cur.p->flags & AAP_SECRET) { o.secret = (const aap_u8 *)secret; o.secretlen = secretlen; }
    cur.state = cur.p->open(&host, &o, &e);
    cur.packing = packing; cur.version = version;
    return cur.state ? 0 : e < 0 ? e : AAP_E_DATA;
}

/* ---- method 5 ------------------------------------------------------------------------- */
static void p_block(aa_u32 num, int type, aa_u32 archive, aa_u32 *crc)
{
    memset(&blk, 0, sizeof blk);
    blk.number = num; blk.type = (aap_u32)type; blk.archive = archive; blk.crc = *crc;
    crcp = crc;
}

static long p_pack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *w, int lv, const char *param)
{
    aap_s32 k;
    (void)w; (void)lv; (void)param;
    if (!cur.p || cap <= HEAD) return 0;
    if ((k = start(1, cur.p->version)) == 0)
        k = cur.p->pack(cur.state, &blk, s, (aap_s32)n, d + HEAD, (aap_s32)(cap - HEAD));
    if (k <= 0 || k > cap - HEAD) {
        fail(cur.id, k < 0 ? reason(k) : "a block does not fit");
        if (k && !failures++) { failure[0] = 0; strncat(failure, problem, sizeof failure - 1); }        /* 0 is no error */
        return 0;
    }
    memcpy(d, cur.id, 4);
    put16(d + 4, (aa_u32)cur.p->version); put16(d + 6, 0);
    *crcp = (aa_u32)blk.crc;
    return (long)k + HEAD;
}

/* not usable in this job: all its blocks are reported, but nobody is asked again */
static long refuse(const char *id, const char *why)
{
    if (why) fail(id, why);
    strcpy(refused, id);
    return AA_UNPACK_OTHER;
}

static long p_unpack(const aa_u8 *s, long n, aa_u8 *d, long cap, void *w)
{
    char raw[5], id[5];
    aap_u32 version;
    aap_s32 k;
    int tries, opened;
    struct aap_block b = blk;
    (void)w;
    if (n <= HEAD) return -1;
    memcpy(raw, s, 4); raw[4] = 0;
    if (!plugin_id(id, raw) || memcmp(id, raw, 4) || get16(s + 6)) return -1;
    if (!strcmp(id, refused)) return AA_UNPACK_OTHER;
    version = get16(s + 4);
    if (!load(id)) return refuse(id, 0);
    if (version > cur.p->version) return refuse(id, reason(AAP_E_VERSION));
    for (tries = 0;; tries++) {
        if (cur.p->flags & AAP_SECRET && (!secretlen || tries)) {
            if (tries == 3) return refuse(id, reason(AAP_E_SECRET));
            shut();
            if (!ask(0, tries)) return refuse(id, tries ? reason(AAP_E_SECRET) : nosecret);
        }
        blk = b;
        k = start(0, version);
        opened = !k;
        if (opened) k = cur.p->unpack(cur.state, &blk, s + HEAD, (aap_s32)(n - HEAD), d, (aap_s32)cap);
        if (k != AAP_E_SECRET || !(cur.p->flags & AAP_SECRET) || proven) break;
    }
    /* there may be enough for the next block */
    if (k == AAP_E_MEMORY && opened) { fail(id, reason(k)); return AA_UNPACK_OTHER; }
    if (k == AAP_E_MEMORY || k == AAP_E_VERSION) return refuse(id, reason(k));
    if (k < 0) return -1;
    proven = 1;
    *crcp = (aa_u32)blk.crc;
    return (long)k;
}

static long no_work(long bs, int lv) { (void)bs; (void)lv; return 0; }
static long note_size(long bs) { blocksize = (aap_u32)bs; return 0; }
static struct aa_codec_ext ext = { 0, 0, 0, p_block };
static const struct aa_codec codec = { AF_PLUGIN, 1, "plugin", 0, 0, no_work, note_size, p_pack, p_unpack, &ext };

void plugin_codec(int id) { if (id == AF_PLUGIN && os) aa_codec_register(&codec); }

int plugin_use(struct aa_backup_opt *o, const char *id, long lv)
{
    char name[5];
    int n;
    aap_s32 e;
    if (!plugin_id(name, id)) { strcpy(problem, "the name of a plugin has four letters or digits"); return 0; }
    if (!load(name)) return 0;
    n = plugin_levels(cur.p);
    if (lv < 0 || lv > n) { fail(name, n ? "there is no such level" : "has no levels"); return 0; }
    level = lv ? (int)lv - 1 : (int)cur.p->deflevel;
    if (cur.p->flags & AAP_SECRET && !ask(1, 0)) { fail(name, nosecret); return 0; }
    blocksize = (aap_u32)o->blocksize;
    /* complain before anything is written */
    if ((e = start(1, cur.p->version)) != 0) { fail(name, reason(e)); return 0; }
    ext.always = (cur.p->flags & AAP_ALWAYS) != 0;
    ext.catalog = (cur.p->flags & AAP_CATALOG) != 0;
    ext.expand = ext.always ? (long)cur.p->expand + HEAD : 0;
    plugin_codec(AF_PLUGIN);
    o->codec = AF_PLUGIN; o->level = level; o->codec_param = cur.id;
    return 1;
}

int plugin_find(struct aa_fs *fs, const char *dir, void (*show)(const char *id))
{
    struct { struct aa_info info; char name[260]; } *t = env->alloc(env->ctx, sizeof *t);
    void *h;
    char id[5];
    int n = 0;
    if (!t) return 0;
    if (!fs->dir_open(fs->ctx, dir, &h)) {
        while (fs->dir_next(fs->ctx, h, t->name, &t->info) > 0) {
            if ((t->info.kind != AF_KIND_FILE && t->info.kind != AF_KIND_LINK) || strlen(t->name) != 8 || !aa_path_equal(t->name + 4, PLUGIN_EXT, AF_ENC_AMIGA)) continue;
            t->name[4] = 0;
            if (plugin_id(id, t->name)) { show(id); n++; }
        }
        fs->dir_close(fs->ctx, h);
    }
    env->free(env->ctx, t, sizeof *t);
    return n;
}

void plugin_init(struct aa_env *e, const struct plugin_os *o) { env = e; os = o; }

void plugin_free(void)
{
    volatile char *p = secret;
    int i;
    if (!os) return;
    aa_codec_unregister(AF_PLUGIN);
    unload();
    if (work) env->free(env->ctx, work, worksize);
    work = 0; worksize = 0;
    for (i = 0; i <= SECRETMAX; i++) p[i] = 0;
    secretlen = proven = 0;
    ext.always = ext.catalog = 0; ext.expand = 0;
    refused[0] = problem[0] = 0;
    failures = 0; failure[0] = 0;
}
