#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""Operates the window of AmiArca in the emulator, on a 640 x 200 screen.

test_gui.py MACHINE AMIARCA GUI_DRIVE HOST_AMIARCA FOLDER

Screenshots end up as PNG in FOLDER. AA_LIBS=folder with
asl.library, icon.library and workbench.library: tests the file requester, too.
If there are xpkmaster.library and compressors/xpkNUKE.library, the list of modules, too.
"""
import os, pathlib, random, shutil, subprocess, sys

machine, prog, drive, host = sys.argv[1], *map(pathlib.Path, sys.argv[2:5])
W = pathlib.Path(sys.argv[5])
ROOT = pathlib.Path(__file__).resolve().parent.parent
FILES, FILES_ASL, ARCHIVE, _, PACK, MODULE, LEVEL, SEGSIZE, EXCLUDE, EXISTING, CHECK, BACKUP, RESTORE, VERIFY, LIST, STOP, LOG, MODULE_LIST = range(1, 19)

shutil.rmtree(W, ignore_errors=True)
W.mkdir(parents=True)
shutil.copy(prog, W / 'AmiArca'); shutil.copy(drive, W / 'gui_drive')
shutil.copytree(ROOT / 'bin/amiga/Plugins', W / 'Plugins')
S = W / 'src'
rnd = random.Random(1)
files = {'text': b'Hello Amiga\n' * 900, 'random': rnd.randbytes(70000), 'sub/deep/x': b'x' * 5000, 'sub/a.bak': b'no', 'sub/no way.txt': b'no'}
for k, v in files.items():
    (S / k).parent.mkdir(parents=True, exist_ok=True); (S / k).write_bytes(v)
big = W / 'big'; big.mkdir()
(big / 'large').write_bytes(rnd.randbytes(700000))
for i in range(40): (big / ('file%02d' % i)).write_bytes(rnd.randbytes(100000))
bad = W / 'bad'
subprocess.run([host, 'create', '--segment-size', '40k', S, bad], check=True, stdout=subprocess.DEVNULL)
p = sorted(bad.glob('*.arca'))[0]; d = bytearray(p.read_bytes()); d[20000] ^= 255; p.write_bytes(d)

def field(n, text): return ['click %d' % n, 'key-clear', 'type %s\\n' % text]
steps = ['open', 'shot start', *(['type k'] * 5 if machine != 'a500' else []),        # from 68020 on Arca is preset, go to LZ4
    *field(FILES, 'DH0:src'), *field(ARCHIVE, 'DH0:arc'), *field(EXCLUDE, '*.bak "no way.txt"'),
    'click %d' % LEVEL, 'click %d' % BACKUP, 'idle', 'shot backup',
    'click %d' % VERIFY, 'idle', 'shot verify', 'click %d' % LIST, 'idle', 'shot list',
    *field(FILES, 'DH0:back'), 'click %d' % RESTORE, 'button 1', 'idle',
    'type r', 'button 1', 'wait 50', 'shot ask', 'button 3', 'idle', 'shot kept',       # keep all
    'click %d' % RESTORE, 'button 2', 'idle', 'shot cancelled',
    *field(ARCHIVE, 'DH0:bad'), 'type v', 'idle', 'shot damaged',
    *field(FILES, 'DH0:big'), *field(ARCHIVE, 'DH0:cut'), 'type s', 'type s', 'type s', 'type b', 'wait 1300', 'shot running', 'click %d' % STOP, 'idle', 'shot stopped',
    *field(FILES, 'DH0:src'), *field(ARCHIVE, 'DH0:own'), 'type k', 'shot arcastart', 'click %d' % LEVEL, 'type b', 'idle', 'shot arca', 'type v', 'idle', 'shot arcaverify']
LIBS = pathlib.Path(os.environ.get('AA_LIBS') or '/nonexistent')
xpk = (LIBS / 'compressors/xpkNUKE.library').exists()
if os.environ.get('AA_LIBS'):
    (W / 'Libs').mkdir(); [shutil.copy(pathlib.Path(os.environ['AA_LIBS']) / l, W / 'Libs') for l in ('asl.library', 'icon.library', 'workbench.library')]
    steps += ['click %d' % FILES_ASL, 'wait 250', 'shot asl', 'asl-cancel']
    if xpk:
        shutil.copy(LIBS / 'xpkmaster.library', W / 'Libs'); (W / 'Libs/compressors').mkdir()
        for m in ('NUKE', 'SQSH', 'HUFF'):
            if (LIBS / ('compressors/xpk%s.library' % m)).exists(): shutil.copy(LIBS / ('compressors/xpk%s.library' % m), W / 'Libs/compressors')
        steps += ['type k', 'type k', 'shot powerpacker', 'type k', 'click %d' % MODULE_LIST, 'wait 100', 'shot modules', 'at 40 28', 'wait 50',      # the second one
            'click %d' % LEVEL, *field(FILES, 'DH0:src'), *field(ARCHIVE, 'DH0:xpk'), 'type b', 'idle', 'shot xpkdone', 'type v', 'idle', 'shot xpkverify']
    steps += ['type k'] if xpk else ['type k'] * 4
else: steps += ['type k'] * 4           # from Arca on
steps += ['click %d' % MODULE, 'clear', 'type xor1\\n', 'wait 50', 'shot plugin', *field(FILES, 'DH0:src'), *field(ARCHIVE, 'DH0:plug'),
    'type b', 'wait 150', 'type sesame', 'shot password', 'type \\n', 'wait 50', 'type sesame\\n', 'idle', 'shot plugindone',
    'type v', 'wait 150', 'type no\\n', 'wait 400', 'type sesame\\n', 'idle', 'shot pluginverify',
    'type m', 'wait 100', 'shot pluginids', 'at 40 20', 'wait 50', 'shot pluginlist']      # the first one
steps += ['close']
text = []
for s in steps:
    if s == 'key-clear': text.append('clear')
    else: text.append(s)
(W / 'steps').write_text('\n'.join(text) + '\n', 'latin1')
env = dict(os.environ, EXTRA='ntsc_mode = 1', RETRY=os.environ.get('RETRY', '5'), STALL='90')
r = subprocess.run([ROOT / 'tools/emu.sh', machine, W, 'Run >NIL: <NIL: gui_drive steps >DH0:drive.txt\nAmiArca\nEcho >DH0:rc.txt "$RC"\nWait 2', os.environ.get('AA_TIME', '400')], env=env)

from shot import png
for s in steps:
    if s.startswith('shot ') and (W / s[5:]).exists(): size = png(W / s[5:])
out = (W / 'drive.txt').read_text('latin1') if (W / 'drive.txt').exists() else 'driver did not run'
assert r.returncode == 0 and 'driver ok' in out, out
assert size == (640, 200), size
assert (W / 'rc.txt').read_text().split() == ['0']
def tree(p): return {str(f.relative_to(p)): f.read_bytes() for f in p.rglob('*') if f.is_file() and f.suffix != '.uaem'}
want = {k: v for k, v in files.items() if k not in ('sub/a.bak', 'sub/no way.txt')}
assert tree(W / 'back') == want, sorted(tree(W / 'back'))
x = W / 'x'
subprocess.run([host, 'extract', W / 'arc', x], check=True, stdout=subprocess.DEVNULL)
assert tree(x) == want
log = (W / 'AmiArca.log').read_text('latin1')
assert all(t in log for t in ('BACKUP, result 0', 'VERIFY, result 10', 'result 20', 'MISSING: random') + (('KB per second',) if machine == 'a500' else ())), log       # an A1200 is done too soon
assert 'compression: lz4 best' in log, log
assert 'compression: arca normal' in log, log
assert not xpk or 'compression: xpk NUKE' in log, log
assert not list((W / 'cut').glob('*.arca')), 'a stopped backup must leave nothing behind'
y = W / 'y'
subprocess.run([host, 'extract', W / 'own', y], check=True, stdout=subprocess.DEVNULL)
assert tree(y) == want
assert log.count('compression: plugin XOR1') == 2, log
z = W / 'z'
(W / 'pw').write_text('sesame')
subprocess.run([host, 'extract', '--plugin-dir', ROOT / 'bin/host/plugins', '--password-file', W / 'pw', W / 'plug', z], check=True, stdout=subprocess.DEVNULL)
assert tree(z) == want
print('test_gui (%s): ok, screenshots in %s' % (machine, W))
