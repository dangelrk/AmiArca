#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
# run_mid.sh FOLDER "METHODS 68030" "METHODS A500": benchmark of proto/mid.c in both emulators
set -eu
D=$1; mkdir -p "$D/x30" "$D/x00"
cp "$D/midbench.020" "$D/x30/midbench"; cp "$D/midbench.000" "$D/x00/midbench"
tools/emu030.sh "$D/x30" "midbench data DH0:res.txt $2" 900 > "$D/x30.log" 2>&1 &
[ -z "${3:-}" ] || tools/emu.sh a500 "$D/x00" "midbench data DH0:res.txt $3" 900 > "$D/x00.log" 2>&1 || true
wait
echo "--- 68030, 50 MHz"; cat "$D/x30/res.txt"
[ -z "${3:-}" ] || { echo "--- 68000, 7 MHz"; cat "$D/x00/res.txt"; }
