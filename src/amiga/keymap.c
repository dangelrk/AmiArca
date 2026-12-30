/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * keymap.c -- AmiArca KEYMAP: name of the keymap in use, or load one. For the
 * boot disk, which has neither preferences nor SetKeyboard.
 */
#include <devices/keymap.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/keymap.h>
#include <string.h>
#include "job.h"

struct Library *KeymapBase;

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
