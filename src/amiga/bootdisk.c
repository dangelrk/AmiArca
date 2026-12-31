/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * bootdisk.c -- two helpers of AmiArcaCLI for Make-Bootdisk and its disk:
 * KEYMAP prints the name of the keymap in use or loads one (the disk has neither
 * preferences nor SetKeyboard); SAMEDRIVE tells whether paths are on a drive.
 */
#include <devices/keymap.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/keymap.h>
#include <string.h>
#include "job.h"

struct Library *KeymapBase;

/* p points into one of the hunks? */
static int inside(BPTR seg, const void *p)
{
    for (; seg; seg = *(BPTR *)BADDR(seg)) {
        const UBYTE *b = (const UBYTE *)BADDR(seg);
        ULONG n = ((const ULONG *)b)[-1];           /* size with this and the link */
        if ((const UBYTE *)p >= b + 4 && (const UBYTE *)p < b + n - 4) return 1;
    }
    return 0;
}
static int is_keymap(BPTR seg)
{
    const struct KeyMapNode *n = (const struct KeyMapNode *)((ULONG *)BADDR(seg) + 1);
    const APTR *p = (const APTR *)&n->kn_KeyMap;
    int i;
    if (((ULONG *)BADDR(seg))[-1] < sizeof *n + 8 || !inside(seg, n->kn_Node.ln_Name)) return 0;
    for (i = 0; i < 8; i++) if (!inside(seg, p[i])) return 0;
    return 1;
}

int keymap(const char *file)
{
    struct KeyMapResource *r = OpenResource((STRPTR)"keymap.resource");
    struct KeyMapNode *n;
    int rc = RC_FAIL;
    if (!r || !(KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37))) return rc;
    if (!*file) {
        struct KeyMap *now = AskKeyMapDefault();
        Forbid();
        for (n = (struct KeyMapNode *)r->kr_List.lh_Head; n->kn_Node.ln_Succ; n = (struct KeyMapNode *)n->kn_Node.ln_Succ)
            if (&n->kn_KeyMap == now) break;
        Permit();                       /* keymaps are never removed */
        rc = RC_WARN;                   /* unknown, or the one of the ROM */
        if (n->kn_Node.ln_Succ && n->kn_Node.ln_Name) { FPrintf(Output(), IsInteractive(Output()) ? "%s\n" : "%s", n->kn_Node.ln_Name);     /* a variable has no line feed */ rc = RC_OK; }
    } else {
        BPTR seg = LoadSeg((STRPTR)file);
        if (!seg) PrintFault(IoErr(), (STRPTR)file);
        else if (!is_keymap(seg)) { UnLoadSeg(seg); FPrintf(Output(), "%s is not a keymap\n", file); }
        else {                          /* stays in memory: the system uses it from now on */
            n = (struct KeyMapNode *)((ULONG *)BADDR(seg) + 1);
            Forbid();
            AddHead(&r->kr_List, &n->kn_Node);
            Permit();
            SetKeyMapDefault(&n->kn_KeyMap);
            rc = RC_OK;
        }
    }
    CloseLibrary(KeymapBase);
    return rc;
}

/* SAMEDRIVE DF0: path ...: "same" if one of the paths is on this drive, else
 * "other". No answer means that it could not be found out. */
int same_drive(void)
{
    LONG a[3] = { 0, 0, 0 };
    struct RDArgs *ra = ReadArgs((STRPTR)"COMMAND/A,DRIVE/A,PATH/A/M", a, 0);
    struct DevProc *d;
    int rc = RC_FAIL;
    if (!ra) { PrintFault(IoErr(), 0); return rc; }
    if ((d = GetDeviceProc((STRPTR)a[1], 0)) != 0) {
        char **p = (char **)a[2];
        int same = 0, bad = 0;
        for (; *p; p++) {
            BPTR l = Lock((STRPTR)*p, ACCESS_READ);
            if (!l) { bad = 1; continue; }
            if (((struct FileLock *)BADDR(l))->fl_Task == d->dvp_Port) same = 1;
            UnLock(l);
        }
        FreeDeviceProc(d);
        if (same || !bad) { FPuts(Output(), (STRPTR)(same ? "same" : "other")); rc = RC_OK; }
    }
    FreeArgs(ra);
    return rc;
}
