# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
# AmiArca. Lokale Pfade in local.mk (Vorlage: local.mk.example).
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

.PHONY: help core test xtest emu-test hello emu-hello proto spec-test clean
help:
	@echo "make core       Archivkern fuer 68000 uebersetzen"
	@echo "make test       Kern fuer 68000 uebersetzen, dann alle Host-Tests"
	@echo "make emu-test   Kerntests auf dem emulierten A500 (1 MB)"
	@echo "make hello      Minimalprogramm fuer 68000 und 68020 (bin/amiga/)"
	@echo "make emu-hello  ... auf A500 (68000, 1 MB) und A1200 im Emulator starten"
	@echo "make proto      Kompressionsprototyp Phase 1 (build/proto/)"
	@echo "make spec-test  ausfuehrbare Formatspezifikation pruefen"
	@echo "make clean      Build-Ergebnisse entfernen (build/roms bleibt)"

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

test: core build/test_core spec-test xtest
	build/test_core

# Austausch mit dem unabhaengigen Python-Leser in beide Richtungen
xtest: build/test_core
	rm -rf build/x && mkdir -p build/x/py
	for m in 0 1 2; do for s in 1024 40000 1000000; do \
	  mkdir -p build/x/$$m-$$s && build/test_core dump build/x/$$m-$$s $$m $$s && \
	  python3 tools/arca_spec.py check build/x/$$m-$$s || exit 1; done; done
	python3 tools/arca_spec.py export build/x/py
	for l in build/x/py/liste*.txt; do build/test_core load $$l || exit 1; done

build/emu/core/test_core: tests/test_core.c $(CORE_O) $(HDR)
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -DAMIGA $(INC) -Itests -o $@ tests/test_core.c $(CORE_O) -lamiga
emu-test: build/emu/core/test_core
	tools/emu.sh a500 build/emu/core "test_core >DH0:out.txt" 1500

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
	rm -rf bin obj lib build/emu build/proto build/m68k build/x build/test_core
