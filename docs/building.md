# Building and testing

## macOS and Linux

Needs a C99 compiler and `make`; the tests also need Python 3.9 or newer.

```sh
make host        # bin/host/amiarca and bin/host/amiarca-extract
make host-test   # tests of the command line program with real files
make plugins     # the example plugins, bin/host/plugins
make plugin-test # tests them without AmiArca
```

Without the Amiga compiler, run `make pc-test`. `make test` also compiles the core for
the 68000.

`tools/mkmac.sh FOLDER` makes the ZIP archive for macOS (Apple and Intel) of a release.

If the sanitizers are not available: `make SAN= pc-test`.

The archives contain the version of the program. After raising `AA_VERSION`, `tests/golden.h` needs new values: with an empty
file, `test_core` prints them. Check first that the old ones still come out with the old version.

## Windows

Tested on Windows 11 with MinGW-w64 GCC 15.1. In the Git Bash, with the `bin` folder of
MinGW in the `PATH`; the tests also need Python 3.9 or newer:

```sh
mingw32-make host      # bin/host/amiarca.exe and bin/host/amiarca-extract.exe
mingw32-make pc-test   # all tests that need no Amiga compiler
```

Without `make`, from the project folder:

```sh
gcc -std=gnu99 -O2 -Iinclude -Isrc/core -Isrc/plugin -o amiarca.exe src/host/*.c src/plugin/*.c src/core/*.c -lshell32
gcc -std=gnu99 -O2 -DAA_EXTRACT_ONLY -Iinclude -Isrc/core -Isrc/plugin -o amiarca-extract.exe src/host/*.c src/plugin/*.c src/core/*.c -lshell32
```

The programs only need DLLs that belong to Windows. MinGW has no sanitizers, so the
tests run without them. `tests/test_wincon.py` answers questions in a real console; it needs
Windows 10 1809 or newer.

## Amiga

Copy `local.mk.example` to `local.mk` and enter the paths of vbcc and of the
emulator and Kickstart files. XPK and PowerPacker need no developer files.

```sh
make amiga       # AmiArca (window) and AmiArcaCLI in bin/amiga/, for 68000 and .020
make plugins-amiga  # the example plugins, bin/amiga/Plugins
make core        # archive core for the 68000
make emu-test    # core tests on an emulated A500 with 1 MB
make emu-fs      # file system layer on real OFS/FFS volumes, RAM: and a host folder
make emu-cli     # the program from the Shell, exchange with the PC program
make emu-console # questions of AmiArcaCLI, answered by the keyboard
make emu-gui     # the window, on an A500; screenshots in build/emu/gui
make bootdisk    # bootable disk image, see amiga.md
make emu-boot    # boots from it and saves and restores a folder
make emu-make-bootdisk SYSTEM=folder   # runs the Installer script Make-Bootdisk and boots from its disk
AA_MACHINE=a500 make emu-make-bootdisk SYSTEM=folder   # the same with a 68000
make package SYSTEM=folder   # files for Aminet in build/release-..., nothing is uploaded
python3 tools/mkicon.py --sheet build/icons.png   # all icons in all three versions, to look at
make emu-hello   # check of compiler and emulator
make plugins-amigatest   # tester for plugins as Amiga programs, build/plugins/amitest-...
```

Other file systems are not part of the repository. `test_amifs` also tests them if
the handler is given:

```text
test_amifs pfs3aio 50465303          ; on a RAM disk of 9 MB
test_amifs SmartFilesystem 53465300  ; on uaehf.device unit 1
```

Run the PFS3 test after every change of `amifs.c`. If it stands still in FS-UAE, use `tools/emu030.sh` (WinUAE).

`AA_LIBS=FOLDER make emu-gui` also tests the file requester and the list of XPK modules; the folder holds
`asl.library`, `icon.library` and `workbench.library` of your system.

Linux builds are untested so far.

A test may hang now and then (up to one run in six when several emulators run at full speed; the same without AmiArca) while files are written
to a folder of the host. This is the folder emulation of FS-UAE: its file system thread is idle
while the Amiga waits for the answer. It does not happen on emulated Amiga volumes. `emu-cli`, `emu-gui` and `emu-fs`
notice that and start again by themselves (`RETRY` in `tools/emu.sh`); they say so. Start the other tests again.
