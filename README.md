# AmiArca

A small, file-based backup program for AmigaOS (68000, 1 MB RAM) with a
documented, platform-independent archive format, and command line tools for
Windows, macOS and Linux.

> **Status:** the Amiga program works in the Shell and with a window (phase 5), so
> far tested in emulators only. The PC tools are tested on macOS and Windows. They have
> not been built or tested on Linux yet.

AmiArca saves an Amiga partition or any folder into an archive made of segment
files (`.arca`) and restores it, including protection bits, file comments and
dates. Damaged archives are read as far as possible: a broken disk only costs
the files that are on it, and any segment is a valid starting point.

```sh
make host
bin/host/amiarca create --segment-size dd MyFolder Backup
bin/host/amiarca list Backup
bin/host/amiarca extract Backup/backup_0001.arca Restored
```

On the Amiga (Kickstart 2.04 or newer; built by `make amiga`) there are two programs with
the same core: `AmiArca` opens a window, `AmiArcaCLI` is for the Shell:

```text
AmiArcaCLI BACKUP Work: Backup:Work SEGSIZE dd
AmiArcaCLI LIST Backup:Work
AmiArcaCLI RESTORE Backup:Work Work:Restored
```

[docs/amiga.md](docs/amiga.md) explains the options. On a PC, `amiarca --help` lists them. `amiarca-extract` is the same program
without `create`.

| Document | Contents |
|---|---|
| [dist/AmiArca.guide](dist/AmiArca.guide) | manual for the Amiga (AmigaGuide) |
| [dist/AmiArca_deutsch.guide](dist/AmiArca_deutsch.guide) | the same in German |
| [website](website/README.md) | draft of the web page, not published |
| [docs/archive-format.md](docs/archive-format.md) | archive format, version 1 |
| [docs/architecture.md](docs/architecture.md) | structure of the program, rules for the Amiga part |
| [docs/building.md](docs/building.md) | building and testing |
| [docs/PLAN.md](docs/PLAN.md) | development plan |
| [docs/decisions.md](docs/decisions.md) | decisions and measurements |
| [AmiArca_Claude_Code_Anweisung.md](AmiArca_Claude_Code_Anweisung.md) | original requirements (German) |

## License

Copyright (C) 2026 Ronny Krueger, licensed under the GNU General Public License,
version 3 (GPLv3), see
[LICENSE](LICENSE). This program comes without any warranty.

The unpackers for XPK and PowerPacker in the PC program are based on
[ancient](https://github.com/temisu/ancient), Copyright (c) 2017-2026 Teemu Suutari, BSD 2-Clause
License; its text is in [src/host/unxpk.c](src/host/unxpk.c).
