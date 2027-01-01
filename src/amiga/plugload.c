/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 * Additional permission for plugins of any licence: LICENSE-PLUGINS
 *
 * plugload.c -- loads plugins on an Amiga. ID.aap is a program file whose first segment
 * begins like plugins/aapstart.s says. LoadSeg() is enough, so a plugin needs nothing of what
 * a library has to have.
 */
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "plugload.h"

extern struct ExecBase *SysBase;

static const char *const drawers[] = { "PROGDIR:Plugins", "LIBS:AmiArca" };
#define DRAWERS 2
#define WHERE "not found in PROGDIR:Plugins or LIBS:AmiArca"

/* LIBS:AmiArca need not exist, so there is no requester for it. The disk of the program does: with
 * one drive, the disk of the archive may be in it now, and the system asks for the other one. (With
 * NOASK there are no requesters at all.) 0 = do not look there */
static int look(int i, APTR *old)
{
    struct Process *me = (struct Process *)FindTask(0);
    *old = me->pr_WindowPtr;
    if (!i) return me->pr_HomeDir != 0;         /* 0: a resident program has no drawer */
    me->pr_WindowPtr = (APTR)-1;
    return 1;
}
static void looked(APTR old) { ((struct Process *)FindTask(0))->pr_WindowPtr = old; }
static void place(char *path, int i, const char *id)
{
    strcpy(path, drawers[i]); strcat(path, "/"); strcat(path, id); strcat(path, PLUGIN_EXT);
}

/* does n bytes at p belong to the file? The size of a segment stands in front of it and counts
 * 8 bytes of its own. */
static int inside(BPTR seg, ULONG p, ULONG n)
{
    while (seg) {
        ULONG *s = (ULONG *)BADDR(seg), from = (ULONG)(s + 1), size = s[-1] - 8;
        if (p >= from && p - from < size && size - (p - from) >= n) return 1;
        seg = (BPTR)*s;
    }
    return 0;
}

void *plugload(const char *id, const struct aap_plugin **p, const char **why)
{
    char path[40];
    APTR old;
    BPTR seg = 0;
    ULONG *c;
    int i;
    *why = WHERE;
    for (i = 0; i < DRAWERS && !seg; i++) {
        LONG io = 0;
        if (look(i, &old)) {
            place(path, i, id);
            if (!(seg = LoadSeg((STRPTR)path))) io = IoErr();
        }
        looked(old);
        if (seg) break;
        /* without a drawer Libs, LIBS: is the root of the boot disk, and LIBS:AmiArca our program */
        if (i && io == ERROR_OBJECT_WRONG_TYPE) io = 0;
        if (!i && (io == ERROR_DEVICE_NOT_MOUNTED || io == ERROR_NO_DISK)) *why = "the disk with AmiArca and its plugins is missing";
        else if (io && io != ERROR_OBJECT_NOT_FOUND && io != ERROR_DIR_NOT_FOUND && io != ERROR_DEVICE_NOT_MOUNTED) {
            *why = io == ERROR_NO_FREE_STORE ? "not enough memory" : "cannot be loaded; is it made for the Amiga?";
            break;
        }
    }
    if (!seg) return 0;
    c = (ULONG *)BADDR(seg) + 1;
    if (!inside(seg, (ULONG)c, 12) || c[0] != 0x70FF4E75UL || c[1] != AAP_MAGIC || c[2] & 1 ||
        !inside(seg, c[2], sizeof(struct aap_plugin))) {
        UnLoadSeg(seg);
        *why = "this file is not a plugin for AmiArca";
        return 0;
    }
    *p = (const struct aap_plugin *)c[2];
    return (void *)seg;
}
void plugunload(void *h) { UnLoadSeg((BPTR)h); }

int plugcpu(void)
{
    UWORD f = SysBase->AttnFlags;
    return f & 0x80 ? 60 : f & AFF_68040 ? 40 : f & AFF_68030 ? 30 : f & AFF_68020 ? 20 : 0;
}

int plugfind(void *ctx, void (*show)(void *ctx, const char *id))
{
    struct FileInfoBlock *f = AllocDosObject(DOS_FIB, 0);
    APTR old;
    char id[5], path[40];
    int i, n = 0;
    for (i = 0; f && i < DRAWERS; i++) {
        BPTR l = look(i, &old) ? Lock((STRPTR)drawers[i], ACCESS_READ) : 0, k;
        looked(old);
        if (!l) continue;
        if (Examine(l, f)) while (ExNext(l, f)) {
            char *s = (char *)f->fib_FileName;
            if (f->fib_DirEntryType > 0 || strlen(s) != 8 || !aa_path_equal(s + 4, PLUGIN_EXT, AF_ENC_AMIGA)) continue;
            s[4] = 0;
            if (!plugin_id(id, s)) continue;
            /* the one next to the program is the one that gets loaded */
            if (i && look(0, &old)) {
                place(path, 0, id);
                if ((k = Lock((STRPTR)path, ACCESS_READ)) != 0) { UnLock(k); continue; }
            }
            show(ctx, id); n++;
        }
        UnLock(l);
    }
    if (f) FreeDosObject(DOS_FIB, f);
    return n;
}
