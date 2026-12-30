# AmiArca on the Amiga

`AmiArca` runs on every 68000 or better, `AmiArca.020` is for the 68020 and up.
Both need Kickstart 2.04 and about 310 KB of free memory at most (180 KB for `FAST`
or restoring), plus the program itself. The stack need not be set.

An archive is a drawer with segment files. `ARCHIVE` is this drawer or any one of
the files in it.

## BACKUP source target

| Option | Meaning |
|---|---|
| `PACK STORE`, `FAST`, `THOROUGH` | no compression, LZ4 fast (default), LZ4 smaller but slow |
| `PACK PP [LEVEL 0-4]` | powerpacker.library V35 or newer; default 2 |
| `PACK NUKE [LEVEL 1-100]` | any XPK module by its four letters; needs xpkmaster.library |
| `SEGSIZE` | bytes, `k`, `m`, or `dd` (880 KB disk), `720`, `1440` (PC disks); default `100m` |
| `BLOCKSIZE 16`, `32`, `64` | KB; smaller saves memory, default 64 |
| `EXCLUDE pattern ...` | leave out, syntax as in `.gitignore` |
| `CONFIG file` | exclusion file instead of `amiarca.cfg` in the source |
| `INCLUDECONFIG` | also save `amiarca.cfg` |
| `SHORTNAMES` | segments named `ARCA0001.ACA` |
| `FORCEREAD` | lift the read protection of a file while reading it |
| `NOVERIFY` | do not read the archive back |

Archives made with `PP` or an XPK module can only be unpacked on an Amiga that has
the library. A PC can still list them.

## RESTORE archive target [path ...]

Without paths, everything is restored. The target need not be empty:

- Nothing is deleted. Files that are not in the archive stay.
- For existing files the program asks. `OVERWRITE` replaces them, `SKIP` keeps
  them. If nobody can be asked (`NOASK`, output to a file), they are kept.
- A file is replaced only when the new one is complete.

| Option | Meaning |
|---|---|
| `KEEPDAMAGED` | keep the readable parts of damaged files as `NAME.damaged` |
| `LONGNAMES SHORTEN`, `SKIP`, `STOP` | if the target cannot store long names; default: ask |

Shortened names contain a checksum (`A rather lon~9C23F111.txt`) and are listed.

## VERIFY archive, LIST archive

`VERIFY` reads everything and checks it. `LIST` shows the contents.

## For all commands

`REPORT file` also writes all messages to a file, `NOASK` never asks and suppresses
system requesters, `QUIET` shows no progress, `STATS` shows memory and stack used.
Ctrl-C stops; an unfinished archive is deleted.

Return codes: 0 ok, 5 warnings, 10 damaged or incomplete, 20 failed.

## Tested file systems

In the emulator with OS 3.2.3: OFS and FFS with 30 characters (`DOS\0`, `1`, `3`,
`5`), long name FFS (`DOS\7`), `RAM:`, PFS3 (pfs3aio), SFS, and FAT with the
CrossDOS of OS 3.2. FAT stores neither comments nor all protection bits. Not yet
tested: real hardware, Kickstart 2.04 to 3.1.
