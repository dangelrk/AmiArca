#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
# Builds the compression prototype for 68000 and 68020.
#   VBCC=... ZLIB=/path/zlib-1.4 LZ4=/path/lz4-1.12.0/lib tools/build_proto.sh
set -eu
cd "$(dirname "$0")/.."
PATH="$VBCC/bin:$PATH"; export PATH
for c in 000 020; do
    o=build/proto/$c; rm -rf "$o"; mkdir -p "$o"
    for f in proto/bench.c proto/alz4.c "$LZ4/lz4.c" \
        "$ZLIB/adler32.c" "$ZLIB/crc32.c" "$ZLIB/deflate.c" "$ZLIB/trees.c" \
        "$ZLIB/inflate.c" "$ZLIB/inffast.c" "$ZLIB/inftrees.c" "$ZLIB/zutil.c"; do
        vc +aos68k -c99 -O2 -speed -cpu=68$c -DAMIGA -DZ_SOLO \
           -I"$VBCC/sdk/NDK_3.2/Include_H" -Iproto -I"$ZLIB" -I"$LZ4" \
           -c "$f" -o "$o/$(basename "$f" .c).o"
    done
    vasmm68k_mot -quiet -Fhunk -m68000 -o "$o/alz4_68k.o" proto/alz4_68k.s
    vc +aos68k -cpu=68$c -o build/proto/bench.$c "$o"/*.o
    vc +aos68k -c99 -O2 -speed -cpu=68$c -DAMIGA -Iproto -c proto/test_alz4.c -o "$o/test_alz4.obj"
    vc +aos68k -cpu=68$c -o build/proto/test_alz4.$c "$o/test_alz4.obj" "$o/alz4.o" "$o/alz4_68k.o"
done
