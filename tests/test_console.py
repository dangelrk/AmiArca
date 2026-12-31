#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""AmiArcaCLI with a real console: questions are answered by the keyboard, not by
the rest of the command line. Also SAMEDRIVE and KEYMAP with a file that is none.

test_console.py MACHINE AMIARCACLI GUI_DRIVE HOST_AMIARCA FOLDER
"""
import os, pathlib, shutil, subprocess, sys

machine, prog, drive, host = sys.argv[1], *map(pathlib.Path, sys.argv[2:5])
W = pathlib.Path(sys.argv[5]).resolve(); W.mkdir(parents=True)
ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tests'))
from shot import png
S = W / 'src'; S.mkdir()
for n in 'abc': (S / n).write_bytes(n.encode() * 3000)
subprocess.run([host, 'create', S, W / 'zzall'], check=True, stdout=subprocess.DEVNULL)
# in pieces of 14 characters the command line is "RESTORE DH0:zz", "all DH0:Work": "a" would mean all
shutil.copytree(S, W / 'Work')
for n in 'abc': (W / 'Work' / n).write_bytes(b'mine')
subprocess.run([host, 'create', '--segment-size', '4k', '--store', S, W / 'cut'], check=True, stdout=subprocess.DEVNULL)
(W / 'disk2').mkdir(); sorted((W / 'cut').iterdir())[1].rename(W / 'disk2/x')
shutil.copy(prog, W / 'AmiArcaCLI'); shutil.copy(drive, W / 'gui_drive')
(W / 'steps').write_text('\n'.join(['wait 400', 'type n\\n', 'wait 100', 'type y\\n', 'wait 100', 'type s\\n', 'wait 300', 'shot DH0:shot1',
                                    'type DH0:disk2\\n', 'wait 200', 'type -\\n', 'wait 200', 'shot DH0:shot2']) + '\n')
subprocess.run([ROOT / 'tools/emu.sh', machine, W, '''FailAt 30
AmiArcaCLI >DH0:same1.txt SAMEDRIVE DH0: C: "DH0:src"
AmiArcaCLI >DH0:same2.txt SAMEDRIVE RAM: SYS: "DH0:src"
AmiArcaCLI >DH0:same3.txt SAMEDRIVE RAM: DH0:nothing
AmiArcaCLI >DH0:key.txt KEYMAP DH0:gui_drive
Run >NIL: <NIL: DH0:gui_drive DH0:steps >DH0:drive.txt
AmiArcaCLI RESTORE DH0:zzall DH0:Work
Echo >DH0:rc.txt "$RC"
AmiArcaCLI RESTORE cut out
Echo >>DH0:rc.txt "$RC"
Wait 3''', os.environ.get('AA_TIME', '90')], env=dict(os.environ, EXTRA='ntsc_mode = 1'))
for s in ('shot1', 'shot2'):
    if (W / s).exists(): png(W / s)
got = [(W / 'Work' / n).read_bytes()[:4] for n in 'abc']
assert got == [b'mine', b'bbbb', b'mine'], got
assert {p.name: p.read_bytes() for p in (W / 'out').iterdir() if p.suffix != '.uaem'} == {n: n.encode() * 3000 for n in 'abc'}
assert [(W / ('same%d.txt' % i)).read_text() for i in (1, 2, 3)] == ['same', 'other', '']
assert 'is not a keymap' in (W / 'key.txt').read_text()
print('test_console (%s): ok' % machine, (W / 'rc.txt').read_text().split())
