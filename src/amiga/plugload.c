/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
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

/* a missing drawer or volume is no reason for a requester */
static APTR quiet(APTR w)
{
    struct Process *me = (struct Process *)FindTask(0);
    APTR old = me->pr_WindowPtr;
    me->pr_WindowPtr = w;
    return old;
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
    APTR old = quiet((APTR)-1);
    BPTR seg = 0;
    ULONG *c;
    int i;
    *why = "not found";
    for (i = 0; i < DRAWERS && !seg; i++) {
        LONG io;
        strcpy(path, drawers[i]); strcat(path, "/"); strcat(path, id); strcat(path, PLUGIN_EXT);
        if ((seg = LoadSeg((STRPTR)path)) != 0) break;
        io = IoErr();
        if (io && io != ERROR_OBJECT_NOT_FOUND && io != ERROR_DIR_NOT_FOUND && io != ERROR_DEVICE_NOT_MOUNTED) {
            *why = io == ERROR_NO_FREE_STORE ? "not enough memory" : "cannot be loaded; is it made for the Amiga?";
            break;
        }
    }
    quiet(old);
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
    APTR old = quiet((APTR)-1);
    char id[5];
    int i, n = 0;
    for (i = 0; f && i < DRAWERS; i++) {
        BPTR l = Lock((STRPTR)drawers[i], ACCESS_READ);
        if (!l) continue;
        if (Examine(l, f)) while (ExNext(l, f)) {
            char *s = (char *)f->fib_FileName;
            if (f->fib_DirEntryType > 0 || strlen(s) != 8 || !aa_path_equal(s + 4, PLUGIN_EXT, AF_ENC_AMIGA)) continue;
            s[4] = 0;
            if (plugin_id(id, s)) { show(ctx, id); n++; }
        }
        UnLock(l);
    }
    quiet(old);
    if (f) FreeDosObject(DOS_FIB, f);
    return n;
}
