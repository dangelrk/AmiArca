# Building and testing

## macOS and Linux

Needs a C99 compiler and `make`; the tests also need Python 3.9 or newer.

```sh
make host        # bin/host/amiarca and bin/host/amiarca-extract
make host-test   # tests of the command line program with real files
```

Without the Amiga compiler, run `make xtest host-test build/test_core` and then
`build/test_core`. `make test` also compiles the core for the 68000.

If the sanitizers are not available: `make SAN= host-test`.

## Windows (untested)

The code has Windows branches but has never been compiled there. With MinGW-w64
from the project folder:

```sh
gcc -std=gnu99 -O2 -Iinclude -Isrc/core -o amiarca.exe src/host/*.c src/core/*.c -lshell32
gcc -std=gnu99 -O2 -DAA_EXTRACT_ONLY -Iinclude -Isrc/core -o amiarca-extract.exe src/host/*.c src/core/*.c -lshell32
```

`tests/test_host.py` creates symbolic links and names that Windows does not
allow, so it only runs on macOS and Linux.

## Amiga

Copy `local.mk.example` to `local.mk` and enter the paths of vbcc and of the
emulator and Kickstart files.

```sh
make core        # archive core for the 68000
make emu-test    # core tests on an emulated A500 with 1 MB
make emu-hello   # check of compiler and emulator
```
