#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
#
# emu.sh -- runs an Amiga program unattended in FS-UAE.
#
#   tools/emu.sh MACHINE FOLDER "COMMANDS" [TIMEOUT]
#
# MACHINE   a500   68000/7 MHz cycle exact, 512 KB chip + 512 KB slow
#           a1200  stock: 68EC020/14 MHz, 2 MB chip RAM
#           (68030 accelerator: tools/emu030.sh)
# FOLDER    is mounted as boot drive DH0: (S/Startup-Sequence is
#           written). Output ends up in FOLDER/out.txt.
# Environment: FSUAE, KICK_68000, KICK_A1200 (set by the Makefile, local.mk),
#           WARP=0 for real time, EXTRA = more configuration lines.
set -eu
machine=$1 dir=$(cd "$2" && pwd) cmds=$3 timeout=${4:-300}

mkdir -p "$dir/S" "$dir/C"
rm -f "$dir/out.txt" "$dir/done.txt"
{
    echo "FailAt 21"
    printf '%s\n' "$cmds"
    echo 'Echo >DH0:done.txt "done"'
} > "$dir/S/Startup-Sequence"

case $machine in
a500)  model=A500;  kick=$KICK_68000; mem="chip_memory = 512
slow_memory = 512
fast_memory = 0" ;;
a1200) model=A1200; kick=$KICK_A1200; mem="chip_memory = 2048
fast_memory = 0" ;;
*) echo "unknown machine: $machine" >&2; exit 2 ;;
esac

work=$(mktemp -d)
cat > "$work/t.fs-uae" <<C
[fs-uae]
amiga_model = $model
$mem
kickstart_file = $kick
hard_drive_0 = $dir
hard_drive_0_label = DH0
floppy_drive_0_sounds = off
audio_frequency = 44100
volume = 0
fullscreen = 0
window_width = 720
window_height = 568
warp_mode = ${WARP:-1}
base_dir = $work
${EXTRA:-}
C
"$FSUAE" "$work/t.fs-uae" > "$work/log" 2>&1 &
pid=$!
trap 'kill $pid 2>/dev/null || true; rm -rf "$work"' EXIT INT TERM
n=0
while [ ! -s "$dir/done.txt" ]; do
    sleep 1; n=$((n+1))
    kill -0 $pid 2>/dev/null || { echo "Emulator quit:"; tail -20 "$work/log"; exit 1; }
    if [ $n -ge "$timeout" ]; then
        echo "timeout after $timeout s"; [ -z "${KEEPLOG:-}" ] || cp "$work/log" "$KEEPLOG"; exit 1
    fi
done
sleep 1
[ ! -f "$dir/out.txt" ] || cat "$dir/out.txt"
