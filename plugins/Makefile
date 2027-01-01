# SPDX-License-Identifier: MIT
# Copyright (C) 2027 Ronny Krueger
# Plugins for AmiArca: "make host" for this computer, "make amiga" for the Amiga with vbcc,
# "make test". A new plugin xxxx.c only has to be added to PLUGINS.
PLUGINS  = RLE1 XOR1
INC     ?= ../include
HOSTOUT ?= ../bin/host/plugins
AMIOUT  ?= ../bin/amiga/Plugins
WORK    ?= ../build/plugins
VC      ?= vc +aos68k -c99 -O2
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra
SAN     ?=
ifeq ($(OS),Windows_NT)
EXE      = .exe
HOSTCC  ?= gcc
else
HOSTCC  ?= cc
PIC      = -fPIC
endif
lower    = $(shell echo $(1) | tr A-Z a-z)

host: $(PLUGINS:%=$(HOSTOUT)/%.aap)
amiga: $(PLUGINS:%=$(AMIOUT)/%.aap)
test: $(PLUGINS:%=$(WORK)/test-%$(EXE))
	for t in $^; do $$t || exit 1; done
amigatest: $(PLUGINS:%=$(WORK)/amitest-%)

.SECONDEXPANSION:
$(HOSTOUT)/%.aap: $$(call lower,$$*).c $(INC)/amiarca_plugin.h
	@mkdir -p $(@D)
	$(HOSTCC) $(CFLAGS) $(PIC) -fvisibility=hidden -shared -I$(INC) -o $@ $<
# without the startup code of a program: -nostdlib, aapstart.o first, then the plugin
$(AMIOUT)/%.aap: $$(call lower,$$*).c aapstart.s $(INC)/amiarca_plugin.h
	@mkdir -p $(@D) $(WORK)
	$(VC) -cpu=68000 -c -o $(WORK)/aapstart.o aapstart.s
	$(VC) -cpu=68000 -DAMIGA -I$(INC) -c -o $(WORK)/$*.o $<
	$(VC) -cpu=68000 -nostdlib -o $@ $(WORK)/aapstart.o $(WORK)/$*.o -lvc
$(WORK)/test-%$(EXE): $$(call lower,$$*).c aaptest.c $(INC)/amiarca_plugin.h
	@mkdir -p $(@D)
	$(HOSTCC) $(CFLAGS) -g $(SAN) -I$(INC) -o $@ aaptest.c $<
$(WORK)/amitest-%: $$(call lower,$$*).c aaptest.c $(INC)/amiarca_plugin.h
	@mkdir -p $(@D)
	$(VC) -cpu=68000 -DAMIGA -I$(INC) -o $@ aaptest.c $<

.PHONY: host amiga test amigatest
