# AmiArca on the Amiga

The manual for users is [dist/AmiArca.guide](../dist/AmiArca.guide) (AmigaGuide), in German
[dist/AmiArca_deutsch.guide](../dist/AmiArca_deutsch.guide). Keep both in step.

There are two programs with the same core: `AmiArca` has a window, `AmiArcaCLI` is for
the Shell and needs neither `icon.library` nor `workbench.library`. Both run on every
68000 or better, the versions ending in `.020` are for the 68020 and up. They need Kickstart 2.04 and about 370 KB of free memory at most (310 KB for `BEST`, 180 KB for `FAST`
or restoring), plus the program itself. The stack need not be set.

An archive is a drawer with segment files. `ARCHIVE` is this drawer or any one of
the files in it.

## The window

Double-click the icon of `AmiArca`. It fits on 640 x 200
with 4 colours. *Files* is the drawer to save or to restore to, *Archive* the drawer
of the backup. The `...` buttons need `asl.library`; without it, type the paths.

- *Exclude*: patterns separated by spaces, `"in quotes"` if they contain spaces.
- *Pack*: for *XPK* and *Plugin*, *Name* is the module or plugin; the `...` button next to it lists the installed ones. If there is only one plugin, its name is filled in.
- *Parts*: size of the segment files. *Test after*: read the archive back.
- Underlined letters are keys. *Stop*, Esc or the close gadget stop a job, at the
  latest after the current block (some seconds with *LZ4 best* on a 68000).
- While working, the window shows percent, KB per second, time, time left, the number
  of problems and the current file. Before a backup it counts the files for this.
- All problems are listed (the oldest lines are dropped if memory gets short, with a
  note). They are also appended to `AmiArca.log` in the drawer of
  the program (menu *Options*), and can be saved with *Project/Save messages*.
- Menu *Options*: read protected files too, save `amiarca.cfg` too (both on), 8.3 names, keep
  damaged files.

## The boot disk

For restoring a system partition, or if the hard disk does not start any more. Boot
from the disk (Kickstart 2.04 or newer) and AmiArca opens. Partitions that the
Kickstart mounts by itself are available. File systems that need a mount list, such
as FAT, are not.

There are two ways to get one:

- **`AmiArca-Boot.adf`**, ready to use and free of files of AmigaOS. It holds only
  both programs and a start script; everything else comes from the Kickstart ROM. Paths have
  to be typed, the keyboard is American, and the clock is not read. Plugins have to be copied to its drawer `Plugins`.
- **`Make-Bootdisk`**, a script for the Installer. Start it by its icon in the running
  system. It formats a disk and adds the file requester, the keymap *you* use, the
  clock and a few commands, on request also PowerPacker and XPK, and the plugins of AmiArca if there are any. With a 68020 or
  better it asks which version of AmiArca to take; on the disk the programs are always called
  `AmiArca` and `AmiArcaCLI`. Extras that are not installed are marked in the list. Files of AmigaOS that are missing in
  the system it asks for by the name of the system disk, or leaves out. Such a disk
  needs about 220 KB more memory with AmigaOS 3.2. **It contains files of your AmigaOS:
  do not pass it on.**

`AmiArcaCLI KEYMAP` prints the name of the keymap in use, `AmiArcaCLI KEYMAP file` loads
one. The boot disk uses this.
`AmiArcaCLI SAMEDRIVE DF0: path ...` prints `same` or `other`; `Make-Bootdisk` uses it so
that it never formats the disk of the running system.

The disk may be removed once the program runs, unless something is loaded later, such
as the file requester or a plugin. Without it only the log file is missing.

## AmiArcaCLI BACKUP source target

| Option | Meaning |
|---|---|
| `PACK STORE`, `FAST`, `BEST` | no compression, LZ4 fast (default on a 68000), LZ4 smaller but slow |
| `PACK ARCA [LEVEL 1-3]` | our own method, much smaller than `BEST` and faster: 1 fast (default from 68020 on), 2 normal, 3 best |
| `PACK PP [LEVEL 0-4]` | powerpacker.library V35 or newer; default 2 |
| `PACK NUKE [LEVEL 1-100]` | any XPK module by its four letters; needs xpkmaster.library |
| `PLUGIN id [LEVEL n]` | a [plugin](plugins.md) instead of `PACK`; levels from 1 |
| `SEGSIZE` | bytes, `k`, `m`, or `dd` (880 KB disk), `720`, `1440` (PC disks); default `100m` |
| `BLOCKSIZE 16`, `32`, `64` | KB; smaller saves memory, default 64 |
| `EXCLUDE pattern ...` | leave out; like a simple `.gitignore`: `*`, `?`, `/`, `!`, no `**` or `[a-z]`. In the Shell `*` is the escape character inside quotes: write `EXCLUDE *.bak` or `EXCLUDE "My file**"` |
| `CONFIG file` | exclusion file instead of `amiarca.cfg` in the source |
| `EXCLUDECONFIG` | do not save `amiarca.cfg` itself |
| `SHORTNAMES` | segments named `ARCA0001.ACA` |
| `SKIPPROTECTED` | leave out and report read-protected files; otherwise the protection is lifted while the file is read |
| `NOVERIFY` | do not read the archive back |

On an Amiga, archives made with `PP` or an XPK module need the library for unpacking.
On a PC, `amiarca` unpacks `PP`, `RAKE` and `NUKE`; it can only list the ones made with other modules.

## AmiArcaCLI RESTORE archive target [path ...]

Without paths, everything is restored. A path that is not in the archive is reported. The target need not be empty:

- Nothing is deleted. Files that are not in the archive stay.
- For existing files the program asks. `OVERWRITE` replaces them, `SKIP` keeps
  them. If nobody can be asked (`NOASK`, output to a file), they are kept.
- A file is replaced only when the new one is complete.

| Option | Meaning |
|---|---|
| `KEEPDAMAGED` | keep the readable parts of damaged files as `NAME.damaged` |
| `LONGNAMES SHORTEN`, `SKIP`, `STOP` | if the target cannot store long names; default: ask |

Shortened names contain a checksum (`A rather lon~9C23F111.txt`) and are listed.

## AmiArcaCLI VERIFY archive, LIST archive, PLUGINS

`VERIFY` reads everything and checks it. `LIST` shows the contents. `PLUGINS` lists the installed [plugins](plugins.md).

## For all commands

`REPORT file` also writes all messages to a file, `NOASK` never asks and suppresses
system requesters, `QUIET` shows no version line and no progress, `STATS` shows memory and stack used.
`PASSFILE file` takes the password for a plugin from the first line of the file (UTF-8 or ISO-8859-1); otherwise AmiArca asks for it.
Ctrl-C stops; an unfinished archive is deleted.

Return codes: 0 ok, 5 warnings, 10 damaged or incomplete, 20 failed.

## Limits

- An assign to several drawers (`LIBS:` for example): only the first one is saved,
  with a warning.
- A hard link to a drawer in the target is followed, the system does not tell it apart.
- If a name fits but not with `.info` added, only the icon gets a shortened name.

## Tested file systems

In the emulator with OS 3.2.3: OFS and FFS with 30 characters (`DOS\0`, `1`, `3`,
`5`), long name FFS (`DOS\7`), `RAM:`, PFS3 (pfs3aio), SFS, and FAT with the
CrossDOS of OS 3.2. FAT stores neither comments nor all protection bits. Not yet
tested: real hardware, Kickstart 2.04 to 3.1.
