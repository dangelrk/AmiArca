# Plugins

A plugin is a small file that AmiArca loads when a backup or an archive needs it. It turns a block
of up to 64 KB into other bytes and back. What it does with them is its own business: pack,
encrypt, anything. AmiArca need not be compiled again. The idea is the one of XPK, but it also
works on a PC, and a plugin may make blocks longer or ask for a password.

> **A plugin runs with all rights of the program.** Only use plugins from people you trust. On an
> Amiga, a faulty one can crash the machine.

> **Without the plugin, the data cannot be unpacked.** Keep the plugin files for all your systems
> next to the backup (not *in* it), and put them on the boot disk.

## Using plugins

The file is called `ID.aap`; the ID has four characters, A-Z and 0-9. The files for the Amiga and for
Windows, macOS and Linux are different ones, the archives are the same.

| | Amiga | PC |
|---|---|---|
| Where the files are | drawer `Plugins` next to the program, then `LIBS:AmiArca` | folder `plugins` next to the program, or `--plugin-dir FOLDER` |
| List them | `AmiArcaCLI PLUGINS` | `amiarca plugins` |
| Backup | `AmiArcaCLI BACKUP Work: Backup:Work PLUGIN RLE1` | `amiarca create --plugin RLE1 Folder Backup` |
| Level, from 1 | `LEVEL n` | `--level n` |
| Password from the first line of a file | `PASSFILE file` | `--password-file FILE` |

In the window, choose *Plugin* under *Pack*. If one plugin is installed, its name is filled in; if there are several, a list
opens (with the key K: press M for the list).

**To restore, verify or list, nothing has to be chosen:** the archive says which plugin it needs. It only has to be installed.

AmiArca looks next to the program that is running. If you copied `AmiArcaCLI` to `C:`, put the plugins into `LIBS:AmiArca`, where
the window finds them, too. Plugins from the Internet are blocked by macOS at first:
`xattr -d com.apple.quarantine plugins/*.aap`, if you trust the author.

Plugins are never looked for in the folder of an archive or in the current folder, so an archive
cannot bring its own program with it.

**Passwords** have 1 to 255 characters of ISO-8859-1 and are the same on all systems. A password file may be UTF-8 or ISO-8859-1;
UTF-16 (`>` in the old Windows PowerShell) is refused. Without a keymap, as on `AmiArca-Boot.adf`, an Amiga has the American
keyboard: use only characters that are in the same place on yours. On a German one these are the digits and all letters but Y, Z and
the umlauts; on a French one A, M, Q, W, Z and the digits differ, too. They are asked
for once per job, twice for a backup, with up to three tries for a restore. They cannot be given as an argument,
because other programs could read it there.

## Writing a plugin

Needed are [include/amiarca_plugin.h](../include/amiarca_plugin.h) and the files in [plugins/](../plugins):

| File | Purpose |
|---|---|
| `rle1.c` | the simplest case: a packer |
| `xor1.c` | all flags, a password, levels, the built-in compression. **It is no encryption and protects nothing** |
| `aapstart.s` | the beginning of every plugin for the Amiga |
| `aaptest.c` | tests a plugin without AmiArca |
| `Makefile` | builds all of this |

### Step by step

1. Copy `rle1.c` to `abcd.c` and change the ID to `ABCD`.
2. Write `pack()` and `unpack()`.
3. Add `ABCD` to `PLUGINS` in the Makefile.
4. `make test` runs the tester, `make host` and `make amiga` make the files (with vbcc set up; in the sources of AmiArca, `make plugins-amiga` one level higher).

Without the Makefile:

```sh
gcc -O2 -shared -I../include -o ABCD.aap abcd.c                 # Windows
cc -O2 -fPIC -shared -I../include -o ABCD.aap abcd.c            # Linux
cc -O2 -fPIC -shared -arch arm64 -arch x86_64 -I../include -o ABCD.aap abcd.c   # macOS, all Macs
cc -I../include -o aaptest aaptest.c abcd.c && ./aaptest

# Amiga, with vbcc
vc +aos68k -cpu=68000 -c -o aapstart.o aapstart.s
vc +aos68k -cpu=68000 -DAMIGA -I../include -c -o abcd.o abcd.c
vc +aos68k -cpu=68000 -nostdlib -o ABCD.aap aapstart.o abcd.o -lvc
```

### The functions

```c
void   *open  (host, o, &err);                   /* 0 = error */
aap_s32 pack  (state, b, src, n, dst, cap);      /* length, 0 = does not fit */
aap_s32 unpack(state, b, src, n, dst, cap);      /* length, which must be cap */
void    close (state);
```

`open()` is called once for packing and once for unpacking, and again after a wrong password or if the
version of the data changes. A backup that is verified therefore opens the plugin twice, one after the other.

Rules:

- **Blocks are independent.** Every block must be unpackable alone. The order is not fixed when single
  files are restored.
- Never write beyond `cap`.
- Never trust the data. AmiArca checks it for defects with a CRC32 before `unpack()` is called, but not for intent.
- Use at most 4 KB of stack; get memory with `host->alloc()` in `open()`, also buffers for `unpack()`, and free it in
  `close()`. If there is not enough for a block, this block is lost; if `open()` says so, the job ends with a clear message.
- Write the plugin in C; the header is not made for C++.
- `pack()` returns 0 if the result does not fit. That is no error. Negative results are counted and reported.
- Names of levels have up to 7 characters; the window cuts longer ones.
- No output, no questions, no files.
- Errors: `AAP_E_DATA`, `AAP_E_MEMORY`, `AAP_E_SECRET` (wrong password, the user is asked again), `AAP_E_VERSION`.

Only for the Amiga:

- `d2-d7/a2-a6` keep their values, arguments are on the stack, `int` has 32 bits. Do not use the small data
  model (`a4`).
- There is no startup code. Functions of the C library that need none, such as `memcpy()`, work;
  `malloc()` and `printf()` do not.
- Say in `cpu` which processor is needed. It is checked before anything in the plugin is called.

### Flags

Without flags, a plugin is a packer: a block that does not get smaller is stored as it is, and everybody can list
the archive. A plugin that hides something needs more:

| Flag | Effect |
|---|---|
| `AAP_ALWAYS` | no block is ever stored unchanged. Blocks may grow by `expand` bytes, 240 at most. If `pack()` fails, the backup fails |
| `AAP_CATALOG` | the list of files goes through the plugin as well |
| `AAP_SECRET` | AmiArca asks for a password and passes it to `open()`. Needs `AAP_ALWAYS` |

**For encryption, set all three**, and think of this:

- `b->crc` is the CRC32 of the raw data and is stored readable. Keep it in your own data and set it to 0
  in `pack()`; put it back in `unpack()`.
- Encrypted data cannot be packed. Pack first, with `host->pack()`.
- `b->number` differs between the blocks of one archive, but every archive begins with 0 again. Use a
  random salt from `host->random()` as well. It is not good enough for cryptography if it returns 0, which it
  always does on an Amiga.
- Use a real cipher with authentication, and authenticate `b->number`, `b->type` and `b->archive` with the data. Otherwise
  somebody can exchange blocks within an archive or with another one that has the same password. `aaptest` tells you.
- The end block does not go through the plugin. Somebody could cut off an archive at the end and forge it; files are then
  missing, but none has wrong contents.
- If you cannot tell a wrong password from changed data, return `AAP_E_SECRET`. Once a block could be unpacked, AmiArca takes it
  as damage and does not ask again.
- Use a slow function to make the key from the password. The salt is in the data, so in `open()` you do not know it yet when
  unpacking: copy the password, make the key with the first block, then wipe the copy. Keep the key as long as the salt is the same.
- Think of a 68000 with 7 MHz: it manages a few hundred rounds of SHA-256 per second (an estimate). 10000 rounds take a minute or
  more, twice for a backup with verification, and *Stop* does not work meanwhile. Store the number of rounds in the data.
- On an Amiga, never rely on `random()` alone for a number that must not be used twice: also use `b->number` and `b->archive`.
- What stays visible: the number and the sizes of files and blocks (end block), and the time. While a backup runs,
  the names of the files are readable in the temporary file `backup.tmp` in the target. It is deleted, not overwritten.

### Changes later

Raise `version` if older versions of your plugin cannot read the new data. It is stored in every block; AmiArca refuses
newer data and passes the number to `open()`, so the plugin can read its old data.

`AAP_API` only changes if old plugins no longer work. New members are added at the end of the structures; check `size`
before using one. `reserved` is 0 until it gets a meaning.

The ID is not registered anywhere. Choose one that nobody else uses. How plugin data is stored is described in
[archive-format.md](archive-format.md), section 4b.

## Licence

`amiarca_plugin.h` and the files in `plugins/` are under the MIT licence ([plugins/LICENSE](../plugins/LICENSE)). AmiArca itself is
under the GPL, version 3, with an additional permission (section 7 of the GPL), also in the file [LICENSE-PLUGINS](../LICENSE-PLUGINS):

> As an additional permission under section 7 of the GNU General Public License, version 3, the
> copyright holder of AmiArca permits loading and using plugins that communicate with AmiArca only
> through the interface in `amiarca_plugin.h`, whatever the licence of these plugins is, and distributing
> AmiArca together with them. This does not change the licence of AmiArca itself.
