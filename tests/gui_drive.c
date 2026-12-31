/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * gui_drive.c -- operates the AmiArca window through input.device. Commands
 * from a file, one per line:
 *   open            wait for the window        click N     gadget with ID N
 *   type TEXT       keys, \n = Return          button N    N-th button of a requester
 *   idle            wait until the job is done shot FILE   save the screen
 *   close           close gadget               wait N      ticks
 *   at X Y          click in the active window
 *   clear           empty the string gadget    asl-cancel  close the file requester
 *   mem TEXT        free memory to the output
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuitionbase.h>
#include <proto/wb.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/keymap.h>
#include <stdlib.h>
#include <string.h>

struct IntuitionBase *IntuitionBase; struct GfxBase *GfxBase; struct Library *KeymapBase;
unsigned long __stack = 20000;
static struct IOStdReq *io;

static void event(int class, int code, int qual, int x, int y)
{
    struct InputEvent e;
    memset(&e, 0, sizeof e);
    e.ie_Class = class; e.ie_Code = code; e.ie_Qualifier = qual; e.ie_X = x; e.ie_Y = y;
    io->io_Command = IND_WRITEEVENT; io->io_Data = &e; io->io_Length = sizeof e; io->io_Flags = 0;
    DoIO((struct IORequest *)io);
    Delay(3);
}
static void click(struct Window *w, int x, int y)
{
    struct IEPointerPixel p;
    struct InputEvent e;
    WindowToFront(w); ActivateWindow(w); Delay(10);
    memset(&e, 0, sizeof e);
    p.iepp_Screen = w->WScreen; p.iepp_Position.X = w->LeftEdge + x; p.iepp_Position.Y = w->TopEdge + y;
    e.ie_Class = IECLASS_NEWPOINTERPOS; e.ie_SubClass = IESUBCLASS_PIXEL; e.ie_EventAddress = &p;
    io->io_Command = IND_WRITEEVENT; io->io_Data = &e; io->io_Length = sizeof e;
    DoIO((struct IORequest *)io);
    Delay(5);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}
static struct Window *find(int req)     /* the window, or a requester called the same */
{
    struct Screen *s;
    struct Window *w;
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        for (w = s->FirstWindow; w; w = w->NextWindow)
            if (w->Title && !strncmp((char *)w->Title, "AmiArca", 7) && (w->Title[7] == 0) == req) return w;
    return 0;
}
static struct Window *await(int req)
{
    int i;
    struct Window *w;
    for (i = 0; i < 1500; i++, Delay(10)) if ((w = find(req)) != 0) { Delay(20); return find(req); }
    return 0;
}
static struct Gadget *gadget(struct Window *w, int id)
{
    struct Gadget *g;
    for (g = w->FirstGadget; g; g = g->NextGadget) if (!(g->GadgetType & GTYP_SYSGADGET) && g->GadgetID == id) return g;
    return 0;
}
static int shot(const char *name)
{
    struct Screen *s = IntuitionBase->FirstScreen;
    struct RastPort t = s->RastPort;
    int wide = (s->Width + 15) >> 4 << 1, y, i;
    UBYTE *line = AllocMem(s->Width + 32, MEMF_ANY), pal[24];
    BPTR f = Open((STRPTR)name, MODE_NEWFILE);
    t.Layer = 0;
    t.BitMap = AllocBitMap(wide * 8, 1, s->RastPort.BitMap->Depth, 0, 0);
    if (!f || !line || !t.BitMap) return 1;
    FPrintf(f, "%ld %ld\n", (LONG)s->Width, (LONG)s->Height);
    for (i = 0; i < (int)s->ViewPort.ColorMap->Count && i < 256; i++) { ULONG c = GetRGB4(s->ViewPort.ColorMap, i); FPrintf(f, "%ld ", c); }
    FPuts(f, (STRPTR)"\n");
    { struct RastPort r = s->RastPort; r.Layer = 0; (void)pal;
      for (y = 0; y < s->Height; y++) { ReadPixelLine8(&r, 0, y, s->Width, line, &t); FWrite(f, line, s->Width, 1); } }
    FreeBitMap(t.BitMap); FreeMem(line, s->Width + 32);
    Close(f);
    return 0;
}
int main(int argc, char **argv)
{
    BPTR f = argc > 1 ? Open((STRPTR)argv[1], MODE_OLDFILE) : 0;
    static char l[300];
    struct MsgPort *p;
    int bad = 0;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    p = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(p, sizeof *io);
    if (!f || !KeymapBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) return 20;
    while (!bad && FGets(f, (STRPTR)l, sizeof l - 1)) {
        char *a = strchr(l, ' ');
        struct Window *w = 0;
        struct Gadget *g;
        l[strlen(l) - 1] = 0;
        if (a) *a++ = 0; else a = l + strlen(l);
        FPrintf(Output(), "%s %s\n", l, a); Flush(Output());
        if (!strcmp(l, "wait")) Delay(atoi(a));
        else if (!strcmp(l, "mem")) { FPrintf(Output(), "%s %ld\n", a, AvailMem(MEMF_ANY)); }
        else if (!strcmp(l, "shot")) bad = shot(a);
        else if (!strcmp(l, "drawer")) {    /* opens a drawer on the Workbench, OS 3.5 and later */
            struct Library *WorkbenchBase = OpenLibrary((STRPTR)"workbench.library", 44);
            static struct TagItem none[] = {{TAG_DONE, 0}};
            bad = !WorkbenchBase || !OpenWorkbenchObjectA((STRPTR)a, none);
            if (WorkbenchBase) CloseLibrary(WorkbenchBase);
        }
        else if (!strcmp(l, "clear")) {     /* right Amiga X empties a string gadget */
            event(IECLASS_RAWKEY, 0x32, IEQUALIFIER_RCOMMAND, 0, 0);
            event(IECLASS_RAWKEY, 0x32 | IECODE_UP_PREFIX, IEQUALIFIER_RCOMMAND, 0, 0);
        } else if (!strcmp(l, "asl-cancel")) {
            struct Window *x = IntuitionBase->ActiveWindow;
            if (!x || x == find(0)) bad = 1; else { click(x, 8, 5); Delay(50); }
        }
        else if (!strcmp(l, "at")) {        /* at X Y: click in the active window; negative = from the right, bottom */
            struct Window *x = IntuitionBase->ActiveWindow;
            char *b = strchr(a, ' ');
            int px = atoi(a), py = b ? atoi(b + 1) : 0;
            if (!x || !b) bad = 1;
            else click(x, px < 0 ? x->Width + px : px, py < 0 ? x->Height + py : py);
        }
        else if (!strcmp(l, "open")) bad = !await(0);
        else if (!strcmp(l, "button")) {
            int n = atoi(a);
            if (!(w = await(1))) bad = 1;
            else {
                for (g = w->FirstGadget; g; g = g->NextGadget) if (!(g->GadgetType & GTYP_SYSGADGET) && !--n) break;
                if (!g) bad = 1;
                else click(w, g->LeftEdge + g->Width / 2, g->TopEdge + g->Height / 2);
                Delay(20);
            }
        } else if (strcmp(l, "type") && !(w = find(0))) bad = 1;
        else if (!strcmp(l, "click")) {
            if (!(g = gadget(w, atoi(a)))) bad = 1;
            else click(w, g->LeftEdge + g->Width / 2, g->TopEdge + g->Height / 2);
        } else if (!strcmp(l, "close")) click(w, 8, 5);
        else if (!strcmp(l, "idle")) {
            int i;
            Delay(25);
            for (i = 0; i < 3000 && !(gadget(w, 16)->Flags & GFLG_DISABLED); i++) Delay(10);
            bad = i == 3000;
            Delay(20);
        } else if (!strcmp(l, "type")) {
            for (; *a; a++) {
                char c = *a;
                static UWORD kw[4];     /* even address: the ROM writes words, a 68000 needs that */
                UBYTE *k = (UBYTE *)kw;
                if (c == '\\' && a[1] == 'n') { c = '\r'; a++; }
                if (MapANSI((STRPTR)&c, 1, (STRPTR)k, 4, 0) != 1) { bad = 1; break; }
                event(IECLASS_RAWKEY, k[0], k[1], 0, 0);
                event(IECLASS_RAWKEY, k[0] | IECODE_UP_PREFIX, k[1], 0, 0);
            }
        } else bad = 1;
        if (bad) FPrintf(Output(), "FAILED: %s %s\n", l, a);
    }
    if (!bad) FPuts(Output(), (STRPTR)"driver ok\n");
    CloseDevice((struct IORequest *)io);
    return bad ? 20 : 0;
}
