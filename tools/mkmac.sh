#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
# mkmac.sh FOLDER: amiarca and amiarca-extract for macOS (Apple and Intel) as a ZIP
# archive in FOLDER, with licence and a short text. Not signed, nothing is uploaded.
set -eu
cd "$(dirname "$0")/.."
out=$1 v=$(sed -n 's/^#define AA_VERSION *"\(.*\)"/\1/p' include/version.h)
n=AmiArca-$v-macOS; d=$out/$n
mkdir "$d"
F="-std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-deprecated-declarations -Iinclude -Isrc/core -Isrc/plugin
   -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 -DAA_BUILD_DATE=$(date +%d.%m.%Y)"
cc $F -o "$d/amiarca" src/host/*.c src/plugin/*.c src/core/*.c
cc $F -DAA_EXTRACT_ONLY -o "$d/amiarca-extract" src/host/*.c src/plugin/*.c src/core/*.c
cp LICENSE "$d/LICENSE.txt"
cp LICENSE-PLUGINS "$d/LICENSE-PLUGINS.txt"
sed "s/@VERSION@/$v/" dist/macOS.txt > "$d/README.txt"
sed -n '/^ \* Copyright (c) 2017/,/^ \*\//p' src/host/unxpk.c | sed 's/^ \*\/*//; s/^ //' > "$d/ancient-LICENSE.txt"
(cd "$out" && ditto -c -k --norsrc --keepParent "$n" "$n.zip")
echo "$out/$n.zip"
