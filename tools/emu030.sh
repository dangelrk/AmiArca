#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
#
# emu030.sh -- wie emu.sh, aber A1200 mit 68030/68020 in WinUAE (Mac-Fassung),
# zyklengenau und mit 32-Bit-RAM wie auf einer Turbokarte.
#
#   tools/emu030.sh ORDNER "BEFEHLSZEILEN" [TIMEOUT]
# Umgebung: WINUAE, KICK_A1200, CPU=68030, HZ=50000000, EXTRA="zeilen"
set -eu
dir=$(cd "$1" && pwd) cmds=$2 timeout=${3:-300}
: "${WINUAE:=/Applications/WinUAE.app/Contents/MacOS/WinUAE}"
mkdir -p "$dir/S" "$dir/C"; rm -f "$dir/out.txt" "$dir/done.txt"
{ echo "FailAt 21"; printf '%s\n' "$cmds"; echo 'Echo >DH0:done.txt "fertig"'; } > "$dir/S/Startup-Sequence"
work=$(mktemp -d)
cat > "$work/t.uae" <<C
config_description=AmiArca
use_gui=no
kickstart_rom_file=$KICK_A1200
chipset=aga
chipset_compatible=A1200
chipmem_size=4
bogomem_size=0
fastmem_size=0
mbresmem_size=${FASTMB:-16}
cpu_type=68030
cpu_model=${CPU:-68030}
cpu_compatible=true
cpu_24bit_addressing=false
cpu_data_cache=true
cpu_cycle_exact=true
cpu_memory_cycle_exact=true
blitter_cycle_exact=true
cycle_exact=true
cpu_speed=real
cpu_multiplier=0
cpu_frequency=${HZ:-50000000}
cachesize=0
warp=${WARP:-true}
sound_output=none
filesystem2=rw,DH0:DH0:$dir,0
uaehf0=dir,rw,DH0:DH0:$dir,0
nr_floppies=0
floppy0type=-1
${EXTRA:-}
C
HOME="$work" "$WINUAE" -f "$work/t.uae" -s use_gui=no > "$work/log" 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null || true; [ -z "${KEEPLOG:-}" ] || cp "$work/log" "$KEEPLOG"; rm -rf "$work"' EXIT INT TERM
n=0
while [ ! -s "$dir/done.txt" ]; do
    sleep 1; n=$((n+1))
    kill -0 $pid 2>/dev/null || { echo "Emulator beendet:"; tail -20 "$work/log"; exit 1; }
    [ $n -lt "$timeout" ] || { echo "Zeitueberschreitung nach $timeout s"; exit 1; }
done
sleep 1
[ ! -f "$dir/out.txt" ] || cat "$dir/out.txt"
