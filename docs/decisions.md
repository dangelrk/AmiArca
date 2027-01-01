# Decisions

All dated 2026-12-30. "Client" is the owner of the project. "Measured" refers to
the appendix.

| No. | Decision | Reason |
|---|---|---|
| E1 | Repository of its own, without AmiCloudCore | that core brings networking, JSON and floating point and targets the 68020 |
| E2 | Kickstart 2.04 or newer | client; GadTools and `ReadArgs()` exist from 2.0 on |
| E3 | Compression can be chosen: store, LZ4 fast, LZ4 best | client; one unpacker for both LZ4 levels |
| E4 | Own LZ4 packer instead of the LZ4 sources | twelve times as fast on the 68000 (52.5 instead of 4.3 KB/s), a few KB instead of 27, same bytes on all platforms. Price: 68.3 instead of 65.3 % archive size |
| E5 | **No Deflate** (client) | 16 to 22 times slower than LZ4 when packing, almost 3 h per 29 MB on the A500; saves zlib, about 70 KB of RAM and much testing |
| E6 | Block size 16/32/64 KB, **default 64 KB** | 1.6 points smaller than 32 KB (best: 2.7), equally fast, costs 64 KB more RAM. LZ4 cannot look back further than 64 KB anyway |
| E7 | CRC32 over the raw data of each block and over each segment, **none** per file | every pass costs time on the 68000; a checksum per file would find nothing more |
| E8 | CRC32 in assembler | 111.5 instead of 39.7 KB/s |
| E9 | No record crosses a block | every intact block can be read on its own; carrying on after errors becomes simple |
| E10 | Archive ID in the block header too | otherwise the search after damage could end up in an archive saved as a file |
| E11 | **LZ4 fast is the default** on a 68000, best is an option, store is possible; from 68020 on and on a PC see E31 | client, measured |
| E12 | No SHA-256 | costs a lot of time on the 68000 and does not protect against tampering without a signature |
| E13 | Interface for further methods | client; see architecture.md |
| E14 | No grouping by file type | gains 0.3 points at most; needs all files sorted in RAM and breaks the folder order |
| E15 | Not "solid" across blocks | no gain over 64 KB blocks with fast packing; one damaged block would make all following ones unreadable |
| E16 | External packers: XPK (method 3) and powerpacker.library directly (method 4) | client; Amiga only, never the default. The catalog is still packed with LZ4, so every system can list the archive |
| E17 | Format version 1 released | client |
| E18 | Method and setting in every segment header | client; any part tells how the archive was packed |
| E19 | Any segment is a starting point; damaged segment headers are recovered | client; a single damaged header would otherwise cost the whole segment, or the whole archive if there is only one |
| E20 | Paths up to 2048 bytes and 128 levels | ten levels with 107 characters each already exceed 1024. Raised on the day of release, before any archive existed |
| E21 | Unix permissions as an optional field | executable and read-only files made on a PC survive a PC restore |
| E22 | Repository in English | client |
| E23 | No GitHub Actions or paid build services | client; built and tested locally |
| E24 | The archive records the DosType of the source; restoring to another file system gives a note, never a refusal | client. What the target can really store is measured, because the type alone does not tell (PFS3 has a variable name length, FAT depends on the handler) |
| E25 | The window counts the files before a backup | client wants progress and speed. Counting only reads folders and makes real percentages possible |
| E26 | The log file is written when a job is done | it may be inside of what is being saved and would change while being read |
| E27 | The checksum file is called `backup.sum`, not `backup.info`; the program never creates a `.info` that is not an icon | client. The Workbench hides `.info` files: after moving an archive the file stayed behind unseen and blocked the next backup |
| E28 | The two LZ4 levels are called fast and best; in the window they are levels of the method LZ4 | client; the usual words.  |
| E29 | The PC program unpacks XPK RAKE, XPK NUKE and PowerPacker | client. RAKE and NUKE were the best methods on the real A1200. Rewritten in C from "ancient" (BSD-2-Clause), about 200 lines; checked with archives from the real machine. SQSH and other modules are named, not unpacked |
| E30 | Method of our own, **Arca**, with the levels fast, normal, best | client. Smaller and faster than RAKE and NUKE, no library, unpacks everywhere. Reviewed independently: every assembler instruction simulated, own decoder in Python (`tools/arca_spec.py`) |
| E31 | **Arca fast is the default** from 68020 on and on a PC; a 68000 keeps LZ4 fast; LZ4 best stays | client. On the A1200 12 points smaller for 14 s more per 5.5 MB; on a 68000 it packs at a third of the speed and needs twice the memory |
| E32 | Read-protected files and `amiarca.cfg` are **always saved**, unless switched off | client. A backup should be complete without knowing an option |
| E33 | **Plugins** as method 5, on the Amiga and on a PC; one kind for everything, whatever it does with the data | client. XPK modules already worked, but only on the Amiga, and XPK stores blocks raw that do not get smaller |
| E34 | On the Amiga a file for `LoadSeg()`, no library | much less to write, no version and open count needed; the same C source as on a PC |
| E35 | A plugin says what it needs (never store raw, catalog too, password); then a **critical feature bit** is set | otherwise an encrypting plugin would leave readable blocks and file names. AmiArca 0.1 rejects such archives. Archives without plugins are unchanged to the byte |
| E36 | Plugins are never loaded from the folder of the archive; passwords never as an argument | an archive must not start programs; arguments are visible to others |
| E37 | Interface and examples under the MIT licence, additional permission of the GPL for plugins | everybody may choose the licence of a plugin; text in [LICENSE-PLUGINS](../LICENSE-PLUGINS) |
| E38 | A plugin learns number, type and archive of every block | otherwise not even a cipher with authentication could notice blocks that were moved from one archive to another. Only the lower half of the archive ID: every block carries it, so it is known even without the segment headers |
| E39 | A password file gives the same password on all systems: UTF-8 becomes ISO-8859-1, UTF-16 and other characters are refused | a password that is silently a different one is only noticed when the data is needed |

## Appendix: compression measurements

**Data:** 1915 files (28.9 MB) from a copy of an OS 3.2.3 system partition; for
timing 384 KB of it, spread evenly. The sample packs almost like the whole (LZ4
68.3 against 66.3 %, Deflate level 1 52.0 against 51.7 %).

**Times:** computing time only, without drives. `make proto` builds the test
(`proto/bench.c`), 32 KB blocks.

### A500, 68000 at 7 MHz, 512 KB chip + 512 KB slow

FS-UAE 3.2.35, model A500, OS 3.2.3. **Emulation, not real hardware.**

| Method | Size | Pack KB/s | Unpack KB/s | Work memory |
|---|---|---|---|---|
| LZ4, original source | 65.3 % | 4.3 | 38.0 | 16 KB |
| LZ4, own C version | 68.3 % | 18.2 | 98.9 | 16 KB |
| **LZ4, own assembler** | **68.3 %** | **52.5** | **135.2** | **16 KB** |
| Deflate 1, 8 KB window | 52.0 % | 2.9 | 22.8 | 70 KB |
| Deflate 1, 16 KB window | 51.6 % | 3.3 | 25.4 | 134 KB |
| Deflate 3, 16 KB window | 51.0 % | 3.0 | 26.3 | 134 KB |
| Deflate 6, 16 KB window | 49.4 % | 2.0 | 27.1 | 134 KB |

CRC32: C 39.7 KB/s, zlib 54.9 KB/s, assembler 111.5 KB/s.

Block size (assembler LZ4): 16 KB 69.7 %, 32 KB 68.3 %, 64 KB 68.1 %, about
52 KB/s each.

### Projection for a whole backup on the A500

**Calculated** from the values above (packing + CRC32 over raw data and segments).
Drive times come on top and have not been measured.

| Setting | Backup | Verify | 28.9 MB system partition |
|---|---|---|---|
| store | 196 MB/h | 196 MB/h | 8 + 8 min |
| LZ4 fast | 103 MB/h | 156 MB/h | 16 + 11 min |
| Deflate 1 | 10 MB/h | 61 MB/h | 2 h 49 min + 27 min |
| Deflate 6 | 7 MB/h | 70 MB/h | 4 h 1 min + 24 min |

### A1200, emulated

Stock: FS-UAE, 68EC020/14 MHz, only 2 MB chip RAM. Accelerator: WinUAE 6.1.0,
68030/50 MHz cycle exact, 32 bit RAM (`tools/emu030.sh`). Both OS 3.2.3. KB/s.

| Method | Size | Pack 020 | Unpack 020 | Pack 030 | Unpack 030 |
|---|---|---|---|---|---|
| **LZ4, own assembler** | **68.3 %** | **155** | **386** | **878** | **2294** |
| LZ4, own C version | 68.3 % | 58 | 343 | 341 | 1723 |
| Deflate 1, 8 KB window | 52.0 % | 7.0 | 79 | 45 | 463 |
| Deflate 1, 32 KB window | 51.3 % | 8.6 | 94 | 55 | 554 |
| Deflate 6, 32 KB window | 48.7 % | 5.3 | 101 | 35 | 597 |

CRC32 in assembler: 371 (020) and 2064 KB/s (030).

Projection for 28.9 MB, backup + verify, without drives:

| Setting | Stock A1200 | A1200 68030/50 |
|---|---|---|
| store | 5 min | 1 min |
| **LZ4 fast** | **9 min** | **1.5 min** |
| Deflate 1, 32 KB window | 64 min | 10 min |
| Deflate 6, 32 KB window | 97 min | 15 min |

**Accuracy** (`proto/calib.c`, loops with known cycle counts): the emulated 68030
needs 4.1 instead of 6 cycles for `dbra` and just under 24 instead of 28 for
`mulu.w`, so it is up to 1.5 times too fast. The emulated 68EC020 is rather too slow
for `dbra` (8.3 instead of 6) and correct for `mulu.w`. The ratios between the
methods are reliable, the times only approximate. No measurement on real hardware
yet.

### LZ4 best

Own packer in C (`aa_lz4_pack_hc`), 64 KB blocks, all positions are chained before
packing. Size over all 28.9 MB on the Mac; speed in the emulator with
`proto/bench_hc.c` and a sample of 384 KB (A500: 128 KB).

| Search depth | Size | 68030/50 | A1200 (68EC020/14) | A500 |
|---|---|---|---|---|
| fast level (assembler) | 64.5 % | 853 KB/s | 154 KB/s | 64 KB/s |
| 1 | 61.4 % | 131 KB/s | 21 KB/s | 5 KB/s |
| 4 | 58.0 % | 117 KB/s | 19 KB/s | 5 KB/s |
| **8 (used)** | **57.3 %** | **108 KB/s** | **17 KB/s** | **4 KB/s** |
| 16 | 56.9 % | 101 KB/s | - | - |

Additional memory for packing: 128 KB. Unpacking is equally fast. Packing 28.9 MB:
68030/50 about 4.4 minutes instead of 0.6, stock A1200 about 28 instead of 3, A500
about 2 hours instead of 7 minutes. Assembler has not been tried for this level.

For comparison, the official LZ4-HC on the Mac with 64 KB blocks: level 2 59.1 %,
level 3 56.7 %, level 9 56.2 %.

### Free memory

A500 with 1 MB, OS 3.2.3, without Workbench: 938 KB free after booting, largest
block 514 KB. With the test program loaded (77 KB, all methods) and 32 KB of stack,
815 KB remain. Not measured with Workbench running.

### Grouping, block size and "solid"

All 28.9 MB, calculated on the Mac, including estimated record headers (hence
slightly different values). Size in percent of the original. "Solid": 32 KB blocks
that may refer to the previous 64 KB.

| Order | own 32 KB | own 64 KB | LZ4 64 KB | LZ4 256 KB | LZ4 solid | HC3 32 KB | HC3 64 KB | HC3 256 KB | HC3 solid |
|---|---|---|---|---|---|---|---|---|---|
| folder | 66.9 | **65.3** | 62.6 | 63.3 | 62.7 | 59.6 | **56.9** | 53.8 | 52.8 |
| type within folder | 66.8 | 65.1 | 62.4 | 63.2 | 62.6 | 59.5 | 56.8 | 53.8 | 52.8 |
| type overall | 66.8 | 65.0 | 62.4 | 63.1 | 62.5 | 59.5 | 56.8 | 53.7 | 52.7 |
| type and name overall | 66.7 | 65.3 | 62.5 | 63.1 | 62.6 | 59.4 | 57.1 | 54.3 | 53.4 |

76 % of the data are executables; in folder order, similar files are mostly next to
each other already.

### Real hardware: A1200, ACA1234 (68030/50 MHz), CF

Reported by the client on 2026-12-31 from the window of version 0.1. System partition
to another partition: 3941 files, 347 drawers, 75209538 bytes, one segment. Whole run with
reading and writing, so slower than the computing times above. Source on `aca1234.device`
(accelerator), target on `scsi.device` (IDE on the mainboard). Times from the log file: saving and testing together.

| Level | Archive | Size | Saving | Testing | Together |
|---|---|---|---|---|---|
| fast | 47249659 | 62.8 % | about 175 KB/s | 418 KB/s | 10:39 |
| best | 41822426 | 55.6 % | 59 KB/s | 434 KB/s | 23:30 |

The same machine and drives, only `C:` (168 files, 5588235 bytes, nearly all of them programs).
Saving is calculated from the total time and the speed of testing.

| Method | Archive | Size | Saving | Testing | Together |
|---|---|---|---|---|---|
| LZ4 fast | 3899464 | 69.8 % | about 175 KB/s | 397 KB/s | 0:45 |
| LZ4 best | 3576153 | 64.0 % | about 55 KB/s | 404 KB/s | 1:53 |
| XPK NUKE, level Auto | 3258307 | 58.3 % | about 51 KB/s | 403 KB/s | 2:00 |
| PowerPacker, level 4 | 3442571 | 61.6 % | about 9 KB/s | 345 KB/s | 10:07 |
| XPK SQSH, level Auto | 3414052 | 61.1 % | about 9 KB/s | 296 KB/s | 10:44 |
| XPK RAKE, level Auto | 3285253 | 58.8 % | about 82 KB/s | 408 KB/s | 1:20 |
| Arca fast | 3227122 | 57.7 % | about 125 KB/s | 355 KB/s | 0:59 |
| Arca normal | 3111810 | 55.7 % | about 98 KB/s | 355 KB/s | 1:11 |
| Arca best | 2969390 | 53.1 % | about 86 KB/s | 305 KB/s | 1:21 |

### A method of our own: first look (2026-12-31)

`proto/lab.c` on the host, blocks of 64 KB. Exact sums of code lengths and tables, but no real
packer yet, so **no speed**. As a check it also calculates LZ4: 69.7 and 63.9 % for `C:`, the real
archives have 69.8 and 64.0 %. All with "repeat" (the last distance costs next to nothing).

| Search | Codes | `C:` of the A1200 | OS 3.2.3, 28.9 MB |
|---|---|---|---|
| one try, like LZ4 fast | fixed | 60.5 % | 55.8 % |
| one try | Huffman for lengths and distances | 57.8 % | 52.9 % |
| one try | Huffman for everything | 54.9 % | 50.4 % |
| 4 tries | fixed | 58.0 % | 52.5 % |
| 4 tries | Huffman for lengths and distances | 55.5 % | 49.8 % |
| 8 tries, lazy | Huffman for everything | 52.1 % | 46.6 % |
| for comparison | LZ4 fast / best | 69.8 / 64.0 % | 65.8 / 57.9 % |
| for comparison | XPK RAKE / NUKE | 58.8 / 58.3 % | not measured |

### Arca (2026-12-31)

14 blocks of `C:` (917504 bytes), computing time only, KB/s. The packed data is identical on both
machines and on the Mac.

| Method | Size | A1200, 68030/50: pack | unpack | emulated 68030/50: pack | unpack |
|---|---|---|---|---|---|
| LZ4 fast | 70.1 % | 724 | 1984 | 939 | 2403 |
| LZ4 best | 64.1 % | 74 | 1895 | 104 | 2292 |
| XPK NUKE | 59.1 % | 65 | 1464 | 108 | 2348 |
| XPK RAKE | 59.2 % | 91 | 1391 | 178 | 2168 |
| Arca fast | 57.6 % | 252 | 771 | 314 | 829 |
| Arca normal | 55.8 % | 164 | 751 | 249 | 808 |
| Arca best | 53.8 % | 143 | 581 | 212 | 660 |

Emulated A500 (128 KB, another sample): Arca packs 20, 16 and 13 KB/s and unpacks 61, 60 and 45;
LZ4 fast 57 and 131, LZ4 best 5 and 128. All of `C:`: 57.5, 55.5 and 52.9 %; OS 3.2.3: 52.6, 50.0 and 47.9 %.
