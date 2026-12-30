# AmiArca

A small, file-based backup program for AmigaOS (68000, 1 MB RAM) with a
documented, platform-independent archive format, and command line tools for
Windows, macOS and Linux.

> **Status:** the archive core and the PC tools work (phase 3). The Amiga
> program does not exist yet (phase 4).

AmiArca saves an Amiga partition or any folder into an archive made of segment
files (`.arca`) and restores it, including protection bits, file comments and
dates. Damaged archives are read as far as possible: a broken disk only costs
the files that are on it, and any segment is a valid starting point.

```sh
make host
bin/host/amiarca create --segment-size dd MyFolder Backup
bin/host/amiarca list Backup
bin/host/amiarca extract Backup/backup_0003.arca Restored
```

`amiarca --help` lists all options. `amiarca-extract` is the same program
without `create`.

| Document | Contents |
|---|---|
| [docs/archive-format.md](docs/archive-format.md) | archive format, version 1 |
| [docs/architecture.md](docs/architecture.md) | structure of the program, rules for the Amiga part |
| [docs/building.md](docs/building.md) | building and testing |
| [docs/PLAN.md](docs/PLAN.md) | development plan |
| [docs/decisions.md](docs/decisions.md) | decisions and measurements |
| [AmiArca_Claude_Code_Anweisung.md](AmiArca_Claude_Code_Anweisung.md) | original requirements (German) |

## License

Copyright (C) 2026 Ronny Krueger, licensed under the GNU General Public License,
version 3 or (at your option) any later version (`GPL-3.0-or-later`), see
[LICENSE](LICENSE). This program comes without any warranty.
