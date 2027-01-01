#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
# Builds the benchmark of the prototype proto/mid.c.   VBCC=... tools/build_mid.sh FOLDER
# DEF= ASM= : C only
set -eu
PATH="$VBCC/bin:$PATH"; export PATH
F="-c99 -O2 -speed -I$VBCC/sdk/NDK_3.2/Include_H -Iinclude -Isrc/core -Iproto ${DEF--DMIDASM}"
for c in 000 020; do
    vc +aos68k $F -cpu=68$c -o "$1/midbench.$c" proto/midbench.c proto/mid.c src/core/lz4.c src/core/crc32.c src/amiga/aa_68k.s ${ASM-proto/mid_68k.s}
done
