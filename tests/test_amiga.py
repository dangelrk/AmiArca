#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""test_amiga.py -- the Amiga command line program in the emulator, together
with the PC program: exchange in both directions, long names, questions,
damage, return codes.

  tests/test_amiga.py MACHINE(a500|a1200) AMIARCA TEST_AMIFS HOST_AMIARCA FOLDER
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import arca_spec as spec

machine, prog, amifs, host, W = sys.argv[1], *map(Path, sys.argv[2:6])
shutil.rmtree(W, ignore_errors=True)
S = W / 'src'
(S / 'sub' / 'deeper').mkdir(parents=True)
(S / 'empty').mkdir()
shutil.copy(prog, W / 'AmiArcaCLI')
shutil.copy(amifs, W / 'mount')
PLUG = Path(__file__).resolve().parent.parent / 'bin'
shutil.copytree(PLUG / 'amiga/Plugins', W / 'Plugins')
(W / 'Plugins/PROG.aap').write_bytes(prog.read_bytes())         # a program is not a plugin
(W / 'Plugins/JUNK.aap').write_bytes(b'junk' * 9)
(W / 'pass').write_bytes('Schlüssel\n'.encode('latin-1'))
(W / 'wrong').write_bytes(b'sesame\n')
(W / 'pass.pc').write_text('Schlüssel\n', encoding='utf-8')
(W / 'pass.16').write_bytes('Schlüssel\n'.encode('utf-16'))
(W / 'Libs/AmiArca').mkdir(parents=True)
shutil.copy(PLUG / 'amiga/Plugins/RLE1.aap', W / 'Libs/AmiArca')         # in both drawers
(S / 'text').write_text('hello\n' * 500)
(S / 'random').write_bytes(os.urandom(70000))
(S / 'nothing').write_bytes(b'')
(S / 'sub' / 'a.bak').write_text('no')
(S / 'sub' / 'keep.bak').write_text('yes')
(S / 'sub' / 'deeper' / 'x').write_text('x' * 9999)
(S / 'amiarca.cfg').write_text('*.bak\n!keep.bak\n')


def pc(*a, rc=0):
    p = subprocess.run([str(host), *map(str, a)], capture_output=True, text=True)
    assert p.returncode == rc, (a, p.returncode, p.stdout + p.stderr)
    return p.stdout + p.stderr


PP = ('--plugin-dir', PLUG / 'host/plugins', '--password-file', W / 'pass.pc')


def tree(d):
    return {str(p.relative_to(d)): None if p.is_dir() else p.read_bytes()
            for p in sorted(d.rglob('*')) if p.suffix != '.uaem'}


want = tree(S)
del want['sub/a.bak']

# from a PC, names in UTF-8: accents, characters unknown to the Amiga, two names
# that are the same for AmigaDOS, names too long for FFS
long1, long2 = 'A rather long name that classic FFS cannot store.txt', 'A rather long name that classic FFS cannot store.doc'
date = (17895, 1080, 0)
E = [(2, 'Grüße'.encode(), b'', 0, date, b''), (1, 'Grüße/ä'.encode(), b'umlaut', 0, date, b''),
     (1, 'Grüße/日本.txt'.encode(), b'japan', 0, date, b''), (1, b'Readme', b'first', 0, date, b''),
     (1, b'README', b'second', 0, date, b''), (1, long1.encode(), b'long1', 0x40, date, b'c'),
     (1, long2.encode(), b'long2', 0, date, b''), (2, ('D' * 40).encode(), b'', 0, date, b''),
     (1, ('D' * 40 + '/inside').encode(), b'inside', 0, date, b'')]
(W / 'pc').mkdir()
(W / 'pc' / 'any').write_bytes(spec.write(E, utf8=True)[0])
pc('create', '--best', '--segment-size', '40k', S, W / 'pc2')

# FFS also cuts names when looking them up: X must not be taken for L
X, L = b'A name of exactly thirty chars', b'A name of exactly thirty chars and more'
for name, E2 in (('x', [(1, X, b'precious', 0, date, b'')]), ('l', [(1, L, b'other', 0, date, b'')]),
                 ('d', [(2, X, b'', 0, date, b''), (1, X + b'/one', b'one', 0, date, b''),
                        (2, L, b'', 0, date, b''), (1, L + b'/two', b'two', 0, date, b'')]),
                 ('s', [(1, b'Makefile', b'one', 0, date, b''), (1, b'makefile', b'two', 0, date, b'')]),   # from a case sensitive SFS
                 ('c', [(1, b'file', b'x', 0, date, b'c' * 100)])):
    (W / ('n' + name)).mkdir()
    (W / ('n' + name) / 'any').write_bytes(spec.write(E2)[0])

# damaged: one segment missing
pc('create', '--block-size', '16', '--segment-size', '15k', S, W / 'bad')
next((W / 'bad').glob('*_0002.arca')).unlink()

# read-protected
(W / 'np').mkdir()
(W / 'np' / 'any').write_bytes(spec.write([(1, b'secret', b'protected', 8, date, b'')])[0])

script, n = [], 0


def do(cmd, rc, answer=''):
    """one call; output in N.txt, return code compared by the Shell"""
    global n
    n += 1
    (W / ('%d.in' % n)).write_text(answer)
    script.append('AmiArcaCLI <DH0:%d.in >DH0:%d.txt %s' % (n, n, cmd))
    script.append('Echo >>DH0:rc.txt "$RC"')
    codes.append((cmd, rc))
    return n


codes = []
script.append('mount only')
backup = do('BACKUP src arc SEGSIZE 40k STATS', 0)
do('VERIFY arc/backup_0002.arca', 0)
listing = do('LIST arc', 0)
do('RESTORE arc back STATS', 0)
again = do('RESTORE arc back NOASK', 5)
do('RESTORE arc back OVERWRITE', 0)
do('RESTORE arc one sub/deeper/x text', 0)
do('RESTORE arc one no/such/file', 10)
do('BACKUP src arc', 20)
do('BACKUP src', 20)
do('BACKUP src arc2 PACK WHAT', 20)
do('BACKUP src arc2 PACK ARCA LEVEL 4', 20)
for l in '123': do('BACKUP src own%s PACK ARCA LEVEL %s SEGSIZE 40k' % (l, l), 0)
do('RESTORE own3 ownback', 0)
do('BACKUP missing arc2', 20)
do('LIST src', 20)
do('NONSENSE', 20)
do('RESTORE pc2 back2', 0)
bad = do('RESTORE bad back3 NOASK REPORT DH0:report', 10)
stop = do('RESTORE pc TST: NOASK', 20)
short = do('RESTORE pc TST:s LONGNAMES SHORTEN', 10)
do('LIST pc', 0)
skip = do('RESTORE pc TST:k LONGNAMES SKIP', 10)
over = do('RESTORE pc TST:s LONGNAMES SHORTEN OVERWRITE', 10)
do('BACKUP TST:s arcs NOASK', 0)
do('BACKUP TST:k arck NOASK', 0)
do('BACKUP src TST:deep/er/arc SHORTNAMES EXCLUDE text random', 0)
do('RESTORE TST:deep/er/arc back4', 0)
do('RESTORE nx TST:f', 0)
cutf = do('RESTORE nl TST:f LONGNAMES SKIP OVERWRITE NOASK', 10)
do('BACKUP TST:f arcf', 0)
cutd = do('RESTORE nd TST:d LONGNAMES SKIP NOASK', 10)
do('RESTORE nx "TST:d/%s"' % L.decode(), 20)
do('BACKUP "TST:d/%s" arcn' % L.decode(), 20)
do('BACKUP TST:d arcd', 0)
do('RESTORE nc meta', 5)
do('RESTORE arc one2 text nosuch', 5)
case = do('RESTORE ns TST:case OVERWRITE', 10)
do('RESTORE ns TST:case OVERWRITE', 10)
do('BACKUP TST:case arccase', 0)
do('RESTORE np TST:prot', 0)
do('BACKUP TST:prot arcp', 0)               # the protection is lifted ...
protected = do('BACKUP TST:prot arcp2 SKIPPROTECTED', 5)        # ... and was put back
nocfg = do('BACKUP src arcnc EXCLUDECONFIG', 0)
pc('create', *PP, '--plugin', 'XOR1', '--segment-size', '40k', S, W / 'arcpx')
plugins = do('PLUGINS', 0)
rle = do('BACKUP src arcr PLUGIN rle1 SEGSIZE 40k STATS', 0)
do('RESTORE arcr backr', 0)
xor = do('BACKUP src arcx PLUGIN XOR1 PASSFILE pass SEGSIZE 40k STATS', 0)
do('RESTORE arcx backx PASSFILE pass STATS', 0)
do('RESTORE arcpx backpx PASSFILE pass', 0)
do('LIST arcx PASSFILE pass', 0)
wrong = do('RESTORE arcx backw PASSFILE wrong NOASK', 10)
nopass = do('VERIFY arcx NOASK', 10)
utf8 = do('VERIFY arcx PASSFILE pass.pc', 0)         # the same file as on the PC
utf16 = do('VERIFY arcx PASSFILE pass.16', 10)
nofile = do('VERIFY arcx PASSFILE missing', 10)
do('RESTORE arcx backs text PASSFILE pass', 0)
none = do('BACKUP src arcq PLUGIN NONE', 20)
do('BACKUP src arcq PLUGIN XOR1 LEVEL 3 PASSFILE pass', 20)
do('BACKUP src arcq PLUGIN RLE1 PACK FAST', 20)
do('BACKUP src arcq PLUGIN PROG', 20)
nocrypt = do('BACKUP src arcq PASSFILE pass', 20)
nocrypt2 = do('BACKUP src arcq PLUGIN RLE1 PASSFILE pass', 20)

env = dict(os.environ, RETRY=os.environ.get('RETRY', '8'), STALL='40')
r = subprocess.run([str(Path(__file__).resolve().parent.parent / 'tools' / 'emu.sh'), machine, str(W),
                    '\n'.join(script), os.environ.get('AA_TIME', '500')], env=env, stdout=subprocess.PIPE, text=True)
got = (W / 'rc.txt').read_text().split()
text = {i: (W / ('%d.txt' % i)).read_text('latin-1') if (W / ('%d.txt' % i)).exists() else '' for i in range(1, n + 1)}
if '-v' in sys.argv:
    for i in text:
        print('---', i, codes[i - 1], got[i - 1:i])
        print(text[i])
bad_rc = [(i + 1, c, g) for i, ((c, rc), g) in enumerate(zip(codes, got)) if str(rc) != g]
assert len(got) == n and not bad_rc, (len(got), n, bad_rc, r.stdout, [text[i] for i, _, _ in bad_rc][:3])

assert tree(W / 'back') == want and tree(W / 'back2') == want
assert tree(W / 'one') == {k: want[k] for k in ('sub', 'sub/deeper', 'sub/deeper/x', 'text')}
assert 'still in use 0' in text[backup] and 'Archive verified' in text[backup]
assert 'compression: ' + ('lz4 fast' if machine == 'a500' else 'arca fast') in text[backup], text[backup]      # the preset
assert 'exists, skipped: sub/deeper/x' in text[again]
pc('extract', W / 'arc', W / 'host')
assert tree(W / 'host') == want
assert 'Saved from: ' in pc('list', W / 'arc') and 'sub/keep.bak' in text[listing]
pc('extract', W / 'arcp', W / 'hp')
assert tree(W / 'hp') == {'secret': b'protected'} and 'secret' in text[protected], text[protected]
assert spec.read([(W / 'arcp/backup_0001.arca').read_bytes()])[0], 'spec'
assert 'amiarca.cfg' in text[listing] and 'amiarca.cfg' not in pc('list', W / 'arcnc')
got = tree(W / 'back3')
assert 'segment 2 is missing' in text[bad] and all(want[k] == v for k, v in got.items())
report = (W / 'report').read_text('latin-1')
assert all(('MISSING: ' + k in report or 'DAMAGED, not restored: ' + k in report) for k in want if k not in got)

assert 'names of up to 30 characters' in text[stop] and long1 in text[stop] and 'nothing was restored' in text[stop]
assert text[short].count('name changed for this file system') == 4
assert 'could not be created: README' in text[short] and 'could not be created: README' in text[over]
pc('extract', W / 'arcs', W / 'hs')
t = tree(W / 'hs')
assert t['Readme'] == b'first' and t['Grüße/ä'] == b'umlaut' and sorted(v for v in t.values() if v) == \
    sorted([b'first', b'umlaut', b'japan', b'long1', b'long2', b'inside'])
assert all(len(x) <= 30 for k in t for x in k.split('/'))
pc('extract', W / 'arck', W / 'hk')
t = tree(W / 'hk')
assert sorted(v for v in t.values() if v) == [b'first', b'japan', b'umlaut']
assert sorted(tree(W / 'back4')) == ['amiarca.cfg', 'empty', 'nothing', 'sub', 'sub/deeper', 'sub/deeper/x', 'sub/keep.bak']
for a, w in (('arcf', {X.decode(): b'precious'}), ('arcd', {X.decode(): None, X.decode() + '/one': b'one'})):
    pc('extract', W / a, W / ('h' + a))
    assert tree(W / ('h' + a)) == w, tree(W / ('h' + a))
assert 'could not be created: makefile' in text[case]
pc('extract', W / 'arccase', W / 'hcase')
assert tree(W / 'hcase') == {'Makefile': b'one'}
assert 'RLE1  Run length' in text[plugins] and '2 packed (default)' in text[plugins] and text[plugins].count('cannot be used') == 2 and text[plugins].count('RLE1') == 1, text[plugins]
assert 'not found in PROGDIR:Plugins or LIBS:AmiArca' in text[none], text[none]
assert 'nothing else encrypts' in text[nocrypt] and 'does not use a password' in text[nocrypt2], (text[nocrypt], text[nocrypt2])

# like the boot disk: no drawer Libs, so LIBS: is the root, and LIBS:AmiArca is a program
V = W.parent / (W.name + '-root')
shutil.rmtree(V, ignore_errors=True); V.mkdir()
shutil.copy(prog, V / 'AmiArca'); shutil.copytree(W / 'arcpx', V / 'arcpx')
subprocess.run([str(Path(__file__).resolve().parent.parent / 'tools' / 'emu.sh'), machine, str(V),
                'AmiArca <NIL: >DH0:1.txt VERIFY arcpx NOASK\nEcho >DH0:rc.txt "$RC"', '100'], env=env, stdout=subprocess.PIPE, check=True)
root = (V / '1.txt').read_text('latin-1')
assert 'XOR1: not found in' in root and 'cannot be loaded' not in root and (V / 'rc.txt').read_text().split() == ['10'], root
assert 'UTF-16' in text[utf16] and 'cannot be opened' in text[nofile]
for i in (wrong, nopass): assert 'archive is damaged or' not in text[i] and 'try again with what is missing' in text[i], text[i]
assert tree(W / 'backs') == {'text': want['text']}
assert 'compression: plugin RLE1' in text[rle] and 'still in use 0' in text[rle] and 'still in use 0' in text[xor]
for d in ('backr', 'backx', 'backpx'):
    assert tree(W / d) == want, d
assert 'plugin XOR1: wrong password' in text[wrong] and 'plugin XOR1: no password' in text[nopass] and not (W / 'arcq').exists()
for a in ('arcr', 'arcx'):
    pc('extract', *PP, W / a, W / ('h' + a))
    assert tree(W / ('h' + a)) == want, a
print('test_amiga (%s): %d program runs, ok' % (machine, n))
