# AmiArca

A small, file-based backup program for AmigaOS (68000, 1 MB RAM) with a
documented, platform-independent archive format, and command line tools for
Windows, macOS and Linux.

> **Status:** version 0.3. Saving and checking are tested on a real A1200
> with 68030 and AmigaOS 3.2; saving, restoring and the boot disk on a real A500 with PiStorm
> (version 0.2, PFS3). The A500 with 68000 and 1 MB is tested in emulators only.
> Kickstart 2.04 to 3.1 is untested. The PC tools are tested on macOS and Windows, not
> on Linux yet. Plugins are new and only tested in emulators and on macOS and Windows.

> **No guarantee for your data.** Nobody guarantees that a backup is complete, that it can
> be restored, or that no data is lost. You use AmiArca at your own risk. The author gives no
> warranty and accepts no liability whatsoever, neither for lost or damaged data nor for any other damage. Never let it be your only
> backup: keep a second one made with another program, and try to restore before you
> delete or format anything.

**Download:** [Releases](https://github.com/dangelrk/AmiArca/releases) or
[Aminet](https://aminet.net/package/disk/bakup/AmiArca) (`disk/bakup/AmiArca.lha`), manual in
German: [planet-rk.de](https://planet-rk.de/ami/amiarca.html).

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

Compression or encryption of your own can be added with [plugins](docs/plugins.md), on the Amiga and on a PC,
without compiling AmiArca.

[docs/amiga.md](docs/amiga.md) explains the options. On a PC, `amiarca --help` lists them. `amiarca-extract` is the same program
without `create`.

| Document | Contents |
|---|---|
| [dist/AmiArca.guide](dist/AmiArca.guide) | manual for the Amiga (AmigaGuide) |
| [dist/AmiArca_deutsch.guide](dist/AmiArca_deutsch.guide) | the same in German |
| [website](website/README.md) | web page (German) |
| [docs/archive-format.md](docs/archive-format.md) | archive format, version 1 |
| [docs/plugins.md](docs/plugins.md) | using and writing plugins |
| [docs/architecture.md](docs/architecture.md) | structure of the program, rules for the Amiga part |
| [docs/building.md](docs/building.md) | building and testing |
| [docs/PLAN.md](docs/PLAN.md) | development plan |
| [docs/decisions.md](docs/decisions.md) | decisions and measurements |
| [AmiArca_Claude_Code_Anweisung.md](AmiArca_Claude_Code_Anweisung.md) | original requirements (German) |

## License

Copyright (C) 2026 Ronny Krueger, licensed under the GNU General Public License,
version 3 (GPLv3), see
[LICENSE](LICENSE), with an additional permission for plugins, [LICENSE-PLUGINS](LICENSE-PLUGINS). The interface and the examples
for plugins are under the MIT licence. This program comes without any warranty, also for the safety of your data.

The unpackers for XPK and PowerPacker in the PC program are based on
[ancient](https://github.com/temisu/ancient), Copyright (c) 2017-2026 Teemu Suutari, BSD 2-Clause
License; its text is in [src/host/unxpk.c](src/host/unxpk.c).
