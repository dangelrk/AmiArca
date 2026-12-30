# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
# AmiArca. Lokale Pfade in local.mk (Vorlage: local.mk.example).
-include local.mk

VBCC    ?= /opt/vbcc
NDK_INC ?= $(VBCC)/sdk/NDK_3.2/Include_H
export VBCC FSUAE KICK_68000 KICK_A1200 ZLIB LZ4

VC       = PATH="$(VBCC)/bin:$$PATH" vc +aos68k -c99 -O2 -I$(NDK_INC)

.PHONY: help hello emu-hello proto spec-test clean
help:
	@echo "make hello      Minimalprogramm fuer 68000 und 68020 (bin/amiga/)"
	@echo "make emu-hello  ... auf A500 (68000, 1 MB) und A1200 im Emulator starten"
	@echo "make proto      Kompressionsprototyp Phase 1 (build/proto/)"
	@echo "make spec-test  ausfuehrbare Formatspezifikation pruefen"
	@echo "make clean      Build-Ergebnisse entfernen (build/roms bleibt)"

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
	rm -rf bin obj lib build/emu build/proto
