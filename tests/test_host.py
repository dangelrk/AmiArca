#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""test_host.py -- tests the command line program with real files.
   test_host.py PROGRAM WORKFOLDER      (the work folder is emptied)"""
import os
import pathlib
import random
import shutil
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'tools'))
import arca_spec as spec  # noqa: E402

prog, W = os.path.abspath(sys.argv[1]), pathlib.Path(sys.argv[2]).resolve()
if W.exists():
    for x in W.rglob('*'):      # a failed run may leave read-only folders
        if x.is_dir() and not x.is_symlink():
            x.chmod(0o755)
    shutil.rmtree(W)
W.mkdir(parents=True)
count = 0


def run(*a, rc=0, inp=''):
    global count
    count += 1
    p = subprocess.run([prog, *map(str, a)], input=inp.encode(), capture_output=True, timeout=300)
    out = (p.stdout + p.stderr).decode('utf-8')
    assert p.returncode == rc, '%s: exit code %d instead of %d\n%s' % (a, p.returncode, rc, out)
    return out


def tree(d):
    r = {}
    for p in pathlib.Path(d).rglob('*'):
        k = str(p.relative_to(d))
        r[k] = os.readlink(p) if p.is_symlink() else None if p.is_dir() else p.read_bytes()
    return r


def fresh(name):
    p = W / name
    shutil.rmtree(p, ignore_errors=True)
    p.mkdir()
    return p


# ---- source
rnd = random.Random(4)
S = fresh('src')
for i in range(40):
    d = S / ('dir%d' % (i % 5)) / ('sub' if i % 3 == 0 else '')
    d.mkdir(parents=True, exist_ok=True)
    n = rnd.choice((0, 1, 700, 20000, 150000))
    (d / ('file%d.dat' % i)).write_bytes(bytes(rnd.choice(b'abcdefg ') for _ in range(n // 2)) + rnd.randbytes(n - n // 2))
(S / 'empty').mkdir()
(S / 'Grüße ß').write_text('umlaut')
os.utime(S / 'Grüße ß', (1000000000, 1000000000))
os.utime(S / 'dir1', (1100000000, 1100000000))
want = tree(S)

# ---- round trips, any part of the archive as argument
for opts, text in ((['--store'], 'store'), ([], 'lz4 fast'), (['--fast'], 'lz4 fast'), (['--best'], 'lz4 best')):
    for seg in ('50000', '840k', 'dd'):
        A, R = fresh('a'), W / 'r'
        shutil.rmtree(R, ignore_errors=True)
        assert 'verified' in run('create', *opts, '--segment-size', seg, S, A)
        segs = sorted(A.glob('*.arca'))
        assert all(p.stat().st_size <= 860160 for p in segs)
        assert 'compression=%s\n' % text in (A / 'backup.sum').read_text()
        run('extract', rnd.choice(segs), R)
        assert tree(R) == want
        assert (R / 'Grüße ß').stat().st_mtime == 1000000000 and (R / 'dir1').stat().st_mtime == 1100000000
        for p in (segs[0], segs[-1], A):
            out = run('list', p)
            assert 'compression: ' + text in out and 'Grüße ß' in out and '2001-09-09' in out
        run('verify', segs[len(segs) // 2])
        # the independent reader agrees
        files, dirs, prob, lost, end = spec.read([p.read_bytes() for p in segs])
        assert {k.decode(): v for k, v in files.items()} == {k: v for k, v in want.items() if v is not None}
        assert not prob and not lost and b'empty' in dirs

# ---- damage: first segment gone, first header destroyed, one block broken
A = fresh('a')
run('create', '--segment-size', '100000', S, A)
segs = sorted(A.glob('*.arca'))
keep = {p: p.read_bytes() for p in segs}
segs[0].unlink()
R = fresh('r')
out = run('extract', '--report', W / 'report.txt', segs[3], R, rc=10)
got = tree(R)
assert 'segment 1 is missing' in out and 'MISSING' in out and 'MISSING' in (W / 'report.txt').read_text()
assert len(got) > 10 and all(want[k] == v for k, v in got.items())
gone = [k for k in want if k not in got]
assert gone and all(k in out for k in gone)
# supplied on request only with a terminal; without one it must not hang
segs[0].write_bytes(b'\0' * 64 + keep[segs[0]][64:])
R = fresh('r')
assert 'header damaged' in run('extract', segs[0], R, rc=10) and tree(R) == want
x = bytearray(keep[segs[2]]); x[30000] ^= 1
segs[0].write_bytes(keep[segs[0]]); segs[2].write_bytes(x)
R = fresh('r')
run('verify', A, rc=10)
out = run('extract', '--keep-damaged', A, R, rc=10)
got = tree(R)
assert any(k.endswith('.damaged') for k in got)
for k, v in got.items():
    if k.endswith('.damaged'):
        w = want[k[:-8]]
        assert k[:-8] not in got and len(v) <= len(w) and all(a == b or not a for a, b in zip(v, w))
    else:
        assert want[k] == v
# single segment, header destroyed
A = fresh('a')
run('create', S, A)
p = next(A.glob('*.arca')); b = bytearray(p.read_bytes()); b[:64] = os.urandom(64); p.write_bytes(b)
R = fresh('r')
run('extract', p, R, rc=10)
assert tree(R) == want

# ---- selection, existing files, metadata, names from the Amiga
A = fresh('a')
date = (17895, 1080, 0)
E = [(2, b'Gr\xfc\xdfe', b'', 0, date, b'Ordner'), (1, b'Gr\xfc\xdfe/x', b'1', 5, date, b'Kommentar \xe4'), (1, b'y', b'2', 0, date, b''),
     (3, b'z', b'SYS:C', 0, date, b''), (1, b'CON.txt', b'3', 0, date, b''), (1, b'a?b*', b'4', 0, date, b''), (1, b'a?b<', b'5', 0, date, b''),
     (1, b'dot.', b'6', 0, date, b''), (1, b'back\\slash', b'7', 0, date, b'')]
(A / 's').write_bytes(spec.write(E)[0])
R = fresh('r')
run('extract', A, R, 'Grüße/')
assert tree(R) == {'Grüße': None, 'Grüße/x': b'1'}
R = fresh('r')
assert 'soft link not created: z' in run('extract', '--metadata', W / 'meta.tsv', A, R, rc=5)
assert tree(R)['y'] == b'2' and 'z' not in tree(R) and tree(R)['back\\slash'] == b'7'
assert 'Grüße/x\t00000005\t17895 1080 0\t-\tKommentar ä' in (W / 'meta.tsv').read_text('utf-8')
(R / 'y').write_text('mine')
assert 'exists, skipped: y' in run('extract', A, R, rc=5) and (R / 'y').read_text() == 'mine'
run('extract', '--overwrite', A, R, rc=5)
assert (R / 'y').read_text() == '2'
run('extract', A, R, 'nothing', rc=10)
R = fresh('r')
out = run('extract', '--windows-names', A, R, rc=5)
assert out.count('name changed for this system') == 5 and 'system: CON.txt\n    -> ' in out
assert not (R / 'Grüße' / 'x').stat().st_mode & 0o222     # w bit set on the Amiga: read-only
assert (R / 'y').stat().st_mode & 0o200
t = tree(R)
assert len(t) == 8 and sorted(v for v in t.values() if v) == [b'1', b'2', b'3', b'4', b'5', b'6', b'7']
for k in t:
    n = k.split('/')[-1]
    assert not set(n) & set('<>:"\\|?*') and n[-1] not in '. ' and n.upper().split('.')[0] != 'CON'

# ---- permissions: executable and read-only survive, as does a long path
S3, A, R = fresh('src3'), fresh('a'), fresh('r')
for f, m in (('tool', 0o755), ('readonly', 0o444), ('plain', 0o644), ('d/private', 0o600)):
    (S3 / f).parent.mkdir(exist_ok=True)
    (S3 / f).write_text(f)
    (S3 / f).chmod(m)
long = S3 / '/'.join('%03d' % i + 'n' * 103 for i in range(5))
long.mkdir(parents=True)
(long / ('ä' * 100)).write_text('deep')
(S3 / 'd').chmod(0o555)
run('create', S3, A)
assert '----r-e-' in run('list', A)
run('extract', A, R)
assert tree(R) == tree(S3)
for f in ('tool', 'readonly', 'plain', 'd/private', 'd'):
    assert (R / f).stat().st_mode == (S3 / f).stat().st_mode, f
(R / 'readonly').chmod(0o644); (R / 'readonly').write_text('x'); (R / 'readonly').chmod(0o444)
run('extract', '--overwrite', A, R, 'readonly')
assert (R / 'readonly').read_text() == 'readonly' and not (R / 'readonly').stat().st_mode & 0o222
for x in (S3, R):
    (x / 'd').chmod(0o755)

# ---- hostile archives
O = fresh('outside')
for bad in (b'../evil', b'/evil', b'a/../../evil', b'a//evil', b'DH0:evil', b'a/./evil', b'evil\n', b'\x1b[2Jevil'):
    A, R = fresh('a'), fresh('r')
    (A / 's').write_bytes(spec.write([(1, bad, b'x', 0, date, b''), (1, b'good', b'y', 0, date, b'')])[0])
    out = run('extract', A, R, rc=10)
    assert tree(R) == {'good': b'y'} and '\x1b' not in out
    run('list', A, rc=0)
assert not list(W.rglob('*evil*'))
# link in the archive and a file "below" it; link already in the target
A, R = fresh('a'), fresh('r')
(A / 's').write_bytes(spec.write([(3, b'l', str(O).encode(), 0, date, b''), (1, b'l/f', b'x', 0, date, b'')])[0])
run('extract', A, R, rc=5)
assert not list(O.iterdir()) and not (R / 'l').is_symlink()
R = fresh('r')
(R / 'l').symlink_to(O)
run('extract', '--overwrite', A, R, rc=10)
assert not list(O.iterdir())
# target file is a link: neither followed nor replaced
A, R = fresh('a'), fresh('r')
(O / 'victim').write_text('safe')
(A / 's').write_bytes(spec.write([(1, b'f', b'x', 0, date, b'')])[0])
(R / 'f').symlink_to(O / 'victim')
run('extract', '--overwrite', A, R, rc=10)
assert (O / 'victim').read_text() == 'safe' and (R / 'f').is_symlink()
# two names that are one file on this system: the first must survive
A, R = fresh('a'), fresh('r')
(A / 's').write_bytes(spec.write([(1, b'Name', b'1', 0, date, b''), (1, b'NAME', b'2', 0, date, b'')])[0])
same = (W / 'SRC').exists()
run('extract', '--overwrite', A, R, rc=10 if same else 0)
assert (R / 'Name').read_text() == '1'

# ---- creating: exclusions, links, target inside source, refusals
S2 = fresh('src2')
for f in ('a.bak', 'keep.bak', 'T/x', 'd/T', 'Ä.tmp', 'ok', 'œuvre'):
    (S2 / f).parent.mkdir(exist_ok=True)
    (S2 / f).write_text(f)
(S2 / 'lnk').symlink_to('ok')
(S2 / 'amiarca.cfg').write_bytes('# rules\r\n*.bak\r\n!keep.bak\r\n/T/\r\nä.tmp\r\n'.encode('latin-1'))
out = run('create', '--short-names', S2, S2 / 'backup', rc=5)
assert (S2 / 'backup' / 'ARCA0001.ACA').exists() and 'does not fit the Amiga: œuvre' in out and 'target folder, skipped' in out
files, dirs, *_ = spec.read([(S2 / 'backup' / 'ARCA0001.ACA').read_bytes()])
names = {k.decode() for k in files}
# case folding of patterns covers ASCII only outside the Amiga
assert names - {'Ä.tmp'} == {'keep.bak', 'd/T', 'ok', 'œuvre'} and set(dirs) == {b'd'}
run('create', S2, S2 / 'backup', rc=20)
run('create', S2, S2, rc=20)
run('create', W / 'missing', W / 'b', rc=20)
run('create', '--exclude', '*', '--config', S2 / 'ok', '--include-config', S2, W / 'b2')
run('create', '--segment-size', '5', S2, W / 'b3', rc=20)
run('verify', S2 / 'backup' / 'backup.sum')
run('verify', S2 / 'd', rc=20)
run('list', W / 'nowhere', rc=20)
run(rc=20)
assert 'AmiArca' in run('--help')
# unreadable file
if os.geteuid():
    (S2 / 'ok').chmod(0)
    assert 'not readable: ok' in run('create', S2, W / 'b4', rc=5)
    (S2 / 'ok').chmod(0o644)

# packed on the Amiga by XPK and PowerPacker (tests/data), the same files as with LZ4
DATA = pathlib.Path(__file__).resolve().parent / 'data'
for m, text in (('lz4', 'lz4 fast'), ('rake', 'xpk RAKE'), ('nuke', 'xpk NUKE'), ('pp', 'powerpacker mediocre')):
    d = W / ('unxpk-' + m); d.mkdir(); shutil.copy(DATA / (m + '.arca'), d)
    assert 'compression: ' + text in run('verify', d)
    run('extract', d, W / ('unxpk-out-' + m))
    got = {p.name: p.read_bytes() for p in (W / ('unxpk-out-' + m)).iterdir()}
    if m == 'lz4': same = got
    assert got == same and len(got) == 4, m

print('test_host: %d program runs, ok' % count)
