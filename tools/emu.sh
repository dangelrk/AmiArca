#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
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
#           RETRY=n: FS-UAE sometimes stops answering requests to a folder that is mounted as a
#           drive; List and Copy then hang just like any program. With RETRY the folder is copied,
#           and if nothing in the copy changes for STALL seconds (60), it starts again with a new
#           copy, at most n times. A program that always hangs still fails.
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
pid=
trap 'kill $pid 2>/dev/null || true; rm -rf "$work"' EXIT INT TERM

# 0 = finished, 1 = failed, 2 = stands still
run() {
    cat > "$work/t.fs-uae" <<C
[fs-uae]
amiga_model = $model
$mem
kickstart_file = $kick
hard_drive_0 = $1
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
    n=0 still=0
    touch "$work/mark"
    while [ ! -s "$1/done.txt" ]; do
        sleep 1; n=$((n+1)) still=$((still+1))
        kill -0 $pid 2>/dev/null || { echo "Emulator quit:"; tail -20 "$work/log"; return 1; }
        if [ $n -ge "$timeout" ]; then
            echo "timeout after $timeout s"; [ -z "${KEEPLOG:-}" ] || cp "$work/log" "$KEEPLOG"; return 1
        fi
        [ "${RETRY:-0}" -gt 0 ] && [ $((n % 5)) = 0 ] || continue
        if [ -n "$(find "$1" -newer "$work/mark" -print 2>/dev/null | head -1)" ]; then still=0; touch "$work/mark"
        elif [ $still -ge "${STALL:-60}" ]; then return 2; fi
    done
    sleep 1
}

if [ "${RETRY:-0}" = 0 ]; then
    run "$dir" || exit 1
else
    try=0
    while :; do
        cp -Rp "$dir" "$work/$try"
        rc=0; run "$work/$try" || rc=$?
        kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
        [ $rc = 2 ] && [ $try -lt "$RETRY" ] || break
        # a hang of the program itself would look the same: keep everything to look at
        kept=${TMPDIR:-/tmp}/amiarca-hang-$$-$try; cp -Rp "$work/$try" "$kept"
        try=$((try+1))
        echo "the emulator stands still, attempt $((try+1)); the old one is in $kept" >&2
    done
    cp -Rp "$work/$try/." "$dir/"
    [ $try = 0 ] || echo "NOTE: $try restart(s) because nothing moved any more" >&2
    [ $rc = 2 ] && echo "stands still after $((try+1)) attempts"
    [ $rc = 0 ] || exit 1
fi
[ ! -f "$dir/out.txt" ] || cat "$dir/out.txt"
