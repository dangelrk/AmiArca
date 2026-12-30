#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""Boots from the AmiArca disk in the emulator and saves, tests and restores a
hard disk folder in the window.

test_boot.py MACHINE AMIARCA GUI_DRIVE HOST_AMIARCA FOLDER [options of mkbootdisk.py]
"""
import os, pathlib, random, shutil, subprocess, sys

machine, prog, drive, host = sys.argv[1], *map(pathlib.Path, sys.argv[2:5])
W = pathlib.Path(sys.argv[5]).resolve()
ROOT = pathlib.Path(__file__).resolve().parent.parent
shutil.rmtree(W, ignore_errors=True)
S = W / 'src'; (S / 'sub').mkdir(parents=True)
rnd = random.Random(2)
(S / 'text').write_bytes(b'Hello Amiga\n' * 9000); (S / 'sub/random').write_bytes(rnd.randbytes(150000))
shutil.copy(drive, W / 'gui_drive')
asl = '--system' in sys.argv
steps = ['open', 'mem free', 'shot DH0:start', 'click 1', 'type DH0:src\\n', 'click 3', 'type DH0:arc\\n', 'type b', 'idle', 'shot DH0:backup', 'mem free',
         'click 1', 'clear', 'type DH0:back\\n', 'click 13', 'button 1', 'idle', 'shot DH0:restore']
if asl:
    steps += ['click 2', 'wait 1000', 'shot DH0:asl', 'asl-cancel']
(W / 'steps').write_text('\n'.join(steps + ['close']) + '\n')
adf = W / 'boot.adf'
subprocess.run([sys.executable, ROOT / 'tools/mkbootdisk.py', adf, prog, ROOT / 'docs/amiga.md', *sys.argv[6:],
                '--before', 'Run >NIL: <NIL: DH0:gui_drive DH0:steps >DH0:drive.txt',
                '--after', 'Echo >DH0:rc.txt "$RC"', '--after', 'Echo >DH0:done.txt "done"'], check=True)
env = dict(os.environ, EXTRA='ntsc_mode = 1\nfloppy_drive_0 = %s\nfloppy_drive_0_type = A500' % adf)
r = subprocess.run([ROOT / 'tools/emu.sh', machine, W, 'Echo >DH0:wrong.txt "booted from the hard disk"', os.environ.get('AA_TIME', '300')], env=env)
sys.path.insert(0, str(ROOT / 'tests'))
from shot import png
for s in steps:
    if s.startswith('shot DH0:') and (W / s[5:]).exists(): png(W / s[5:])
out = (W / 'drive.txt').read_text('latin1') if (W / 'drive.txt').exists() else 'driver did not run'
print('\n'.join(l for l in out.split('\n') if l.startswith('free')))
assert not (W / 'wrong.txt').exists(), 'the disk does not boot'
assert r.returncode == 0 and 'driver ok' in out, out
def tree(p): return {str(f.relative_to(p)): f.read_bytes() for f in p.rglob('*') if f.is_file() and f.suffix != '.uaem'}
assert tree(W / 'back') == tree(S)
subprocess.run([host, 'extract', W / 'arc', W / 'x'], check=True, stdout=subprocess.DEVNULL)
assert tree(W / 'x') == tree(S)
print('test_boot (%s): ok' % machine)
