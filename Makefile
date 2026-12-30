# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
# AmiArca. Local paths go into local.mk (template: local.mk.example).
-include local.mk

VBCC    ?= /opt/vbcc
NDK_INC ?= $(VBCC)/sdk/NDK_3.2/Include_H
export VBCC FSUAE KICK_68000 KICK_A1200 ZLIB LZ4

VC       = PATH="$(VBCC)/bin:$$PATH" vc +aos68k -c99 -O2 -I$(NDK_INC)

DATE    := $(shell date +%d.%m.%Y)
INC      = -Iinclude -Isrc/core
CORE     = $(wildcard src/core/*.c)
HDR      = $(wildcard include/*.h src/core/*.h tests/*.h)
CORE_O   = $(CORE:src/core/%.c=build/m68k/%.o) build/m68k/aa_68k.o
HOSTCC  ?= cc
HOSTFLAGS = -std=c99 -g -O1 -Wall -Wextra -Wno-unused-function -Wno-deprecated-declarations $(INC) -Itests
SAN     ?= -fsanitize=address,undefined -fno-sanitize-recover=undefined

.PHONY: help amiga host host-test core test xtest emu-test emu-fs emu-cli emu-gui emu-boot emu-make-bootdisk bootdisk hello emu-hello proto spec-test clean
help:
	@echo "make host       amiarca and amiarca-extract for this computer (bin/host/)"
	@echo "make amiga      AmiArca for the Amiga, 68000 and 68020 (bin/amiga/)"
	@echo "make core       compile the archive core for the 68000"
	@echo "make test       compile the core for the 68000, then run all host tests"
	@echo "make emu-test   core tests on the emulated A500 (1 MB)"
	@echo "make hello      minimal program for 68000 and 68020 (bin/amiga/)"
	@echo "make emu-hello  ... run on A500 (68000, 1 MB) and A1200 in the emulator"
	@echo "make proto      compression prototype of phase 1 (build/proto/)"
	@echo "make spec-test  check the executable format specification"
	@echo "make clean      remove build results (build/roms stays)"

core: $(CORE_O)
build/m68k/%.o: src/core/%.c $(HDR)
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -DAMIGA -DAA_BUILD_DATE=$(DATE) $(INC) -c -o $@ $<
build/m68k/aa_68k.o: src/amiga/aa_68k.s
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -c -o $@ $<

build/test_core: tests/test_core.c $(CORE) $(HDR)
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTFLAGS) $(SAN) -o $@ tests/test_core.c $(CORE)

build/test_faults: tests/test_faults.c tests/test_core.c tests/memfs.h $(CORE) $(HDR)
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTFLAGS) $(SAN) -o $@ tests/test_faults.c $(CORE)

test: core build/test_core build/test_faults spec-test xtest host-test
	build/test_core
	build/test_faults

# programs for macOS and Linux; Windows: see docs/building.md
HOSTSRC  = $(wildcard src/host/*.c) $(CORE)
host: bin/host/amiarca bin/host/amiarca-extract
bin/host/amiarca: $(HOSTSRC) $(HDR) src/host/hostfs.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-deprecated-declarations $(INC) -DAA_BUILD_DATE=$(DATE) -o $@ $(HOSTSRC)
bin/host/amiarca-extract: $(HOSTSRC) $(HDR) src/host/hostfs.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-deprecated-declarations $(INC) -DAA_BUILD_DATE=$(DATE) -DAA_EXTRACT_ONLY -o $@ $(HOSTSRC)

# the same program with sanitizers
build/host/amiarca: $(HOSTSRC) $(HDR) src/host/hostfs.h
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTFLAGS) $(SAN) -o $@ $(HOSTSRC)
host-test: build/host/amiarca host
	python3 tests/test_host.py build/host/amiarca build/hosttest

# Exchange with the independent Python reader in both directions
xtest: build/test_core
	rm -rf build/x && mkdir -p build/x/py
	for m in 0 1 2; do for s in 1024 40000 1000000; do \
	  mkdir -p build/x/$$m-$$s && build/test_core dump build/x/$$m-$$s $$m $$s && \
	  python3 tools/arca_spec.py check build/x/$$m-$$s || exit 1; done; done
	python3 tools/arca_spec.py export build/x/py
	for l in build/x/py/list*.txt; do build/test_core load $$l || exit 1; done

build/emu/core/test_core: tests/test_core.c $(CORE_O) $(HDR)
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -DAMIGA $(INC) -Itests -o $@ tests/test_core.c $(CORE_O) -lamiga
emu-test: build/emu/core/test_core
	tools/emu.sh a500 build/emu/core "test_core >DH0:out.txt" 1500

# the Amiga program: 68000 (runs everywhere) and 68020 or better
AMISRC   = src/amiga/main.c src/amiga/job.c src/amiga/gui.c src/amiga/amifs.c src/amiga/codecs.c src/amiga/keymap.c
AMIHDR   = $(HDR) src/amiga/amifs.h src/amiga/job.h
amiga: bin/amiga/AmiArca bin/amiga/AmiArca.020 bin/amiga/AmiArca.info
bin/amiga/AmiArca.info: tools/mkicon.py
	@mkdir -p $(@D)
	python3 tools/mkicon.py $@
bin/amiga/AmiArca bin/amiga/AmiArca.020: $(AMISRC) $(AMIHDR) $(CORE) src/amiga/aa_68k.s Makefile
	@mkdir -p $(@D) build/$(@F)
	for f in $(AMISRC) $(CORE) src/amiga/aa_68k.s; do \
	  $(VC) -cpu=$(if $(filter %.020,$@),68020,68000) -DAMIGA -DAA_BUILD_DATE=$(DATE) $(INC) -c -o build/$(@F)/$$(basename $$f).o $$f || exit 1; done
	$(VC) -cpu=$(if $(filter %.020,$@),68020,68000) -o $@ build/$(@F)/*.o -lamiga

build/emu/fs/test_amifs: tests/test_amifs.c src/amiga/amifs.c $(AMIHDR) $(CORE_O)
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -DAMIGA $(INC) -o $@ tests/test_amifs.c src/amiga/amifs.c $(CORE_O) -lamiga
emu-fs: build/emu/fs/test_amifs
	tools/emu.sh a1200 build/emu/fs "test_amifs >DH0:out.txt" 540

build/emu/gui_drive: tests/gui_drive.c
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -o $@ $< -lamiga
emu-gui: amiga build/emu/gui_drive bin/host/amiarca
	python3 tests/test_gui.py a500 bin/amiga/AmiArca build/emu/gui_drive bin/host/amiarca build/emu/gui

emu-boot: bin/amiga/AmiArca build/emu/gui_drive bin/host/amiarca
	python3 tests/test_boot.py a500 bin/amiga/AmiArca build/emu/gui_drive bin/host/amiarca build/emu/boot

# needs SYSTEM=folder of an installed AmigaOS
emu-make-bootdisk: bin/amiga/AmiArca build/emu/gui_drive bin/host/amiarca
	python3 tests/test_make_bootdisk.py bin/amiga/AmiArca build/emu/gui_drive bin/host/amiarca build/emu/mb "$(SYSTEM)" $(KEYMAP)

emu-cli: amiga build/emu/fs/test_amifs bin/host/amiarca
	python3 tests/test_amiga.py a1200 bin/amiga/AmiArca.020 build/emu/fs/test_amifs bin/host/amiarca build/emu/cli20
	python3 tests/test_amiga.py a1200 bin/amiga/AmiArca build/emu/fs/test_amifs bin/host/amiarca build/emu/cli00

# free of files of AmigaOS, may be passed on
bootdisk: bin/amiga/AmiArca
	python3 tools/mkbootdisk.py bin/amiga/AmiArca-Boot.adf $< docs/amiga.md

hello: bin/amiga/hello.000 bin/amiga/hello.020

bin/amiga/hello.000: src/amiga/hello.c
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -o $@ $<
bin/amiga/hello.020: src/amiga/hello.c
	@mkdir -p $(@D)
	$(VC) -cpu=68020 -o $@ $<

emu-hello: hello
	@mkdir -p build/emu/hello && cp bin/amiga/hello.* build/emu/hello/
	tools/emu.sh a500  build/emu/hello "hello.000 >DH0:out.txt" 120
	tools/emu.sh a1200 build/emu/hello "hello.020 >DH0:out.txt" 120

proto:
	tools/build_proto.sh

spec-test:
	python3 tools/arca_spec.py selftest

clean:
	rm -rf bin obj lib build/emu build/proto build/m68k build/x build/test_core build/test_faults build/host build/hosttest
