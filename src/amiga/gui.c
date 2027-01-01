/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * gui.c -- AmiArca, the program with the window: GadTools only, fits on 640 x 200 with 4 colours. One
 * task: the core calls stopped() for every block, which also serves the window.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <dos/datetime.h>
#include <graphics/gfxbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <string.h>
#include "job.h"
#include "plugload.h"
#include "version.h"

/* The vbcc startup code switches to a stack of this size before main() */
unsigned long __stack = 16384;

const char version_tag[] = "$VER: " AA_NAME " " AA_VERSION " (" AA_DATE ")";

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase, *AslBase;

/* The numbers are also used by tests/test_gui.py */
enum { G_FILES = 1, G_FILES_ASL, G_ARCHIVE, G_ARCHIVE_ASL, G_PACK, G_MODULE, G_LEVEL, G_SEGSIZE,
       G_EXCLUDE, G_EXISTING, G_CHECK, G_BACKUP, G_RESTORE, G_VERIFY, G_LIST, G_STOP, G_LOG, G_MODULE_LIST, G_COUNT };
enum { M_ABOUT = 1, M_SAVE, M_QUIT, M_DAMAGED, M_FORCEREAD, M_SHORT, M_CONFIG, M_LOG };

enum { P_LZ4, P_ARCA, P_STORE, P_PP, P_XPK, P_PLUGIN, P_COUNT };
static STRPTR packs[] = { (STRPTR)"LZ4", (STRPTR)"Arca", (STRPTR)"Store", (STRPTR)"PowerPacker", (STRPTR)"XPK", (STRPTR)"Plugin", 0 };
static STRPTR sizes[] = { (STRPTR)"100 MB", (STRPTR)"10 MB", (STRPTR)"650 MB (CD)", (STRPTR)"880 KB disk",
                          (STRPTR)"1440 KB disk", (STRPTR)"720 KB disk", 0 };
static const char *const sizearg[] = { "100m", "10m", "650m", "dd", "1440", "720" };
static STRPTR nolevel[] = { (STRPTR)"-", 0 };
static STRPTR lz4levels[] = { (STRPTR)"Fast", (STRPTR)"Best", 0 };
static STRPTR arcalevels[] = { (STRPTR)"Fast", (STRPTR)"Normal", (STRPTR)"Best", 0 };
static STRPTR pplevels[] = { (STRPTR)"0", (STRPTR)"1", (STRPTR)"2", (STRPTR)"3", (STRPTR)"4", 0 };
static STRPTR xpklevels[] = { (STRPTR)"Auto", (STRPTR)"10", (STRPTR)"20", (STRPTR)"30", (STRPTR)"40", (STRPTR)"50",
                              (STRPTR)"60", (STRPTR)"70", (STRPTR)"80", (STRPTR)"90", (STRPTR)"100", 0 };
#define PLUGLEVELS 20
static char plugtext[PLUGLEVELS][16], plugknown[8];   /* plugin the texts belong to, "" = none */
static STRPTR pluglevels[PLUGLEVELS + 1] = { (STRPTR)"-", 0 };
static int plugcount;                                 /* its levels, 0 = it has none */
static STRPTR *const levels[P_COUNT] = { lz4levels, arcalevels, nolevel, pplevels, xpklevels, pluglevels };
static int levelsel[P_COUNT] = { 0, 0, 0, 2, 0, 0 };  /* each method keeps its own */
static char names[2][8];                              /* in the gadget "Name": XPK module, plugin */
static STRPTR exists[] = { (STRPTR)"Ask", (STRPTR)"Replace", (STRPTR)"Keep", 0 };
static const int existarg[] = { AA_OVER_ASK, AA_OVER_REPLACE, AA_OVER_SKIP };

static struct NewMenu newmenu[] = {
    { NM_TITLE, (STRPTR)"Project", 0, 0, 0, 0 },
    { NM_ITEM, (STRPTR)"About...", (STRPTR)"?", 0, 0, (APTR)M_ABOUT },
    { NM_ITEM, (STRPTR)"Save messages...", (STRPTR)"S", 0, 0, (APTR)M_SAVE },
    { NM_ITEM, NM_BARLABEL, 0, 0, 0, 0 },
    { NM_ITEM, (STRPTR)"Quit", (STRPTR)"Q", 0, 0, (APTR)M_QUIT },
    { NM_TITLE, (STRPTR)"Options", 0, 0, 0, 0 },
    { NM_ITEM, (STRPTR)"Backup: read protected files too", 0, CHECKIT | MENUTOGGLE | CHECKED, 0, (APTR)M_FORCEREAD },
    { NM_ITEM, (STRPTR)"Backup: save amiarca.cfg too", 0, CHECKIT | MENUTOGGLE | CHECKED, 0, (APTR)M_CONFIG },
    { NM_ITEM, (STRPTR)"Backup: 8.3 names for segments", 0, CHECKIT | MENUTOGGLE, 0, (APTR)M_SHORT },
    { NM_ITEM, (STRPTR)"Restore: keep damaged files", 0, CHECKIT | MENUTOGGLE, 0, (APTR)M_DAMAGED },
    { NM_ITEM, (STRPTR)"Write a log file (AmiArca.log)", 0, CHECKIT | MENUTOGGLE | CHECKED, 0, (APTR)M_LOG },
    { NM_END, 0, 0, 0, 0, 0 } };

struct line { struct Node n; UWORD size; UBYTE more; char s[1]; };     /* more: goes on in the next one */

static struct Screen *scr;
static struct Window *win;
static struct DrawInfo *dri;
static APTR vi;
static struct Gadget *gads, *gad[G_COUNT];
static struct Menu *menu;
static struct TextAttr ta;
static struct TextFont *font;
static struct List lines;               /* shown in the list view */
static struct List fresh;               /* not yet handed over */
static ULONG nlines, dropped, jobline; /* jobline: lines since the job began */
static int busy, stop, quit, packsel, sizesel, existsel;
static int cols, rows;                  /* of the list view, in characters */
/* three status lines, each with a bar below. B_ALL and B_SIZE have the same scale: data
 * done, and what became of it in the archive */
enum { B_ALL, B_FILE, B_SIZE, B_COUNT };
static int bx, by[B_COUNT], bw, bh, sx, sy[B_COUNT], sw;
static LONG barnow[B_COUNT], tick;
static char cur[256];                   /* unfinished line of messages */
static int ncur;

/* ---- messages --------------------------------------------------------------- */
static void newlist(struct List *l)
{
    l->lh_Head = (struct Node *)&l->lh_Tail; l->lh_Tail = 0; l->lh_TailPred = (struct Node *)&l->lh_Head;
}
static void drop(struct List *l)
{
    struct line *x = (struct line *)RemHead(l);
    if (x) FreeMem(x, x->size);
}
static void show(void)                  /* hand over the new lines */
{
    struct Node *n;
    ULONG top;
    if (!win || !fresh.lh_Head->ln_Succ) return;
    GT_SetGadgetAttrs(gad[G_LOG], win, 0, GTLV_Labels, ~0UL, TAG_END);
    while ((n = RemHead(&fresh)) != 0) { AddTail(&lines, n); nlines++; }
    top = nlines > (ULONG)rows ? nlines - rows : 0;
    GT_SetGadgetAttrs(gad[G_LOG], win, 0, GTLV_Labels, (ULONG)&lines, GTLV_Top, top, TAG_END);
}
static void add(const char *s, int n, int more)
{
    long size = (long)sizeof(struct line) + n;
    struct line *x = AllocMem(size, MEMF_ANY | MEMF_CLEAR);
    if (!x) { dropped++; return; }                     /* status line and result still tell what matters */
    CopyMem((APTR)s, x->s, n);
    x->size = (UWORD)size; x->more = (UBYTE)more; x->n.ln_Name = x->s;
    AddTail(&fresh, &x->n);
    jobline++;
    /* a long list must not take the memory the program needs */
    while (nlines > 20000 || (nlines > 100 && AvailMem(MEMF_ANY) < 120000)) {
        GT_SetGadgetAttrs(gad[G_LOG], win, 0, GTLV_Labels, ~0UL, TAG_END);
        for (size = 0; size < 50 && lines.lh_Head->ln_Succ; size++) { drop(&lines); nlines--; dropped++; }
        GT_SetGadgetAttrs(gad[G_LOG], win, 0, GTLV_Labels, (ULONG)&lines, TAG_END);
    }
}
static void g_text(const char *s)
{
    for (; *s; s++) {
        if (*s == '\n') { add(cur, ncur, 0); ncur = 0; continue; }
        if (ncur == cols) { add(cur, ncur, 1); ncur = 0; }     /* long paths go on in the next line */
        cur[ncur++] = *s;
    }
}
static void status_at(const char *s, int line)
{
    int y = sy[line];
    struct RastPort *rp = win->RPort;
    long n = (long)strlen(s), max = sw / font->tf_XSize;
    if (n > max) { s += n - max; n = max; }     /* the end of a path says more */
    SetFont(rp, font);
    SetAPen(rp, dri->dri_Pens[TEXTPEN]); SetBPen(rp, dri->dri_Pens[BACKGROUNDPEN]); SetDrMd(rp, JAM2);
    Move(rp, sx, y + font->tf_Baseline);
    Text(rp, (STRPTR)s, n);
    if (n < max) {
        SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
        RectFill(rp, sx + n * font->tf_XSize, y, sx + sw - 1, y + font->tf_YSize - 1);
    }
}
static void bar(int i, LONG w)
{
    struct RastPort *rp = win->RPort;
    if (w > bw) w = bw;
    if (w == barnow[i]) return;
    SetDrMd(rp, JAM1);
    if (w > barnow[i]) {
        SetAPen(rp, dri->dri_Pens[FILLPEN]);
        RectFill(rp, bx + barnow[i], by[i], bx + w - 1, by[i] + bh - 1);
    } else {
        SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
        RectFill(rp, bx + w, by[i], bx + barnow[i] - 1, by[i] + bh - 1);
    }
    barnow[i] = w;
}

static void status(const char *s) { status_at(s, B_ALL); status_at("", B_FILE); bar(B_FILE, 0); }
/* part of the bar for part of all; the numbers may be larger than 32 bits */
static LONG share(aa_u64 part, aa_u64 all)
{
    while (all > 0xFFFFF) { all >>= 1; part >>= 1; }
    if (part > all) part = all;
    return all ? (LONG)((ULONG)part * (ULONG)bw / (ULONG)all) : 0;
}

/* ---- questions: the button on the right and every failure mean the careful choice */
static LONG request(const char *text, const char *buttons, const char *a, const char *b)
{
    struct EasyStruct es;
    ULONG args[2];
    LONG k;
    es.es_StructSize = sizeof es; es.es_Flags = 0;
    es.es_Title = (STRPTR)AA_NAME; es.es_TextFormat = (STRPTR)text; es.es_GadgetFormat = (STRPTR)buttons;
    args[0] = (ULONG)a; args[1] = (ULONG)b;
    show();
    k = EasyRequestArgs(win, &es, 0, args);
    return k < 0 ? 0 : k;
}
static const char *tail(const char *s, char *b)         /* too wide requesters do not open */
{
    long n = (long)strlen(s);
    if (n <= 56) return s;
    strcpy(b, "..."); strcpy(b + 3, s + n - 53);
    return b;
}
static int g_replace(const char *path)
{
    static const int r[] = { UI_NO, UI_YES, UI_ALL, UI_NONE };
    char b[60];
    return r[request("This file exists already:\n%s", "Replace|Replace all|Keep all|Keep", tail(path, b), 0)];
}
static int g_names(void)
{
    LONG k = request("The target cannot store some of the names,\nsee the messages.", "Shorten them|Leave them out|Cancel", 0, 0);
    return k == 1 ? 's' : k == 2 ? 'l' : 'c';
}
static int g_confirm(const char *q) { return request("%s", "Continue|Cancel", q, 0) == 1; }

static int choose(const char *title, const char *drawer, const char *file, char *buf, long cap)
{
    struct FileRequester *r;
    int ok = 0;
    if (!AslBase && !(AslBase = OpenLibrary((STRPTR)"asl.library", 37))) {
        request("asl.library is missing.\nPlease type the path.", "Ok", 0, 0);
        return 0;
    }
    r = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)win, ASLFR_TitleText, (ULONG)title,
        ASLFR_InitialDrawer, (ULONG)drawer, file ? ASLFR_InitialFile : TAG_IGNORE, (ULONG)file,
        ASLFR_Flags1, file ? (ULONG)FRF_DOSAVEMODE : 0UL, ASLFR_Flags2, file ? 0UL : (ULONG)FRF_DRAWERSONLY, TAG_END);
    if (!r) return 0;
    if (AslRequest(r, 0)) {
        if ((long)strlen((char *)r->fr_Drawer) < cap) {
            strcpy(buf, (char *)r->fr_Drawer);
            ok = !file || (*r->fr_File && AddPart((STRPTR)buf, r->fr_File, cap));
        } else request("This path is too long for the window.\nPlease use " AA_NAME "CLI or an assign.", "Ok", 0, 0);
    }
    FreeAslRequest(r);
    return ok;
}
static const char *field(int g) { return (const char *)((struct StringInfo *)gad[g]->SpecialInfo)->Buffer; }

static int g_segment(ULONG num, int more, const char *dir, char *buf, long cap)
{
    char t[100];
    LONG k;
    format(t, more ? "Is there a segment %lu?\nInsert its disk or choose the drawer." : "Segment %lu is missing.\nInsert its disk or choose the drawer.", num);
    for (;;) {
        k = request("%s", "Look again|Choose...|Not available|No more segments", t, 0);
        if (k != 2) break;
        if (choose("Drawer with the missing segment", dir, 0, buf, cap)) return UI_YES;
    }
    if (k == 3) return UI_NO;
    if (k != 1 || (long)strlen(dir) >= cap) return UI_NONE;
    strcpy(buf, dir);
    return UI_YES;
}

/* ---- while a job runs ------------------------------------------------------- */
static int now(void)
{
    struct DateStamp d;
    DateStamp(&d);
    return (int)(d.ds_Minute * 3000 + d.ds_Tick);
}
static int g_stopped(void)
{
    struct IntuiMessage *m;
    int t = now();
    while ((m = GT_GetIMsg(win->UserPort)) != 0) {
        ULONG c = m->Class;
        UWORD code = m->Code;
        APTR a = m->IAddress;
        GT_ReplyIMsg(m);
        if (c == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, TRUE); }
        else if (c == IDCMP_CLOSEWINDOW) stop = quit = 1;
        else if (c == IDCMP_GADGETUP && ((struct Gadget *)a)->GadgetID == G_STOP) stop = 1;
        else if (c == IDCMP_VANILLAKEY && (code == 27 || (code | 32) == 'p')) stop = 1;
    }
    if (CheckSignal(SIGBREAKF_CTRL_C)) stop = 1;
    if (t < tick || t - tick >= 25) show();
    return stop;
}
static void g_progress(const struct aa_progress *p, const struct job_stat *k)
{
    char b[200];
    aa_u64 total = k->total;
    int t = now();
    long n, k2;
    const char *name;
    static const char *last;
    if (t >= tick && t - tick < 25 && k->what == last && !p->slow) return;
    tick = t; last = k->what;
    if (total) {
        aa_u64 done = p->bytes > total ? total : p->bytes;
        ULONG pc = job_percent(done, total);
        if (pc == 100 && done < total) pc = 99;
        bar(B_ALL, share(done, total));
        bar(B_SIZE, share(k->packed, total));
        format(b, "%s %lu%%: %lu of %lu KB", k->what, pc, (ULONG)(p->bytes >> 10), (ULONG)(k->total >> 10));
    } else {
        bar(B_ALL, 0);
        format(b, "%s: %lu entries, %lu KB", k->what, p->entries, (ULONG)(p->bytes >> 10));
    }
    if (k->rate) format(b + strlen(b), ", %lu KB/s", k->rate);
    format(b + strlen(b), ", %lu:%02lu", k->secs / 60, k->secs % 60);
    if (k->left && k->secs > 2) format(b + strlen(b), ", %lu:%02lu left", k->left / 60, k->left % 60);
    if (k->problems) format(b + strlen(b), ", %lu PROBLEMS", k->problems);
    status_at(b, B_ALL);
    n = sw / font->tf_XSize;
    if (n > 150) n = 150;
    name = p->path ? name_text(p->path) : "";
    *b = 0;
    if (p->file_size > 65536) {         /* smaller ones are done in one step */
        format(b, " (%lu of %lu KB)", (ULONG)(p->file_done >> 10), (ULONG)(p->file_size >> 10));
        bar(B_FILE, share(p->file_done, p->file_size));
    } else bar(B_FILE, 0);
    n -= (long)strlen(b);
    k2 = (long)strlen(name);
    if (k2 > n) { name += k2 - n; k2 = n; }     /* the end of a path says more */
    memmove(b + k2, b, strlen(b) + 1);
    memcpy(b, name, (size_t)k2);
    status_at(b, B_FILE);
    if (k->raw) {
        format(b, "Compression: %lu KB -> %lu KB, %lu%%", (ULONG)(k->raw >> 10), (ULONG)(k->packed >> 10), job_percent(k->packed, k->raw));
        if (p->segment) format(b + strlen(b), p->segment <= k->parts ? ", part %lu of %lu" : ", part %lu", p->segment, k->parts);
        status_at(b, B_SIZE);
    }
}
/* ---- password: Intuition has no gadget that hides what is typed --------------------- */
static void stars(struct Window *w, const char *q, int n)
{
    struct RastPort *rp = w->RPort;
    int cw = font->tf_XSize, x = w->BorderLeft + cw, y = w->BorderTop + 4, max = (w->Width - w->BorderLeft - w->BorderRight) / cw - 3;
    char b[80];
    SetFont(rp, font);
    SetAPen(rp, dri->dri_Pens[TEXTPEN]); SetBPen(rp, dri->dri_Pens[BACKGROUNDPEN]); SetDrMd(rp, JAM2);
    Move(rp, x, y + font->tf_Baseline); Text(rp, (STRPTR)q, (long)strlen(q));
    if (n > max - 1) n = max - 1;
    memset(b, '*', (size_t)n); b[n++] = '_'; memset(b + n, ' ', (size_t)(max - n));
    Move(rp, x, y + font->tf_YSize + 4 + font->tf_Baseline); Text(rp, (STRPTR)b, max);
    Move(rp, x, y + 2 * (font->tf_YSize + 4) + font->tf_Baseline); Text(rp, (STRPTR)"Return: ok   Esc: none", 22);
}
static int g_secret(const char *q, char *b)
{
    int cw = font->tf_XSize, ch = font->tf_YSize, n = 0, done = 0;
    int ww = 44 * cw + scr->WBorLeft + scr->WBorRight, wh = scr->WBorTop + scr->Font->ta_YSize + 1 + 3 * (ch + 4) + 4 + scr->WBorBottom;
    struct Window *w;
    struct IntuiMessage *m;
    show();
    w = OpenWindowTags(0, WA_Left, (ULONG)((scr->Width - ww) / 2), WA_Top, (ULONG)((scr->Height - wh) / 2), WA_Width, (ULONG)ww, WA_Height, (ULONG)wh,
        WA_Title, (ULONG)"Password", WA_PubScreen, (ULONG)scr, WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY,
        WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH, TAG_END);
    if (!w) { DisplayBeep(scr); return 0; }
    stars(w, q, 0);
    while (!done) {
        if (Wait(1UL << w->UserPort->mp_SigBit | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) { stop = 1; done = -1; }
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)) != 0) {
            ULONG c = m->Class;
            UWORD code = m->Code;
            ReplyMsg((struct Message *)m);
            if (done) continue;
            if (c == IDCMP_CLOSEWINDOW || code == 27) done = -1;
            else if (code == 13) done = 1;
            else if (code == 8 || code == 127) { if (n) n--; }
            else if (code >= 32 && n < 255) b[n++] = (char)code;
            stars(w, q, n);
        }
    }
    CloseWindow(w);
    if (done < 0) n = 0;
    b[n] = 0;
    return n;
}
static const struct ui window_ui = { g_text, g_progress, g_stopped, 1, 1, g_replace, g_segment, g_names, g_confirm, g_secret };

static void enable(void)
{
    int i;
    for (i = 1; i < G_COUNT; i++) {
        int off = busy;
        if (i == G_LOG) continue;
        if (i == G_STOP) off = !busy;
        if ((i == G_MODULE || i == G_MODULE_LIST) && packsel != P_XPK && packsel != P_PLUGIN) off = 1;
        if (i == G_LEVEL && (packsel == P_STORE || (packsel == P_PLUGIN && !plugcount))) off = 1;
        if (((gad[i]->Flags & GFLG_DISABLED) != 0) != off) GT_SetGadgetAttrs(gad[i], win, 0, GA_Disabled, (ULONG)off, TAG_END);
    }
}
static void set_name(const char *s) { GT_SetGadgetAttrs(gad[G_MODULE], win, 0, GTST_String, (ULONG)s, TAG_END); }

/* the plugin in the gadget may be another one now: its levels. 0 = cannot be used */
static int plugin_changed(void)
{
    const char *s = field(G_MODULE);
    int i, n, preset = 0;
    if (*plugknown && job_same(s, plugknown)) return 1;
    /* the gadget must not look at texts that change */
    GT_SetGadgetAttrs(gad[G_LEVEL], win, 0, GTCY_Labels, (ULONG)nolevel, GTCY_Active, 0, TAG_END);
    n = *s ? job_levels(s, plugtext, PLUGLEVELS, &preset) : -1;
    *plugknown = 0;
    if (n >= 0 && plugin_id(plugknown, s) && strcmp(s, plugknown)) set_name(plugknown);     /* rle1 -> RLE1 */
    plugcount = n < 0 ? 0 : n;
    for (i = 0; i < plugcount; i++) pluglevels[i] = (STRPTR)plugtext[i];
    if (!i) pluglevels[i++] = (STRPTR)"-";
    pluglevels[i] = 0;
    levelsel[P_PLUGIN] = preset;
    return n >= 0;
}
static void pack_changed(void)
{
    static int was;                     /* 1 XPK, 2 plugin: whose name is in the gadget */
    int is = packsel == P_XPK ? 1 : packsel == P_PLUGIN ? 2 : 0;
    if (is && is != was) {
        if (was) strcpy(names[was - 1], field(G_MODULE));
        set_name(names[is - 1]);
        was = is;
    }
    if (packsel == P_PLUGIN) plugin_changed();
    GT_SetGadgetAttrs(gad[G_LEVEL], win, 0, GTCY_Labels, (ULONG)levels[packsel],
        GTCY_Active, (ULONG)levelsel[packsel], TAG_END);
    enable();
}
static int option(int id)
{
    struct MenuItem *m;
    struct Menu *t;
    for (t = menu; t; t = t->NextMenu)
        for (m = t->FirstItem; m; m = m->NextItem)
            if (GTMENUITEM_USERDATA(m) == (APTR)id) return (m->Flags & CHECKED) != 0;
    return 0;
}

/* patterns separated by spaces, "with quotes" if they contain some */
static char **patterns(void)
{
    static char b[256], *v[130];
    char *p = b;
    int n = 0;
    strcpy(b, field(G_EXCLUDE));
    while (*p) {
        char end = ' ';
        while (*p == ' ') p++;
        if (!*p) break;
        if (*p == '"') { end = '"'; p++; }
        v[n++] = p;
        while (*p && *p != end) p++;
        if (*p) *p++ = 0;
    }
    v[n] = 0;
    return v;
}

static int backup(void)
{
    struct aa_backup_opt o;
    static char module[8];
    int sel = levelsel[packsel];
    const char *pack = packsel == P_XPK ? field(G_MODULE) : packsel == P_PP ? "PP" : packsel == P_ARCA ? "ARCA" : packsel == P_STORE ? "STORE" : sel ? "BEST" : "FAST";
    LONG level = packsel == P_XPK ? sel * 10 : packsel == P_ARCA ? sel + 1 : sel;
    memset(&o, 0, sizeof o);
    o.segsize = job_size(sizearg[sizesel]);
    o.blocksize = 65536;
    o.no_config = !option(M_CONFIG); o.name83 = option(M_SHORT);
    o.no_verify = !(gad[G_CHECK]->Flags & GFLG_SELECTED);
    afs->forceread = option(M_FORCEREAD);
    if (packsel == P_PLUGIN) {          /* the name may have been typed without Return */
        if (!*field(G_MODULE)) return complain("please choose a plugin");
        if (!plugin_changed()) { pack_changed(); return complain(job_why); }
        pack_changed();
        level = levelsel[P_PLUGIN] + 1;
        if (job_plugin(&o, field(G_MODULE), plugcount ? &level : 0)) return RC_FAIL;
        return job_backup(field(G_FILES), field(G_ARCHIVE), &o, patterns(), 0);
    }
    if (packsel == P_XPK && strlen(pack) != 4) return complain("please choose an XPK module");
    if (job_pack(&o, pack, packsel == P_PP || packsel == P_ARCA || (packsel == P_XPK && level) ? &level : 0, module)) return RC_FAIL;
    return job_backup(field(G_FILES), field(G_ARCHIVE), &o, patterns(), 0);
}
static int restore(void)
{
    struct aa_extract_opt x;
    char a[60], b[60];
    memset(&x, 0, sizeof x);
    x.overwrite = existarg[existsel];
    x.keep_damaged = option(M_DAMAGED);
    if (request("Restore the archive\n%s\nto\n%s", "Restore|Cancel", tail(field(G_ARCHIVE), a), tail(field(G_FILES), b)) != 1)
        return complain("nothing was restored");
    return job_extract(field(G_ARCHIVE), field(G_FILES), &x, 0);
}

static int put_lines(BPTR f, ULONG skip)        /* 1 = could not write everything */
{
    struct line *x;
    int bad = 0;
    for (x = (struct line *)lines.lh_Head; x->n.ln_Succ; x = (struct line *)x->n.ln_Succ) {
        long n = (long)strlen(x->s);
        if (skip) { skip--; continue; }
        if (Write(f, x->s, n) != n || (!x->more && Write(f, (APTR)"\n", 1) != 1)) bad = 1;
    }
    return bad;
}
/* Appended when the job is done: the log may be inside of what is saved */
static void logfile(int what, int rc)
{
    static const char *const names[] = { "BACKUP", "RESTORE", "VERIFY" };
    struct DateTime dt;
    char day[LEN_DATSTRING], clock[LEN_DATSTRING], b[100];
    struct Process *me = (struct Process *)FindTask(0);
    BPTR f;
    int bad;
    /* after a start from a floppy disk this disk may be gone or protected: no requester */
    me->pr_WindowPtr = (APTR)-1;
    f = Open((STRPTR)"PROGDIR:AmiArca.log", MODE_READWRITE);
    bad = !f;
    if (f) {
        memset(&dt, 0, sizeof dt);
        DateStamp(&dt.dat_Stamp);
        dt.dat_Format = FORMAT_INT; dt.dat_StrDate = (STRPTR)day; dt.dat_StrTime = (STRPTR)clock;
        if (!DateToStr(&dt)) *day = *clock = 0;
        if (Seek(f, 0, OFFSET_END) < 0) bad = 1;
        format(b, "--- %s %s  %s, result %ld\nFiles: ", day, clock, names[what - G_BACKUP], (LONG)rc);
        if (!bad && (FPuts(f, (STRPTR)b) || FPuts(f, (STRPTR)(what == G_VERIFY ? "-" : field(G_FILES))) ||
            FPuts(f, (STRPTR)"\nArchive: ") || FPuts(f, (STRPTR)field(G_ARCHIVE)) || FPuts(f, (STRPTR)"\n"))) bad = 1;
        if (dropped) { format(b, "(%lu older lines are missing: not enough memory)\n", dropped); FPuts(f, (STRPTR)b); }
        if (!Flush(f)) bad = 1;
        if (put_lines(f, nlines > jobline ? nlines - jobline : 0)) bad = 1;
        if (!Close(f)) bad = 1;
    }
    me->pr_WindowPtr = win;
    if (bad) { g_text("The log file PROGDIR:AmiArca.log could not be written.\n"); show(); }
}

static void start(int what)
{
    int rc = RC_FAIL;
    if (busy) return;
    if (!*field(G_ARCHIVE) || ((what == G_BACKUP || what == G_RESTORE) && !*field(G_FILES))) {
        status(!*field(G_ARCHIVE) ? "Please enter the drawer of the archive." : "Please enter the drawer with the files.");
        DisplayBeep(scr);
        ActivateGadget(gad[*field(G_ARCHIVE) ? G_FILES : G_ARCHIVE], win, 0);
        return;
    }
    if (nlines) g_text("\n");
    jobline = dropped = 0;
    busy = 1; stop = 0; tick = -10000;
    ClearMenuStrip(win);
    enable();
    bar(B_ALL, 0); bar(B_SIZE, 0);
    status("Working..."); status_at("", B_SIZE);
    if (job_begin(&window_ui)) {
        if (what == G_BACKUP) rc = backup();
        else if (what == G_RESTORE) rc = restore();
        else if (what == G_LIST) rc = job_list(field(G_ARCHIVE));
        else {
            struct aa_extract_opt x;
            memset(&x, 0, sizeof x);
            rc = job_extract(field(G_ARCHIVE), 0, &x, 0);
        }
        job_end();
    } else g_text(AA_NAME ": not enough memory\n");
    if (ncur) g_text("\n");
    if (dropped) {
        char b[120];
        format(b, "%lu older lines were dropped to save memory. " AA_NAME "CLI with REPORT keeps them all.\n", dropped);
        g_text(b);
    }
    if (rc && job_problems()) { char b[60]; format(b, "%lu problems, listed above.\n", job_problems()); g_text(b); }
    show();
    if (what != G_LIST && option(M_LOG)) logfile(what, rc);
    if (rc < RC_ERROR) bar(B_ALL, bw);
    status(rc == RC_OK ? "Finished." : rc == RC_WARN ? "Finished, but please read the messages." :
           stop ? "Stopped." : rc == RC_ERROR ? "PROBLEMS FOUND: please read the messages." : "NOT DONE: please read the messages.");
    if (rc >= RC_ERROR && !stop) DisplayBeep(scr);
    busy = 0;
    enable();
    ResetMenuStrip(win, menu);
}

static void save(void)
{
    char p[300];
    BPTR f;
    int bad;
    if (!choose("Save the messages", "", "AmiArca.log", p, sizeof p)) return;
    if ((f = Lock((STRPTR)p, ACCESS_READ)) != 0) {
        char b[60];
        UnLock(f);
        if (request("This file exists already:\n%s", "Replace|Cancel", tail(p, b), 0) != 1) return;
    }
    if (!(f = Open((STRPTR)p, MODE_NEWFILE))) { status("The file cannot be written."); DisplayBeep(scr); return; }
    bad = put_lines(f, 0);
    if (!Close(f)) bad = 1;
    status(bad ? "The file is incomplete." : "Messages saved.");
}

/* ---- list of the XPK modules or plugins --------------------------------------- */
static int add_module(struct List *l, const char *name)     /* sorted, each one once */
{
    struct Node *n, *at = 0;
    struct line *x;
    for (n = l->lh_Head; n->ln_Succ; n = n->ln_Succ) {
        int k = strcmp(n->ln_Name, name);
        if (!k) return 0;
        if (k > 0) break;
        at = n;
    }
    if (!(x = AllocMem((long)(sizeof *x + strlen(name)), MEMF_ANY | MEMF_CLEAR))) return 0;
    x->size = (UWORD)(sizeof *x + strlen(name)); strcpy(x->s, name); x->n.ln_Name = x->s;
    Insert(l, &x->n, at);
    return 1;
}
/* LIBS: may be an assign to several drawers. The modules are only looked at, not loaded: the
 * one that gets chosen is tried when the backup starts. */
static int find_modules(struct List *l)
{
    struct DevProc *dp = 0;
    struct FileInfoBlock *f = AllocDosObject(DOS_FIB, 0);
    int count = 0;
    while (f && (dp = GetDeviceProc((STRPTR)"LIBS:", dp)) != 0) {
        BPTR old, k;
        struct MsgPort *fs = SetFileSysTask(dp->dvp_Port);
        old = CurrentDir(dp->dvp_Lock);
        k = Lock((STRPTR)"compressors", ACCESS_READ);
        CurrentDir(old); SetFileSysTask(fs);
        if (!k) continue;
        if (Examine(k, f)) while (ExNext(k, f)) {
            char *s = (char *)f->fib_FileName, name[5];
            int i;
            if (strlen(s) != 15 || !job_same(s + 7, ".library")) continue;
            for (i = 0; i < 4; i++) name[i] = (char)aa_fold((unsigned char)s[3 + i], AF_ENC_AMIGA);
            name[4] = 0; s[3] = 0;
            if (job_same(s, "xpk")) count += add_module(l, name);
        }
        UnLock(k);
    }
    if (dp) FreeDeviceProc(dp);
    if (f) FreeDosObject(DOS_FIB, f);
    return count;
}
/* "RLE1  Run length"; the ID is taken from it again */
static void one_plugin(void *l, const char *id)
{
    char b[80];
    strcpy(b, id); strcat(b, "  "); strcat(b, job_about(id, 22));     /* the list has 42 columns */
    add_module(l, b);
}

static void choose_module(void)
{
    struct List mods;
    struct Gadget *list = 0, *g;
    struct NewGadget ng;
    struct Window *w = 0;
    struct IntuiMessage *m;
    int plug = packsel == P_PLUGIN;
    struct Library *xpk = plug ? 0 : OpenLibrary((STRPTR)"xpkmaster.library", 2);
    int cw = font->tf_XSize, ch = font->tf_YSize, top = scr->WBorTop + scr->Font->ta_YSize + 1, n, done = 0;
    if (!plug && !xpk) { request("xpkmaster.library is missing.\nXPK has to be installed first.", "Ok", 0, 0); return; }
    if (xpk) CloseLibrary(xpk);
    newlist(&mods);
    n = plug ? plugfind(&mods, one_plugin) : find_modules(&mods);
    if (!n) { request(plug ? "There are no plugins in the drawer\nPlugins of this program or in LIBS:AmiArca." : "There are no XPK modules in LIBS:compressors.", "Ok", 0, 0); return; }
    if (n > 12) n = 12;
    if (n < 4) n = 4;
    memset(&ng, 0, sizeof ng);
    ng.ng_LeftEdge = scr->WBorLeft + 4; ng.ng_TopEdge = top + 2; ng.ng_Width = (plug ? 42 : 20) * cw; ng.ng_Height = n * ch + 4;
    ng.ng_TextAttr = &ta; ng.ng_VisualInfo = vi; ng.ng_GadgetID = 1;
    if ((g = CreateContext(&list)) != 0) g = CreateGadget(LISTVIEW_KIND, g, &ng, GTLV_Labels, (ULONG)&mods, TAG_END);
    if (g) {
        int ww = ng.ng_LeftEdge + ng.ng_Width + 4 + scr->WBorRight, wh = ng.ng_TopEdge + ng.ng_Height + 2 + scr->WBorBottom;
        int x = win->LeftEdge + gad[G_MODULE]->LeftEdge, y = win->TopEdge + gad[G_MODULE]->TopEdge + gad[G_MODULE]->Height;
        if (x + ww > scr->Width) x = scr->Width - ww;
        if (x < 0) x = 0;
        if (y + wh > scr->Height) y = scr->Height - wh;
        if (y < 0) y = 0;
        w = OpenWindowTags(0, WA_Left, (ULONG)x, WA_Top, (ULONG)y, WA_Width, (ULONG)ww, WA_Height, (ULONG)wh,
            WA_Title, (ULONG)(plug ? "Plugins" : "XPK modules"), WA_PubScreen, (ULONG)scr, WA_Gadgets, (ULONG)list,
            WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY | LISTVIEWIDCMP,
            WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH, TAG_END);
    }
    if (!w) DisplayBeep(scr);
    else {
        GT_RefreshWindow(w, 0);
        while (!done) {
            if (Wait(1UL << w->UserPort->mp_SigBit | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) done = quit = 1;
            while ((m = GT_GetIMsg(w->UserPort)) != 0) {
                ULONG c = m->Class;
                UWORD code = m->Code;
                GT_ReplyIMsg(m);
                if (c == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(w); GT_EndRefresh(w, TRUE); }
                else if (c == IDCMP_CLOSEWINDOW || (c == IDCMP_VANILLAKEY && code == 27)) done = 1;
                else if (c == IDCMP_GADGETUP && !done) {
                    struct Node *k = mods.lh_Head;
                    while (code-- && k->ln_Succ) k = k->ln_Succ;
                    if (k->ln_Succ) { k->ln_Name[4] = 0; set_name(k->ln_Name); }
                    done = 1;
                }
            }
        }
        CloseWindow(w);
        /* clicks into the main window meanwhile do not count */
        while ((m = GT_GetIMsg(win->UserPort)) != 0) {
            ULONG c = m->Class;
            GT_ReplyIMsg(m);
            if (c == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, TRUE); }
        }
    }
    FreeGadgets(list);
    while (mods.lh_Head->ln_Succ) drop(&mods);
}

static char only[8];
static void first_plugin(void *n, const char *id) { if (!(*(int *)n)++) strcpy(only, id); }
static void about_plugin(void)
{
    char b[120];
    const char *s = field(G_MODULE);
    if (!*plugknown) { if (*s) status(job_why); return; }
    format(b, "Plugin %s: ", (ULONG)s);
    strcat(b, job_about(plugknown, 40));
    status(b);
}
/* "Plugin" was chosen, and there is no name yet. mouse: a window may open; with the key, one goes
 * on to the next method */
static void suggest(int mouse)
{
    int n = 0;
    if (packsel != P_PLUGIN) { status(""); return; }
    if (!*field(G_MODULE)) {
        plugfind(&n, first_plugin);
        if (!n) { status("No plugins found. Copy them to Plugins next to AmiArca or to LIBS:AmiArca."); return; }
        if (n == 1) set_name(only);
        else if (mouse) choose_module();
        else { status("There are several plugins: press M for the list."); return; }
        pack_changed();
    }
    about_plugin();
}

/* ---- layout ----------------------------------------------------------------- */
static struct Gadget *make(struct Gadget *g, int kind, int id, int x, int y, int w, int h, const char *label, ULONG t1, ULONG v1, ULONG t2, ULONG v2)
{
    struct NewGadget ng;
    memset(&ng, 0, sizeof ng);
    ng.ng_LeftEdge = x; ng.ng_TopEdge = y; ng.ng_Width = w; ng.ng_Height = h;
    ng.ng_GadgetText = (STRPTR)label; ng.ng_TextAttr = &ta; ng.ng_GadgetID = id; ng.ng_VisualInfo = vi;
    ng.ng_Flags = kind == BUTTON_KIND ? PLACETEXT_IN : PLACETEXT_LEFT;
    return gad[id] = CreateGadget(kind, g, &ng, GT_Underscore, '_', t1, v1, t2, v2, TAG_END);
}
static int layout(void)                 /* 0 = does not fit with this font, -1 = failed */
{
    int cw = font->tf_XSize, ch = font->tf_YSize, h = ch + 5, step = h + 2;
    int left = scr->WBorLeft + 4, top = scr->WBorTop + scr->Font->ta_YSize + 3, w = 76 * cw, y = top;
    int lab = left + 9 * cw, more, wh, i;
    struct Gadget *g;
    bh = scr->Height < 256 ? 4 : 6;
    more = scr->Height - top - 5 * step - (3 * ch + 3 * bh + 15) - scr->WBorBottom - 6;
    rows = more / ch;
    if (rows > 16) rows = 16;
    if (rows < 5 || w + left + scr->WBorRight + 4 > scr->Width) return 0;
    if (!(g = CreateContext(&gads))) return -1;
    for (i = 0; i < 2; i++, y += step) {
        g = make(g, STRING_KIND, i ? G_ARCHIVE : G_FILES, lab, y, w - 14 * cw, h, i ? "_Archive" : "_Files", GTST_MaxChars, 255, TAG_IGNORE, 0);
        g = make(g, BUTTON_KIND, i ? G_ARCHIVE_ASL : G_FILES_ASL, left + w - 4 * cw, y, 4 * cw, h, "...", TAG_IGNORE, 0, TAG_IGNORE, 0);
    }
    g = make(g, CYCLE_KIND, G_PACK, lab, y, 15 * cw, h, "Pac_k", GTCY_Labels, (ULONG)packs, GTCY_Active, (ULONG)packsel);
    g = make(g, STRING_KIND, G_MODULE, left + 29 * cw, y, 13 * cw / 2, h, "Name", GTST_MaxChars, 4, GA_Disabled, 1);
    g = make(g, BUTTON_KIND, G_MODULE_LIST, left + 71 * cw / 2, y, 3 * cw, h, "...", GA_Disabled, 1, TAG_IGNORE, 0);
    g = make(g, CYCLE_KIND, G_LEVEL, left + 45 * cw, y, 19 * cw / 2, h, "Level", GTCY_Labels, (ULONG)levels[packsel], GTCY_Active, (ULONG)levelsel[packsel]);
    g = make(g, CYCLE_KIND, G_SEGSIZE, left + w - 15 * cw, y, 15 * cw, h, "Part_s", GTCY_Labels, (ULONG)sizes, TAG_IGNORE, 0);
    y += step;
    g = make(g, STRING_KIND, G_EXCLUDE, lab, y, 24 * cw, h, "E_xclude", GTST_MaxChars, 255, TAG_IGNORE, 0);
    g = make(g, CYCLE_KIND, G_EXISTING, left + 49 * cw, y, 11 * cw, h, "_Existing files", GTCY_Labels, (ULONG)exists, TAG_IGNORE, 0);
    g = make(g, CHECKBOX_KIND, G_CHECK, left + w - 27, y + (h > 11 ? (h - 11) / 2 : 0), 26, 11, "_Test after", GTCB_Checked, 1, TAG_IGNORE, 0);
    y += step;
    {
        static const char *const t[] = { "_Backup", "_Restore", "_Verify", "_List", "Sto_p" };
        int bwid = (w - 4 * 8) / 5;
        for (i = 0; i < 5; i++)
            g = make(g, BUTTON_KIND, G_BACKUP + i, left + i * (bwid + 8), y, bwid, h, t[i], GA_Disabled, i == 4, TAG_IGNORE, 0);
    }
    y += step + 1;
    g = make(g, LISTVIEW_KIND, G_LOG, left, y, w, rows * ch + 4, 0, GTLV_Labels, (ULONG)&lines, GTLV_ReadOnly, 1);
    if (!g) return -1;
    cols = (w - 16 - 12) / cw;
    y += rows * ch + 4 + 2;
    sx = left; sw = w; bx = left + 2; bw = w - 4;
    for (i = 0; i < B_COUNT; i++) {
        sy[i] = y; y += ch + 1;
        by[i] = y + 1; y += bh + 2 + 2;
    }
    y -= 2;
    wh = y + 2 + scr->WBorBottom;
    win = OpenWindowTags(0, WA_Left, (ULONG)((scr->Width - (left + w + 4 + scr->WBorRight)) / 2), WA_Top, (ULONG)((scr->Height - wh) / 2),
        WA_Width, (ULONG)(left + w + 4 + scr->WBorRight), WA_Height, (ULONG)wh,
        WA_Title, (ULONG)(AA_NAME " " AA_VERSION), WA_PubScreen, (ULONG)scr, WA_Gadgets, (ULONG)gads,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY | IDCMP_MENUPICK | BUTTONIDCMP | STRINGIDCMP | CYCLEIDCMP | CHECKBOXIDCMP | LISTVIEWIDCMP,
        WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH | WFLG_NEWLOOKMENUS,
        TAG_END);
    return win ? 1 : -1;
}
static void set_font(struct TextFont *f)
{
    font = f;
    ta.ta_Name = (STRPTR)f->tf_Message.mn_Node.ln_Name; ta.ta_YSize = f->tf_YSize; ta.ta_Style = 0; ta.ta_Flags = f->tf_Flags;
}

static void gadget(int id, UWORD code)
{
    char p[256];
    switch (id) {
    case G_FILES_ASL: case G_ARCHIVE_ASL:
        if (choose(id == G_FILES_ASL ? "Drawer with the files" : "Drawer of the archive", field(id - 1), 0, p, sizeof p))
            GT_SetGadgetAttrs(gad[id - 1], win, 0, GTST_String, (ULONG)p, TAG_END);
        break;
    case G_PACK: packsel = code; pack_changed(); suggest(1); break;
    case G_LEVEL: levelsel[packsel] = code; break;
    case G_MODULE_LIST: choose_module(); /* fall through */
    case G_MODULE:
        if (packsel != P_PLUGIN) break;
        if (!plugin_changed() && *field(G_MODULE)) request("This plugin cannot be used:\n%s", "Ok", job_why, 0);
        pack_changed();
        about_plugin();
        break;
    case G_SEGSIZE: sizesel = code; break;
    case G_EXISTING: existsel = code; break;
    case G_BACKUP: case G_RESTORE: case G_VERIFY: case G_LIST: start(id); break;
    }
}
static void key(int c)
{
    static const char keys[] = "faxbrvl";
    static const UBYTE ids[] = { G_FILES, G_ARCHIVE, G_EXCLUDE, G_BACKUP, G_RESTORE, G_VERIFY, G_LIST };
    const char *k = c ? strchr(keys, c | 32) : 0;
    if (k && *k) { if (k - keys < 3) ActivateGadget(gad[ids[k - keys]], win, 0); else start(ids[k - keys]); return; }
    switch (c | 32) {
    case 'k': packsel = packsel == P_COUNT - 1 ? 0 : packsel + 1; GT_SetGadgetAttrs(gad[G_PACK], win, 0, GTCY_Active, (ULONG)packsel, TAG_END); pack_changed(); suggest(0); break;
    case 'm': if (packsel == P_XPK || packsel == P_PLUGIN) gadget(G_MODULE_LIST, 0); break;
    case 's': sizesel = sizesel == 5 ? 0 : sizesel + 1; GT_SetGadgetAttrs(gad[G_SEGSIZE], win, 0, GTCY_Active, (ULONG)sizesel, TAG_END); break;
    case 'e': existsel = existsel == 2 ? 0 : existsel + 1; GT_SetGadgetAttrs(gad[G_EXISTING], win, 0, GTCY_Active, (ULONG)existsel, TAG_END); break;
    case 't': GT_SetGadgetAttrs(gad[G_CHECK], win, 0, GTCB_Checked, (ULONG)!(gad[G_CHECK]->Flags & GFLG_SELECTED), TAG_END); break;
    }
}
static void menupick(UWORD code)
{
    struct MenuItem *m;
    while (code != MENUNULL && !quit && (m = ItemAddress(menu, code)) != 0) {
        UWORD next = m->NextSelect;
        switch ((int)GTMENUITEM_USERDATA(m)) {
        case M_ABOUT:
            request(AA_NAME " " AA_VERSION " (" AA_DATE ")\nBackups in a documented format\n\n"
                    "Copyright 2026-2027 Ronny Krueger\nGNU General Public License, version 3", "Ok", 0, 0);
            break;
        case M_SAVE: save(); break;
        case M_QUIT: quit = 1; break;
        }
        code = next;
    }
}

int main(int argc, char **argv)
{
    struct Process *me = (struct Process *)FindTask(0);
    APTR oldwin = me->pr_WindowPtr;
    struct TextFont *topaz = 0;
    static struct TextAttr small = { (STRPTR)"topaz.font", 8, 0, FPF_ROMFONT };
    int rc = RC_FAIL, e = 0;
    (void)argv;
    if (argc > 1) {                     /* only in the Shell */
        FPrintf(Output(), "%s\nThis program has a window and no arguments. For the Shell there is " AA_NAME "CLI.\n", version_tag + 6);
        return RC_FAIL;
    }
    newlist(&lines); newlist(&fresh);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (IntuitionBase && GfxBase && GadToolsBase && (scr = LockPubScreen(0)) != 0) {
        vi = GetVisualInfoA(scr, 0);
        dri = GetScreenDrawInfo(scr);
        menu = CreateMenusA(newmenu, 0);
        if (vi && dri && menu && LayoutMenus(menu, vi, GTMN_NewLookMenus, 1, TAG_END)) {
            set_font(GfxBase->DefaultFont);     /* the system font always has a fixed width */
            packsel = job_fastcpu() ? P_ARCA : P_LZ4;
            e = layout();
            if (!e && (topaz = OpenFont(&small)) != 0) { set_font(topaz); e = layout(); }
        }
        if (win) {
            GT_RefreshWindow(win, 0);
            for (e = 0; e < B_COUNT; e++) DrawBevelBox(win->RPort, bx - 2, by[e] - 1, bw + 4, bh + 2, GT_VisualInfo, (ULONG)vi, GTBB_Recessed, 1, TAG_END);
            SetMenuStrip(win, menu);
            me->pr_WindowPtr = win;     /* "Please insert volume" appears here */
            status("Files: drawer to save or to restore to. Archive: drawer of the backup.");
            rc = RC_OK;
            while (!quit) {
                struct IntuiMessage *m;
                ULONG s = Wait(1UL << win->UserPort->mp_SigBit | SIGBREAKF_CTRL_C);
                if (s & SIGBREAKF_CTRL_C) quit = 1;
                while (!quit && (m = GT_GetIMsg(win->UserPort)) != 0) {
                    ULONG c = m->Class;
                    UWORD code = m->Code;
                    APTR a = m->IAddress;
                    GT_ReplyIMsg(m);
                    switch (c) {
                    case IDCMP_CLOSEWINDOW: quit = 1; break;
                    case IDCMP_REFRESHWINDOW: GT_BeginRefresh(win); GT_EndRefresh(win, TRUE); break;
                    case IDCMP_GADGETUP: gadget(((struct Gadget *)a)->GadgetID, code); break;
                    case IDCMP_VANILLAKEY: key(code); break;
                    case IDCMP_MENUPICK: menupick(code); break;
                    }
                }
            }
            me->pr_WindowPtr = oldwin;
            ClearMenuStrip(win);
            CloseWindow(win);
            win = 0;
        }
        FreeGadgets(gads);
        if (menu) FreeMenus(menu);
        if (dri) FreeScreenDrawInfo(scr, dri);
        if (vi) FreeVisualInfo(vi);
        if (topaz) CloseFont(topaz);
        UnlockPubScreen(0, scr);
    }
    while (lines.lh_Head->ln_Succ) drop(&lines);
    while (fresh.lh_Head->ln_Succ) drop(&fresh);
    if (AslBase) CloseLibrary(AslBase);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
