/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * Minimalprogramm zum Pruefen von Toolchain und Emulator: CRC32-Testwert,
 * OS-Version, CPU und freier Speicher.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

extern struct ExecBase *SysBase;

static ULONG crc32(ULONG c, const UBYTE *p, ULONG n)
{
    int k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c & 1) ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
    }
    return c;
}

int main(void)
{
    ULONG c = ~crc32(0xFFFFFFFFUL, (const UBYTE *)"123456789", 9);
    Printf("AmiArca-Test: CRC32 %08lx (%s)\n", c, c == 0xCBF43926UL ? "ok" : "FALSCH");
    Printf("Exec %ld.%ld, AttnFlags %04lx\n", (LONG)SysBase->LibNode.lib_Version,
           (LONG)SysBase->LibNode.lib_Revision, (ULONG)SysBase->AttnFlags);
    Printf("frei: gesamt %ld, groesster Block %ld\n", AvailMem(MEMF_ANY),
           AvailMem(MEMF_ANY | MEMF_LARGEST));
    return c == 0xCBF43926UL ? RETURN_OK : RETURN_FAIL;
}
