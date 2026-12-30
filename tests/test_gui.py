#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""Operates the window of AmiArca in the emulator, on a 640 x 200 screen.

test_gui.py MACHINE AMIARCA GUI_DRIVE HOST_AMIARCA FOLDER

Screenshots end up as PNG in FOLDER. AA_LIBS=folder with
asl.library, icon.library and workbench.library: tests the file requester, too.
"""
import os, pathlib, random, shutil, struct, subprocess, sys, zlib

machine, prog, drive, host = sys.argv[1], *map(pathlib.Path, sys.argv[2:5])
W = pathlib.Path(sys.argv[5])
ROOT = pathlib.Path(__file__).resolve().parent.parent
FILES, FILES_ASL, ARCHIVE, _, PACK, MODULE, LEVEL, SEGSIZE, EXCLUDE, EXISTING, CHECK, BACKUP, RESTORE, VERIFY, LIST, STOP, LOG = range(1, 18)

shutil.rmtree(W, ignore_errors=True)
W.mkdir(parents=True)
shutil.copy(prog, W / 'AmiArca'); shutil.copy(drive, W / 'gui_drive')
S = W / 'src'
rnd = random.Random(1)
files = {'text': b'Hello Amiga\n' * 900, 'random': rnd.randbytes(70000), 'sub/deep/x': b'x' * 5000, 'sub/a.bak': b'no', 'sub/no way.txt': b'no'}
for k, v in files.items():
    (S / k).parent.mkdir(parents=True, exist_ok=True); (S / k).write_bytes(v)
big = W / 'big'; big.mkdir()
for i in range(40): (big / ('file%02d' % i)).write_bytes(rnd.randbytes(100000))
bad = W / 'bad'
subprocess.run([host, 'create', '--segment-size', '40k', S, bad], check=True, stdout=subprocess.DEVNULL)
p = sorted(bad.glob('*.arca'))[0]; d = bytearray(p.read_bytes()); d[20000] ^= 255; p.write_bytes(d)

def field(n, text): return ['click %d' % n, 'key-clear', 'type %s\\n' % text]
steps = ['open', 'shot start', *field(FILES, 'DH0:src'), *field(ARCHIVE, 'DH0:arc'), *field(EXCLUDE, '*.bak "no way.txt"'),
    'click %d' % PACK, 'click %d' % BACKUP, 'idle', 'shot backup',
    'click %d' % VERIFY, 'idle', 'shot verify', 'click %d' % LIST, 'idle', 'shot list',
    *field(FILES, 'DH0:back'), 'click %d' % RESTORE, 'button 1', 'idle',
    'type r', 'button 1', 'wait 50', 'shot ask', 'button 3', 'idle', 'shot kept',       # keep all
    'click %d' % RESTORE, 'button 2', 'idle', 'shot cancelled',
    *field(ARCHIVE, 'DH0:bad'), 'type v', 'idle', 'shot damaged',
    *field(FILES, 'DH0:big'), *field(ARCHIVE, 'DH0:cut'), 'type b', 'wait 500', 'shot running', 'click %d' % STOP, 'idle', 'shot stopped']
if os.environ.get('AA_LIBS'):
    (W / 'Libs').mkdir(); [shutil.copy(pathlib.Path(os.environ['AA_LIBS']) / l, W / 'Libs') for l in ('asl.library', 'icon.library', 'workbench.library')]
    steps += ['click %d' % FILES_ASL, 'wait 250', 'shot asl', 'asl-cancel']
steps += ['close']
text = []
for s in steps:
    if s == 'key-clear': text.append('clear')
    else: text.append(s)
(W / 'steps').write_text('\n'.join(text) + '\n', 'latin1')
env = dict(os.environ, EXTRA='ntsc_mode = 1')
r = subprocess.run([ROOT / 'tools/emu.sh', machine, W, 'Run >NIL: <NIL: gui_drive steps >DH0:drive.txt\nAmiArca\nEcho >DH0:rc.txt "$RC"\nWait 2', os.environ.get('AA_TIME', '400')], env=env)

def png(f):
    head, pal, px = f.read_bytes().split(b'\n', 2)
    w, h = map(int, head.split())
    pal = [int(c) for c in pal.split()]
    raw = b''
    for y in range(h):
        row = b''.join(bytes(((pal[c] >> s & 15) * 17) for s in (8, 4, 0)) for c in px[y * w:y * w + w])
        raw += (b'\0' + row) * 2                        # pixels are twice as high as wide
    def chunk(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    f.with_name(f.name + '.png').write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h * 2, 8, 2, 0, 0, 0)) +
                                 chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
    return w, h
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
assert all(t in log for t in ('BACKUP, result 0', 'VERIFY, result 10', 'result 20', 'MISSING: random', 'KB per second')), log
assert not list((W / 'cut').glob('*.arca')), 'a stopped backup must leave nothing behind'
print('test_gui (%s): ok, screenshots in %s' % (machine, W))
