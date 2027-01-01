# AmiArca archive format

**Format version 1**, released on 2026-12-31. Changes that a reader of this
version would not understand need a new version number (section 12).

## 1. Basic rules

- All numbers are unsigned and **big endian**: `u8`, `u16`, `u32`, `u64`. There
  are no padding bytes except where stated.
- Reserved fields are written as 0; readers ignore them.
- **CRC32** is the one of ZIP, gzip and PNG: polynomial `0xEDB88320` (reflected),
  start value and final XOR `0xFFFFFFFF`. Check value for `"123456789"`:
  `0xCBF43926`.
- "Position" always means a byte in the **block stream**, starting at 0.
- Numbers in the tables are decimal unless they start with `0x`.

## 2. Structure

```text
records (folder, file, content ...)
  -> blocks: 1..block size bytes raw, packed one by one
    -> block stream: data blocks, catalog blocks, end block in a row
      -> segments: header + piece of the block stream + footer
```

1. A **block** may cross segment limits, the end block may not.
2. A **record** never crosses a block limit. If it does not fit, the block is
   closed early; large files are spread over many content records. So every block
   begins with a record, and every intact block can be read without its
   neighbours.
3. No segment is needed to read another one. A reader can start with any of them.

## 3. Segment

A file made of header (64 bytes), payload and footer (16 bytes). The whole file
including header and footer is never larger than the chosen segment size.

### Header

| At | Type | Field |
|---|---|---|
| 0 | 8 bytes | magic `AmiArca` and `0x1A` |
| 8 | u16 | format version = 1 |
| 10 | u16 | header length = 64 |
| 12 | u32 | critical features; unknown bit: reject the archive. Bit 0: data of a plugin that stores blocks longer than they were or packs the catalog, see 4b |
| 16 | u32 | optional features; unknown bit: ignore |
| 20 | u64 | archive ID, the same in all segments, not 0 |
| 28 | u32 | segment number, from 1 |
| 32 | u64 | position of the first payload byte |
| 40 | u32 | distance from the start of the payload to the first block header that begins in this segment. `0xFFFFFFFF` or a value not below the payload length = none |
| 44 | u32 | block size: 16384, 32768 or 65536 |
| 48 | u32 | chosen segment size |
| 52 | u32 | methods in use: bit n = method n may occur |
| 56 | u32 | setting of the method, see below |
| 60 | u32 | CRC32 of bytes 0-59 |

**Compression in the header:** the fields at 52 and 56 tell in every segment how
the archive was packed. The setting is the level for method 1 (0 fast, 1
best), method 2 (0 fast, 1 normal, 2 best) and method 4 (efficiency), and four ASCII characters for method 3 (XPK
module, such as `NUKE`) and method 5 (ID of the plugin). If no method above 0 is in use, it is 0. If several methods are in use, the setting
belongs to the one with the highest number: next to methods 3 and 4 there is
method 1 for the catalog. The setting is for display only; a reader does not need it for unpacking.

### Footer (the last 16 bytes of the file)

| At | Type | Field |
|---|---|---|
| 0 | 4 bytes | magic `AAsf` |
| 4 | u32 | length of the payload |
| 8 | u32 | bit 0: last segment; other bits 0 |
| 12 | u32 | CRC32 of the whole file without these last 4 bytes |

File size = 64 + payload + 16. Segments may be shorter than the chosen size. Only
the position in the header decides where a segment belongs; without gaps,
position + payload length = position of the next one.

**File names** have no meaning for reading. Usual are `backup_0001.arca` and, on
request, `ARCA0001.ACA`; from 10000 on the number grows to five digits (not for
8.3 names, which end at 9999).

## 4. Block

Header (32 bytes), then the stored data.

| At | Type | Field |
|---|---|---|
| 0 | 4 bytes | magic `AAbk` |
| 4 | u8 | kind: 1 data, 2 catalog, 3 end; unknown from 128: skip, else reject |
| 5 | u8 | method, see below |
| 6 | u16 | features = 0; else reject |
| 8 | u32 | running number over all blocks, from 0 |
| 12 | u32 | raw length, 1 to block size |
| 16 | u32 | stored length, 1 to raw length; with method 5 up to raw length + 256 |
| 20 | u32 | low 32 bits of the archive ID |
| 24 | u32 | CRC32 of the **raw data** |
| 28 | u32 | CRC32 of bytes 0-27 |

The archive ID in the block header keeps the search after damage from ending up in
the blocks of an AmiArca archive that was itself *saved* as a file.

| Method | Meaning | Readable on |
|---|---|---|
| 0 | stored, stored length = raw length | everywhere |
| 1 | one block in LZ4 block format, without LZ4 frame and without reference to earlier blocks | everywhere |
| 2 | Arca, see section 4a | everywhere |
| 3 | XPK | Amiga with `xpkmaster.library` and the same module; `amiarca` on a PC for `RAKE` and `NUKE` |
| 4 | PowerPacker | Amiga with `powerpacker.library`; `amiarca` on a PC |
| 5 | plugin, see section 4b | wherever the plugin is installed |
| 6-31 | free | - |

- **Methods 3 and 4** store a `u32` CRC32 of all following stored bytes first. It
  **must** be checked before unpacking, because these packers do not reliably
  survive damaged data.
  - Method 3: then a complete XPK stream (`XPKF`) for this one block. It names
    the module itself.
  - Method 4: then a complete PowerPacker file (`PP20`), not encrypted.
- If packing does not make a block smaller, method 0 **must** be used (exception: section 4b). All methods
  may occur mixed in one archive.
- Unpacking must give exactly the raw length, and the CRC32 must match.
- **Every reader must support methods 0, 1 and 2 and all block sizes.**

### 4a. Method 2, Arca

LZ77 with Huffman codes. A block consists of one or more *parts*, one after the other, up to the end
of the stored data. All numbers are big endian.

| Size | Field |
|---|---|
| u16 | bits 0-14: number of sequences, 0 to 4096; bit 15: the literals have Huffman codes |
| u16 | length of the bit stream in words of 16 bits |
| u16 | *tail*: literals after the last sequence |
| 51 | code lengths of three alphabets with 34 entries each, 4 bits per entry, high half first: number of literals, copy length, distance |
| u8 | 0. Any other value marks a later extension: the block is intact, but needs a newer program |
| 128 | only with bit 15: code lengths of the 256 literals, 4 bits each |
| | bit stream |
| | only without bit 15: all literals of the part, then one byte 0 if their number is odd |

**Codes** are canonical: shorter ones first, those of the same length in the order of the
symbols; the first code is all zeros. Length 0 = the symbol does not occur. At most 8 bits in the three alphabets, 11 for literals.
The set of codes must be complete, with two exceptions: a single symbol has length 1 and takes one
bit, and an alphabet that is not used has only zeros. Symbols 32 and 33 are not allowed.

**Bit stream:** words of 16 bits, highest bit first. After the last code there are 17 to 32
bits of 0; they are required, because the unpacker reads ahead.

**Values** of the three alphabets: symbol *s* below 4 is the value itself. Otherwise
*x = s / 2 - 1* extra bits follow the code (highest first), and the value is *((2 | (s & 1)) << x) + extra bits*.

**A sequence:** the number of literals; these literals (from the bit stream with bit 15, else the
next ones after it); then the copy length minus 2; then the distance. Distance 0 means the same one as in
the sequence before, also across parts; at the start of the block that is 1. The copy is taken from the output
*distance* bytes back, byte by byte, so it may overlap itself. The tail follows after all sequences.

A reader must check that no distance goes back beyond the start of the block, that the output does
not exceed the raw length, and that nothing is read beyond the stored data. The longest copy is 65537, a block has at most 65536 bytes.

The level (0 fast, 1 normal, 2 best) only changes how the packer searches; *best* uses bit 15.

### 4b. Method 5, plugins

| At | Type | Field |
|---|---|---|
| 0 | u32 | CRC32 of all following stored bytes, **must** be checked before unpacking |
| 4 | 4 bytes | ID of the plugin, `A-Z` and `0-9` only; anything else: treat the block as damaged |
| 8 | u16 | version of the plugin's data |
| 10 | u16 | 0; anything else: treat the block as damaged |
| 12 | bytes | data of the plugin |

What the plugin does is not part of this format; see [plugins.md](plugins.md). A reader without it treats
the blocks like those of any unknown method.

A plugin may ask for two things. If it does, bit 0 of the critical features is set in every segment, so that
older readers reject the archive with a clear message:

- **Always:** no data block is stored with method 0, and a block may be longer than before.
- **Catalog:** the catalog blocks are made with method 5, too, not with method 1 (method 0 if they do not get
  smaller and *always* is not wanted).

The CRC32 of the raw data in the block header may be replaced by the plugin, for example with 0. After
unpacking, the plugin supplies the right value, and the result is checked against that one. The end block always has method 0.
The plugin also gets the number and the type of the block and the lower half of the archive ID, all from the block header, and may
make the data depend on them.

Without these wishes bit 0 stays 0: a reader that knows only methods 0 to 2 can then list the archive.

**Further methods** can get a number later without changing the rest of the
format. A reader that does not know one can tell from the segment header, treats
the blocks concerned like damaged ones and unpacks everything else. For every new
method: blocks stay independent of each other, the raw length stays at most
64 KB, and the memory needed for unpacking is stated here.

## 5. Records in data blocks

Every record has a header of 12 bytes:

| At | Type | Field |
|---|---|---|
| 0 | u8 | `0xAA` |
| 1 | u8 | kind of record; unknown from 128: skip, else reject |
| 2 | u16 | reserved |
| 4 | u32 | entry number: 0 for archive information, else counting from 1 |
| 8 | u32 | length of the record without this header |

### Record 1: archive information

First record of the archive, exactly once. Contents: extra fields (see below), all
optional: program name and version, source path and file system (information only) and date.

### Record 2: entry

| At | Type | Field |
|---|---|---|
| 0 | u8 | 1 file, 2 folder, 3 soft link |
| 1 | u8 | encoding of the path: 0 Amiga bytes, 1 UTF-8 (NFC) |
| 2 | u16 | length of the path |
| 4 | u32 | protection bits as in `fib_Protection`, unchanged |
| 8 | u32 | date: days since 1978-01-01 |
| 12 | u32 | minutes since midnight |
| 16 | u32 | ticks (1/50 s) within the minute |
| 20 | u64 | expected size; 0 for folders and links |
| 28 | bytes | path, then extra fields up to the end of the record |

In the protection bits, a set bit 0-3 (`d`, `e`, `w`, `r`) means *forbidden*, a set
bit 4-7 (`a`, `p`, `s`, `h`) means *set*.

The date is local time without a time zone, as usual on the Amiga. "Amiga bytes"
are the unchanged bytes of the file system; they are displayed as ISO-8859-1.

Entries come depth first: the folder, then everything in it, with no other
entries in between. The source folder itself is not stored. Empty folders are
normal folders without contents. No content or end record follows a folder or a
soft link.

### Record 3: content

| At | Type | Field |
|---|---|---|
| 0 | u64 | offset in the file |
| 8 | bytes | 1 or more bytes of data |

The records of a file follow each other in ascending order without gaps. If one is
missing because of damage, the offset of the next one shows the gap.

### Record 4: end of a file

Present for empty files too.

| At | Type | Field |
|---|---|---|
| 0 | u64 | size actually stored |
| 8 | u32 | status: 0 fine, 1 changed while being read, 2 read error (incomplete), 3 not readable (no contents) |

A file is complete only if the entry, all content records without a gap and the
end record with the matching size are present. There is no checksum per file,
because every byte is already covered by the CRC32 of the raw data.

### Extra fields

`u16` ID, `u16` length, data. If bit 15 of the ID is set and the field is unknown,
it is skipped; otherwise the entry is reported as not readable.

| ID | Contents |
|---|---|
| 0x0001 | target path of a soft link (required for kind 3); encoding as given in the entry: AmigaDOS syntax with 0, Unix syntax (`/`, `..`) with 1 |
| 0x8001 | comment, Amiga bytes without a zero byte |
| 0x8002 | owner: u16 UID, u16 GID |
| 0x8003 | Unix permissions: u16, lower 9 bits only; from PCs only |
| 0x8010 | program name and version, ASCII |
| 0x8011 | source path, Amiga bytes or UTF-8; UTF-8 if valid as such, else ISO-8859-1 |
| 0x8012 | start of the backup: three u32 as in the entry |
| 0x8013 | file system of the source: u32 DosType, such as `DOS\3`, `PFS\3`; information only |

## 6. Catalog blocks

They follow the data blocks. For every entry they hold one record of kind 16, in
the same order and with the same entry number. If the data blocks use an external
method (3, 4 or 5), the catalog is packed with LZ4, so that every reader can
list the archive. Exception: a plugin that wants the catalog, section 4b.

| At | Type | Field |
|---|---|---|
| 0 | u64 | position of the header of the block in which the entry begins |
| 8 | u32 | offset of the entry record in the raw data |
| 12 | u32 | status as in the end record; 0 for folders and links |
| 16 | u64 | stored size |
| 24 | u32 | protection bits |
| 28 | 3 x u32 | date |
| 40 | u8 | kind |
| 41 | u8 | encoding |
| 42 | u16 | length of the path |
| 44 | bytes | path |

The catalog serves for listing, for restoring single files and for naming lost
files. If it contradicts the data blocks, the data blocks count.

## 7. End block

Last block, kind 3, method 0, raw length 64. It lies completely in one segment,
directly before its footer. If there is not enough room (96 bytes), the segment is
closed early and a new one begun.

| At | Type | Field |
|---|---|---|
| 0 | u64 | position of the first catalog block |
| 8 | u64 | length of all catalog blocks with headers |
| 16 | u32 | number of catalog blocks |
| 20 | u32 | number of data blocks |
| 24 | u32 | number of entries |
| 28 | u32 | number of segments |
| 32 | u64 | total length of the block stream including the end block |
| 40 | u64 | sum of the stored file sizes |
| 48 | u32 | number of entries that were not or not completely saved |
| 52 | 3 x u32 | end of the backup (date) |

The reader finds it through the footer: flag "last segment", then 96 bytes before
the footer.

## 8. `backup.sum`

ASCII text file next to the segments, line end `0x0A`. It is created only after the
finished archive has been verified. It is not needed for reading the archive.

```text
AmiArca-Info 1
id=0123456789ABCDEF
program=AmiArca 0.1
date=2026-12-30 18:00:00
compression=lz4 fast
entries=1915
errors=0
segments=2
segment=1 840000 1A2B3C4D backup_0001.arca
segment=2 311204 5E6F7081 backup_0002.arca
crc=90ABCDEF
```

For each segment: number, file size, CRC32 from the footer, name. `crc` is the
CRC32 of all preceding bytes of the file. Unknown lines are ignored.

| Finding | Meaning |
|---|---|
| no end block | incomplete, but what is there can be unpacked |
| end block, no matching `backup.sum` | completely written, no proof of verification |
| `backup.sum` with the same ID | complete and verified after writing |

## 9. Limits

Readers check them **before** they request memory or follow a length.

| Item | Maximum |
|---|---|
| raw length of a block | block size of the archive, never above 65536 |
| record except content, with header | 4096 |
| path | 2048 bytes |
| part of a path | 255 bytes (Amiga: 107) |
| depth | 128 levels |
| comment | 255 bytes (Amiga: 79) |
| target path of a link | 1024 bytes |
| segment size | 1024 to 2147483647 |
| segments | 65535 |
| entries | 4294967294 |

If the target system cannot store something (length of a name, file size), the
program says so; it never cuts anything off silently.

## 10. Paths and security

Paths are relative, the separator is `/`, with no `/` at the end. A reader **must**
reject entries whose path

- is empty, begins or ends with `/` or contains `//`,
- has a part `.` or `..`,
- contains a zero byte, `:` or a control character (0-31, 127).

Before writing, a reader checks that no link and no file is in the way in the
target, so nothing can be written through a link. It creates soft links last, and
not at all on PCs.

Under AmigaDOS a leading `/` and `//` mean "parent folder", and `:` separates
volumes. On Windows `\` and the characters and names forbidden there are replaced
as well.

Checksums protect against defects, not against deliberate changes.

## 11. Reading damaged archives

1. Recognize segments by their header, sort them by archive ID and number. Report
   foreign and duplicate ones. Any segment of the archive will do as a start.
2. If the header of a segment is damaged but its footer is fine, its place can be
   recovered: for the last segment from the end block (total length minus
   payload length), for any other one if it fills the gap between its neighbours
   exactly. Its blocks are checked on their own anyway.
3. Read the block stream in order. If the CRC32 of a block header is correct, its
   length can be trusted too: after damaged **data**, continue right behind the
   block.
4. After a damaged **block header** or a missing segment, search byte by byte for
   the magic `AAbk` from the next known position. A hit counts only with the
   correct header CRC32 and archive ID. The distance in the segment header names
   the first block of a segment directly.
5. In the next intact block a record begins at once. Content records of a file
   whose entry was lost are assigned through entry number and catalog, otherwise
   dropped.
6. Entries of the catalog that did not appear are missing and are reported by
   name.

A damaged block therefore costs only the files that lie wholly or partly in it; a
missing segment costs those whose blocks it touches.

## 12. Versions

- A reader rejects unknown format versions and unknown critical features with a
  clear message.
- Extensions that old readers can safely ignore get IDs in the optional range and
  no new version.
- Every change with a new version needs new golden archives; the old ones stay in
  the tests.

## 13. Example

An empty folder `Empty` and the file `Hello` (13 bytes, comment `Grüße`),
uncompressed, block size 65536, date 2026-12-30 18:00. Made with
`python3 tools/arca_spec.py example`.

```text
0000  41 6D 69 41 72 63 61 1A 00 01 00 40 00 00 00 00  AmiArca....@....
0010  00 00 00 00 01 23 45 67 89 AB CD EF 00 00 00 01  .....#Eg........
0020  00 00 00 00 00 00 00 00 00 00 00 00 00 01 00 00  ................
0030  00 0C D1 40 00 00 00 01 00 00 00 00 04 EE 0C D0  ...@............
0040  41 41 62 6B 01 00 00 00 00 00 00 00 00 00 00 A8  AAbk............
0050  00 00 00 A8 89 AB CD EF 9E F1 F6 F9 9A 4F 2E 72  .............O.r
0060  AA 01 00 00 00 00 00 00 00 00 00 00 AA 02 00 00  ................
0070  00 00 00 01 00 00 00 21 02 00 00 05 00 00 00 00  .......!........
0080  00 00 45 E7 00 00 04 38 00 00 00 00 00 00 00 00  ..E....8........
0090  00 00 00 00 45 6D 70 74 79 AA 02 00 00 00 00 00  ....Empty.......
00A0  02 00 00 00 2A 01 00 00 05 00 00 00 00 00 00 45  ....*..........E
00B0  E7 00 00 04 38 00 00 00 00 00 00 00 00 00 00 00  ....8...........
00C0  0D 48 65 6C 6C 6F 80 01 00 05 47 72 FC DF 65 AA  .Hello....Gr..e.
00D0  03 00 00 00 00 00 02 00 00 00 15 00 00 00 00 00  ................
00E0  00 00 00 48 65 6C 6C 6F 20 41 6D 69 67 61 21 0A  ...Hello Amiga!.
00F0  AA 04 00 00 00 00 00 02 00 00 00 0C 00 00 00 00  ................
0100  00 00 00 0D 00 00 00 00 41 41 62 6B 02 00 00 00  ........AAbk....
0110  00 00 00 01 00 00 00 7A 00 00 00 7A 89 AB CD EF  .......z...z....
0120  ED F7 C5 DC 74 D2 40 3C AA 10 00 00 00 00 00 01  ....t.@<........
0130  00 00 00 31 00 00 00 00 00 00 00 00 00 00 00 0C  ...1............
0140  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
0150  00 00 45 E7 00 00 04 38 00 00 00 00 02 00 00 05  ..E....8........
0160  45 6D 70 74 79 AA 10 00 00 00 00 00 02 00 00 00  Empty...........
0170  31 00 00 00 00 00 00 00 00 00 00 00 39 00 00 00  1...........9...
0180  00 00 00 00 00 00 00 00 0D 00 00 00 00 00 00 45  ...............E
0190  E7 00 00 04 38 00 00 00 00 01 00 00 05 48 65 6C  ....8........Hel
01A0  6C 6F 41 41 62 6B 03 00 00 00 00 00 00 02 00 00  loAAbk..........
01B0  00 40 00 00 00 40 89 AB CD EF D5 CD 7B 96 D0 78  .@...@......{..x
01C0  24 6A 00 00 00 00 00 00 00 C8 00 00 00 00 00 00  $j..............
01D0  00 9A 00 00 00 01 00 00 00 01 00 00 00 02 00 00  ................
01E0  00 01 00 00 00 00 00 00 01 C2 00 00 00 00 00 00  ................
01F0  00 0D 00 00 00 00 00 00 45 E7 00 00 04 38 00 00  ........E....8..
0200  00 00 41 41 73 66 00 00 01 C2 00 00 00 01 C5 EB  ..AAsf..........
0210  8D 78                                            .x
```

| At | Contents |
|---|---|
| 0000 | segment header: ID `0123456789ABCDEF`, segment 1, position 0, first block at 0 |
| 0040 | block header: data, method 0, block 0, 168 bytes |
| 0060 | record 1 (archive information, empty), then entry 1 `Empty` and entry 2 `Hello` |
| 00CF | record 3: content from offset 0; then record 4: size 13, status 0 |
| 0108 | block header: catalog, block 1, 122 bytes, two catalog records |
| 01A2 | end block |
| 0202 | segment footer: 450 bytes of payload, last segment |

`tools/arca_spec.py` is an executable version of this specification.
`python3 tools/arca_spec.py selftest` checks round trips with all block sizes and
many segment sizes, and missing, swapped and damaged segments.
