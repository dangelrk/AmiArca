/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * calib.c -- Rechen- und Speichertempo einer (emulierten) Maschine, zum
 * Vergleich mit echter Hardware.
 */
#include <stdio.h>
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/timer.h>
void loop_dbra(long), loop_mulu(long), loop_read(void *, long), loop_write(void *, long);
struct Device *TimerBase;
static struct timerequest tr;
extern struct ExecBase *SysBase;
int main(void)
{
    struct EClockVal a, b; unsigned long hz, i, t; void *m; int k;
    static const ULONG typ[2] = { MEMF_FAST, MEMF_CHIP };
    if (OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
    hz = ReadEClock(&a);
    printf("AttnFlags %04x, CACR %08lx\n", SysBase->AttnFlags, (unsigned long)CacheControl(0, 0));
#define T(x) ReadEClock(&a); for (i = 0; i < 10; i++) x; ReadEClock(&b); t = b.ev_lo - a.ev_lo; if (!t) t = 1
    T(loop_dbra(49999));
    printf("dbra: %lu ns je Durchlauf\n", (unsigned long)(t * 1000000000ULL / hz / 500000));
    T(loop_mulu(4999));
    printf("4 x mulu.w + move + dbra: %lu ns je Durchlauf\n", (unsigned long)(t * 1000000000ULL / hz / 50000));
    for (k = 0; k < 2; k++) {
        m = AllocMem(65536, typ[k]);
        if (!m) { printf("%s-RAM: keins\n", k ? "Chip" : "Fast"); continue; }
        printf("%s-RAM bei %p: ", k ? "Chip" : "Fast", m);
        T(loop_read(m, 4095)); printf("lesen %lu KB/s, ", (unsigned long)(640ULL * hz / t));
        T(loop_write(m, 4095)); printf("schreiben %lu KB/s\n", (unsigned long)(640ULL * hz / t));
        FreeMem(m, 65536);
    }
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
