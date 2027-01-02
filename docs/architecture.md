# Architecture

State: phase 5 (core, PC tools, Amiga program for Shell and window). See also
[PLAN.md](PLAN.md).

## Layers

```text
CLI Amiga   GUI Amiga   CLI PC             src/amiga/, src/host/main.c
      \        |        /
 jobs         backup.c   extract.c (verify, extract, list)
 records      record.c   path.c (path checks, exclusion rules)
 blocks       reader.c   codec.c, lz4.c, arca.c, crc32.c
 segments     segw.c     reader.c
      /                 \
 file system Amiga    file system PC       src/amiga/, src/host/hostfs.c
```

The core (`src/core/`) never calls the operating system. Everything goes through
two tables of functions (`include/amiarca.h`):

- **`aa_fs`:** open and read folders, open/read/write/close files, rename,
  delete, create folders, set metadata, read and create links.
- **`aa_env`:** memory, progress, abort, notes, questions, date, random number
  for the archive ID.

The tests (`tests/memfs.h`) plug in a file system in memory that can fail at any
call.

## Memory and stack

A backup requests everything it needs at the start and nothing later. While
reading, about 100 bytes per segment and one bit per entry are added. If memory
runs out in the middle, the job ends with an error.

Measured in the tests with 64 KB blocks: at most 353 KB (Arca), 296 KB with LZ4 best
and 168 KB with LZ4 fast.

**Stack:** no recursion, no large local variables; all buffers for paths and
names are on the heap. Measured on the emulated 68000 including the test file
system: 1752 bytes for a backup, 684 for a restore. `test_core` fails if it
becomes more than 2000. The Amiga default of 4096 bytes is not enough together
with dos.library and Intuition, and the user cannot be expected to set it: the
Amiga program gets a stack of 16 KB from the vbcc startup code (`__stack`). The
option `STATS` shows how much was really used; at most 2.5 KB in the tests, also
with XPK and PowerPacker.

## Writing

1. Walk the source depth first, apply the rules, put records into the raw block.
   Block full: CRC32, pack, hand over to the segments.
2. One catalog record per entry goes to a temporary file in the target.
3. Append the catalog as blocks, then the end block; close the last segment.
4. Read everything back and check it.
5. Write `backup.sum` under a temporary name and rename it.

Writing never seeks back.

## Reading

Any segment can be the starting point: the program determines the archive ID
from the given file and collects the other segments from its folder. No segment
is needed to read another one. If the header of a segment is destroyed, its
place is recovered from the end block or from the gap it fills exactly.

The reader delivers checked blocks and skips damage. Verify, extract and list
use the same path. Temporary files get a free name (`amiarca.t00` to `t99`) next
to the target and are renamed only when the file is complete. Existing files
with such a name are not touched.

Folder metadata is set when the walk leaves the folder. If only the record of a
folder is lost, the folder is created from the catalog, with date and protection.

Soft links are created last, in a second pass over the catalog. If every segment
is on a disk of its own, links can no longer be reached after changing disks and
are reported as missing; copying the segments into one folder first avoids this.

## Compression methods

A method is one `struct aa_codec`; the rest of the core knows nothing else:

```c
long pack  (src, length, dst, room, work, level, param);
long unpack(src, length, dst, room, work);
```

plus number, name, names of the levels and memory needs.

- **Built in:** store (no method) and LZ4 with the levels *fast* and
  *best*, and Arca with *fast*, *normal* and *best*. Default: Arca fast, on a 68000 LZ4 fast.
- **External:** the main program registers further methods at start with
  `aa_codec_register()`. Up to four at the same time. The core puts a CRC32 in
  front of their data and checks it before `unpack` is called, because old
  packers do not reliably survive damaged input.

External methods on the Amiga (`src/amiga/codecs.c`), each with a number of its own in the format and
independent of the other:

| Number | Library | Setting | Remark |
|---|---|---|---|
| 3 | `xpkmaster.library` | module, such as `NUKE` or `SQSH` | any installed XPK module |
| 4 | `powerpacker.library` | efficiency | direct, without XPK; data is a normal `PP20` file, which `amiarca` unpacks on a PC |

**Plugins** (`src/plugin/plugin.c`, for users [plugins.md](plugins.md)) are method 5, the same code on all systems. Only loading
a file differs: `src/amiga/plugload.c` uses `LoadSeg()`, `src/host/plugload.c` `LoadLibraryW()` or `dlopen()`. The codec has an
additional `struct aa_codec_ext`, which tells the core that blocks must not be stored raw, may grow or include the
catalog, and which gets number, type, archive and CRC of every block. The ID comes from an archive and becomes part of a file name, so
`plugin_id()` lets nothing but letters and digits through. One plugin is loaded at a time. The password is overwritten
at the end of the job.

The libraries are only opened when a backup or an archive needs them
(`aa_codec_loader()`). A missing library is no error: the data blocks concerned are
reported, and the catalog can still be listed. Consequences that
GUI and CLI state when such a method is chosen: the archive cannot be unpacked
on a PC (for now), and the boot disk needs the library too.

Method and setting are stored in the header of **every** segment, and the method
again in every block. `list`, `verify` and `backup.sum` show them.

## Amiga file system layer (`src/amiga/amifs.c`)

A missing or misnamed file is the worst outcome. Nothing is ever cut off
silently.

**Long paths.** The archive allows 2048 bytes and 128 levels. dos.library passes
names to the file system as BCPL strings of at most 255 characters, so a complete
path must not simply be handed to `Lock()` or `Open()`. The layer walks to the
folder with locks and `CurrentDir()`, one part at a time, keeps the last lock, and
only uses the bare name for the actual call. One part at a time, because a single
name of about 220 characters ended up in the wrong folder of `RAM:` (OS 3.2.3).

**Long names.** How long a name may be depends on the file system: 30 characters
on classic OFS/FFS, 106 on long name FFS, 107 on SFS and `RAM:`, 31 on PFS3 unless
set higher. FFS cuts longer names off without an error.

- Before a restore starts, the catalog is compared with the limit of the target.
  The limit is measured with a test file, not guessed from the file system.
- If names do not fit, the user decides before anything is written: cancel, leave
  them out, or restore under shortened unique names with a list of old and new names.
- FFS also cuts names when looking them up: a long name finds an object that has its
  first 30 characters as a name. After every lock on a longer name the real name is
  compared; a cut one counts as not found.
- After creating a file or folder the layer reads back the name. If it differs,
  the object is deleted and an error is returned.
- The same check finds out whether the target stores comments, dates and protection
  bits. FAT does not store all of them; that is reported.
- The archive records the file system of the source. A different target gives a
  note only. What counts is what was measured.
- A backup warns if names are longer than 30 characters, because they do not fit
  every target.

**Protection bits.** All 32 bits are saved and restored unchanged, including
script (`s`), pure (`p`), archive (`a`), hold (`h`) and the group/other bits. For
`r`, `w`, `e`, `d` a *set* bit means *forbidden*.

- Order after closing a file: comment, owner, date, protection last. Otherwise a
  write-protected file would refuse its comment and date.
- Replacing a file: clear its protection first; if that fails or the
  replacement fails, the old file stays with its old bits (tested in the core).
- Files with a forbidden `r` are never skipped quietly. Some file systems refuse to
  open them, FFS only refuses reading. The bit is lifted
  while the file is being read and put back, the archive keeps the original bits.
  With `SKIPPROTECTED` such files are only reported. On PFS3 the folder of such a file gets a new date.
- The `a` bit is set as saved, so other backup programs keep working.

**Files of this run.** An archive from a PC may contain `Readme` and `README`. The second one is
reported, not written over the first. What was written is remembered by name. `fib_DiskKey` is useless
for this: PFS3 puts the address of the lock there, and the next file gets the same one.

## File system layer for PCs

Paths are UTF-8 inside the program; names from the Amiga are converted from
ISO-8859-1. Decomposed accents from macOS are joined.

- **Permissions:** archives made on a PC also store the Unix permissions, so
  executable and read-only files survive. The Amiga ignores this field. A file
  that is read-only on the PC gets the Amiga bits "not writeable, not
  deletable". The other way round, "not writeable" becomes read-only.
- **Names:** on Windows, or with `--windows-names`, forbidden characters and
  names are replaced. A changed name gets a checksum of the original, so
  different names stay different. Every change is reported.
- **Names for the Amiga:** `create` warns about characters outside ISO-8859-1 and
  names longer than 106 characters.
- **Links** are never created on a PC.
- Two archive names that are the same file on the PC (`Readme`, `README`): the
  second one is reported, not written over the first.
- `--metadata` writes protection, date, owner and comment to a text file. A
  folder with a comment has two lines there.

## Assembler

LZ4 pack, LZ4 unpack, CRC32 (`src/amiga/aa_68k.s`) and the four inner loops of Arca
(`src/amiga/arca_68k.s`; `arca.c` checks its structure offsets when compiling). Each has
a C version with identical results that is used on the PC and compared in the
tests.

## Shell and window

`job.c` runs backup, restore, verify and list with all messages. `cli.c` (AmiArcaCLI) and
`gui.c` (AmiArca, the window) are two programs that only supply a `struct ui` with functions for text, progress and
questions. The window uses GadTools and has no task of its own: the core calls
`stopped()` for every block, and this also serves the window.
