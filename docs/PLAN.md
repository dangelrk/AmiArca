# AmiArca development plan

As of 2027-01-02. Based on the [requirements](../AmiArca_Claude_Code_Anweisung.md)
(German). Details are in [archive-format.md](archive-format.md),
[architecture.md](architecture.md) and [decisions.md](decisions.md).

| Phase | State |
|---|---|
| 1 Specification and feasibility | done; measured on a real A1200/030, see decisions.md |
| 2 Portable core | done |
| 3 PC tools | done on macOS and Windows; Linux not built yet |
| 4 Amiga CLI | done in the emulator; real hardware and Kickstart 2.04 to 3.1 open |
| 5 Amiga GUI | done in the emulator; backup and test after it work on a real A1200/030, restoring there is open |
| 6 Compatibility and release | version 0.1 released on 2026-12-31, 0.2 (plugins) on 2027-01-01, 0.3 (restoring on PFS3, boot disk) on 2027-01-02; saving, restoring and the boot disk work on a real A500 with PiStorm; open: A500 with 68000, Kickstart 2.04 to 3.1, Linux |

## 1. Target machines

| Machine | Role |
|---|---|
| A1200, 68030/50 MHz, 128 MB RAM | **main use.** Must be quick; practical test from phase 4 on |
| A500, 68000/7 MHz, 1 MB RAM | **lower limit.** Must work reasonably; emulator only for now |
| A500 with ACA500+, possibly 68020 accelerator | later hardware test |
| A500 with PiStorm | later hardware test, fast CPU |

Toolchain: vbcc 0.9h, vasm 2.0f, vlink 0.18a, NDK 3.2. Emulators: FS-UAE (A500,
stock A1200), WinUAE (68030). There is no Kickstart 2.0 ROM here, so 2.04 cannot be
tested yet. Two Amiga programs are planned: 68000 (runs everywhere) and 68020+;
68040/68060 only if it gives a measurable advantage.

## 2. Behaviour

### Damage

**An error in the archive does not stop the restore. This is the normal behaviour,
not an option.** If a segment is missing or a block damaged, the reader continues
with the next readable block.

- Damaged files are not created. Existing files in the target stay untouched.
- Option "keep damaged" (not the default): readable parts are stored at their
  correct position under their own name plus `.damaged`, gaps filled with zeros.
- Missing segment: GUI and interactive CLI ask first (other folder, retry, skip).
- In the end there is a list of missing and damaged files, on request as a text
  file. The result is then never "success".
- Only these end the job: target full or not writable, not enough memory, unknown
  format version, abort by the user.

### Other cases

| Case | Behaviour |
|---|---|
| target inside the source | the target folder is left out and this is reported |
| target already holds an archive | refused |
| soft links | stored as links, not followed |
| hard links | links to files are saved as normal files; links to folders are skipped and reported (danger of endless loops) |
| file locked or not readable | report, continue, result "with warnings" |
| exit codes of the CLI | 0 success, 5 warnings, 10 damaged or incomplete, 20 failed |
| file exists | ask, skip or replace; skip if nobody can be asked |
| replacing | write to a temporary name, check, move the old file aside, rename the new one, delete the old one; back on error |
| names too long for the target | detected before writing, never cut off; see architecture.md |
| names on a PC | what Windows cannot store is replaced uniquely and reported |
| names from a PC on the Amiga | UTF-8 to ISO-8859-1; what cannot be shown is replaced uniquely and reported; `create` already warns |
| settings of the program | `AmiArca.prefs` next to the program; only on explicit saving |
| restore of the running system partition | warning; the manual recommends the boot disk |

### Segment sizes

| Preset | Segment size | Limit of the medium |
|---|---|---|
| Amiga 880 KB (`dd`) | 840,000 | 844,728 (OFS), 886,272 (FFS) |
| PC 720 KB | 720,000 | 730,112 (FAT12) |
| PC 1.44 MB | 1,440,000 | 1,457,664 (FAT12) |

Larger sizes and free input as well. The limits are calculated and still have to be
checked on real disks. Segments are called `backup_0001.arca`; 8.3 names
only as an option.

### Exclusion file `amiarca.cfg`

Plain text, one rule per line, a subset of the `.gitignore` syntax (no `**`, no `[a-z]`).

- **Place:** `amiarca.cfg` in the root of the source, or any file given by
  parameter. A file given explicitly is used **instead of** the one in the root.
  Rules from the command line or GUI are added. The file in use is shown.
- **Rules:** `*`, `?`, `/` at the start (only from the root), `/` at the end (only
  folders), `#` for comments, empty lines, `!` includes again, `\` escapes. The last
  matching rule wins. As in Git, nothing can be included again from an excluded
  folder. Files in subfolders are not evaluated.
- **Upper and lower case** are the same, as in AmigaDOS (on a PC for ASCII only).
- **Encoding:** ASCII; ISO-8859-1 or, on a PC, also UTF-8 for other characters.
  Line ends of Amiga and Windows are both accepted.
- `amiarca.cfg` itself is saved, too, unless excluded.

```text
# example
*.bak
/T/
Cache/
!important.bak
```

## 3. Phases

Each phase ends with a build, tests, updated documentation and a commit.

### Phase 1 - specification and feasibility (done)

Compiler, emulators, compression measurements, format. Open: comparison on real
hardware.

### Phase 2 - portable core (done)

Tests: `make test` on the Mac with sanitizers, `make emu-test` on the emulated
A500. They cover round trips with all methods and sizes, identical bytes on all
platforms, missing and damaged segments, every single segment as the only one and
with a destroyed header, a failure at every single system call, forged archives,
long paths, protection bits, stack use, and the exchange with an independent
reader in Python.

### Phase 3 - PC tools (done on macOS and Windows)

`amiarca` with `list`, `verify`, `extract`, `create`, and `amiarca-extract` without
`create`. `make host-test` covers real files, damage, hostile paths, links,
permissions and Windows names. On Windows (MinGW-w64, Windows 11) it also covers
long paths, device names, junctions, locked files and questions in a real console.
**Linux has never been built or tested**; instructions are in [building.md](building.md).
Until then the requirement
"all three platforms" stays open.

### Phase 4 - Amiga CLI (done in the emulator)

`AmiArca` with BACKUP, RESTORE, VERIFY and LIST, see [amiga.md](amiga.md). Store,
LZ4 fast and best, XPK modules and powerpacker.library.

Tests: `make emu-fs` (file system layer on OFS, FFS, long name FFS, `RAM:` and a host
folder; PFS3 and SFS by hand), `make emu-cli` (25 calls per CPU version with return
codes, exchange with the PC program in both directions, long names, damage).

Found by these tests and fixed: FFS allows opening a read-protected file and only
refuses reading; `RAM:` puts objects into the wrong folder if a single name is very
long; long name FFS cuts the 107th character off silently.

Open: real hardware, Kickstart 2.04 to 3.1, memory with the Workbench running, segment
size limits on real floppy disks.

### Phase 5 - GUI (done in the emulator)

One GadTools window for backup, restore, verify and list on 640 x 200 with 4 colours:
progress in percent, speed, time left, list of problems, log file, stop at any block.
Tests: `make emu-gui` operates the window with mouse and keyboard events on an A500
with 1 MB and saves screenshots.

A review of the whole program after phase 4 led to these fixes, all with tests: names
cut by FFS on lookup, success reported although a part of the catalog or metadata was
missing, archives with a damaged header and external compression, old file names lost
when replacing failed twice; on Windows long and network paths and errors while
listing folders (long paths are part of `make host-test`, a network share was tested by hand).

### Phase 6 - compatibility and release

Boot disk without Workbench (done, `make emu-boot`; Kickstart 3.2 in the emulator), hardware tests on A1200/030 (required) and on both
A500 (as soon as possible), manual with boot disk instructions, compatibility table
that strictly separates emulator and hardware tests, release packages.

### Plugins (January 2027)

Interface, core, PC programs and both Amiga programs are written and tested: core and PC programs on Windows and macOS,
the Amiga programs in the emulator with `make emu-cli` and `make emu-gui`, in both directions with the PC.
**Not tested yet:** changing disks with one drive (the plugin is on the boot disk, the archive in the drive),
`make emu-make-bootdisk` with plugins, real hardware, Linux.

## 4. Open points and risks

| Point | State |
|---|---|
| acceptable duration on the A500 | open, see the table in decisions.md |
| OS versions and RAM of the two A500 | open until phase 6 |
| 1 MB with Workbench running | open |
| no real A500 with 7 MHz and 1 MB | cycle exact emulation, marked as such |
| Kickstart 2.04 cannot be tested | "untested" until a ROM or machine is available |
| vbcc compiles something wrongly | same core tests on host and emulator |
