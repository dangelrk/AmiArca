#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""test_host.py -- tests the command line program with real files.
   test_host.py PROGRAM WORKFOLDER      (the work folder is emptied)"""
import os
import pathlib
import random
import shutil
import stat
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'tools'))
import arca_spec as spec  # noqa: E402

WIN = os.name == 'nt'

prog, W = os.path.abspath(sys.argv[1]), pathlib.Path(sys.argv[2]).resolve()


def rmtree(p):
    def writable(f, q, _):      # Windows does not delete read-only files
        os.chmod(q, stat.S_IWRITE)
        f(q)
    p = str(p)
    if WIN:
        p = '\\\\?\\' + p     # long paths
    if os.path.exists(p):
        shutil.rmtree(p, onerror=writable if WIN else None)


if W.exists():
    for x in W.rglob('*'):      # a failed run may leave read-only folders
        if not WIN and x.is_dir() and not x.is_symlink():
            x.chmod(0o755)
    rmtree(W)
W.mkdir(parents=True)
count = 0


def run(*a, rc=0, inp=''):
    global count
    count += 1
    p = subprocess.run([prog, *map(str, a)], input=inp.encode(), capture_output=True, timeout=300)
    out = (p.stdout + p.stderr).decode('utf-8').replace('\r\n', '\n')
    assert p.returncode == rc, '%s: exit code %d instead of %d\n%s' % (a, p.returncode, rc, out)
    return out


def tree(d):
    r = {}
    for p in pathlib.Path(d).rglob('*'):
        k = p.relative_to(d).as_posix()
        r[k] = os.readlink(p) if p.is_symlink() else None if p.is_dir() else p.read_bytes()
    return r


def fresh(name):
    p = W / name
    rmtree(p)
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
for opts, text in ((['--store'], 'store'), ([], 'arca fast'), (['--fast'], 'lz4 fast'), (['--best'], 'lz4 best'),
                   (['--arca'], 'arca fast'), (['--arca-normal'], 'arca normal'), (['--arca-best'], 'arca best')):
    for seg in ('50000', '840k', 'dd'):
        A, R = fresh('a'), W / 'r'
        rmtree(R)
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
assert 'segment 1 is missing' in out and 'MISSING' in out and 'MISSING' in (W / 'report.txt').read_text('utf-8')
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
assert tree(R)['y'] == b'2' and 'z' not in tree(R) and (WIN or tree(R)['back\\slash'] == b'7')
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

# ---- plugins: real files, loaded by the program
P = pathlib.Path(__file__).resolve().parent.parent / 'bin' / 'host' / 'plugins'
D = ('--plugin-dir', P)
pw = W / 'pw.txt'
pw.write_bytes('Schlüssel "1"\r\nsecond line'.encode('utf-8'))
out = run('plugins', *D)
assert 'RLE1  Run length' in out and 'XOR1  ' in out and 'asks for a password' in out and '2 packed (default)' in out
assert 'none' in run('plugins', '--plugin-dir', S)
for id_, opts in (('RLE1', ()), ('xor1', ('--password-file', pw)), ('XOR1', ('--password-file', pw, '--level', '1'))):
    A, R = fresh('a'), fresh('r')
    out = run('create', *D, *opts, '--plugin', id_, '--segment-size', '100k', S, A)
    assert 'verified' in out and 'needs the plugin ' + id_.upper() in out
    segs = sorted(A.glob('*.arca'))
    assert 'compression=plugin %s\n' % id_.upper() in (A / 'backup.sum').read_text()
    o = opts[:2]
    run('extract', *D, *o, segs[-1], R)
    assert tree(R) == want
    assert 'Grüße ß' in run('list', *D, *o, A)
    raw = b''.join(p.read_bytes() for p in segs)
    assert ('Grüße'.encode('utf-8') in raw) == (id_ == 'RLE1')
# the password is the same as the one typed on an Amiga, in ISO-8859-1
files, *_, prob, lost, end = spec.read([p.read_bytes() for p in segs], password='Schlüssel "1"'.encode('latin-1'))
assert {k.decode(): v for k, v in files.items()} == {k: v for k, v in want.items() if v is not None} and not prob
# wrong password, none, no plugin: said once, nothing written, no question without a terminal
(W / 'wrong.txt').write_text('sesame')
for o, text in (((*D, '--password-file', W / 'wrong.txt'), 'plugin XOR1: wrong password'), (D, 'plugin XOR1: no password'),
                (('--plugin-dir', S), 'plugin XOR1: not found; copy XOR1.aap')):
    R = fresh('r')
    out = run('extract', *o, A, R, rc=10)
    assert out.count(text) == 1 and not [v for v in tree(R).values() if v is not None], out
    assert 'archive is damaged or' not in out and 'try again with what is missing' in out, out
    assert text in run('list', *o, A, rc=10)
    assert 'no entry matches' not in run('extract', *o, A, fresh('r'), 'text', rc=10)
# the same password from every kind of file; those that would give another one are refused
for i, (data, text) in enumerate(((b'\xef\xbb\xbf' + 'Schlüssel "1"'.encode(), None), ('Schlüssel "1"\n'.encode('latin-1'), None),
                                  *((('Schlu\u0308ssel "1"'.encode(), None),) if sys.platform == 'darwin' else ()),
                                  ('Schlüssel "1"'.encode('utf-16'), 'UTF-16'), ('Schlüssel "1"'.encode('utf-16-le'), 'UTF-16'),
                                  ('5 €'.encode(), 'do not exist on an Amiga'), (b'x' * 256, 'too long'), (b'\n', 'is empty'))):
    f = W / ('pw%d' % i)
    f.write_bytes(data)
    out = run('verify', *D, '--password-file', f, A, rc=10 if text else 0)
    assert not text or text in out, out
assert 'cannot be opened' in run('verify', *D, '--password-file', W / 'missing', A, rc=10)
# plugin missing and a part as well: the real damage is not hidden
for id_ in ('RLE1', 'XOR1'):
    A2 = fresh('a2' + id_)
    run('create', *D, *(('--password-file', pw) if id_ == 'XOR1' else ()), '--plugin', id_, '--segment-size', '40k', S, A2)
    for cut in (None, 1, -1):           # complete, a part is missing, the end is missing
        if cut: sorted(A2.glob('*.arca'))[cut].unlink()
        for cmd in ('verify', 'list'):
            if (cmd, id_) == ('list', 'RLE1'): continue
            out = run(cmd, '--plugin-dir', S, A2, rc=10)
            assert ('archive is damaged or incomplete' in out, 'does not mean that the archive is damaged' in out) == (bool(cut), not cut), out
            assert id_ == 'RLE1' or 'could be unpacked' in out or 'could not be unpacked' in out, out
N = W / 'nocrypt'                       # a password that nobody uses is not ignored
assert 'nothing else encrypts' in run('create', '--password-file', pw, S, N, rc=20)
assert 'does not use a password' in run('create', *D, '--password-file', pw, '--plugin', 'RLE1', S, N, rc=20)
assert not N.exists()
assert 'takes no names' in run('plugins', 'foo', rc=20)
B = fresh('b')
for o, text in ((('--plugin', '../X'), 'four letters or digits'), (('--plugin', 'NONE'), 'not found'), (('--plugin', 'RLE1', '--level', '1'), 'no levels'),
                (('--plugin', 'XOR1', '--level', '3'), 'no such level'), (('--plugin', 'XOR1'), 'no password'), (('--level', '1'), 'only for --plugin'),
                (('--plugin', 'RLE1', '--fast'), 'exclude each other'), (('--store', '--plugin', 'RLE1'), 'exclude each other')):
    assert text in run('create', *D, *o, S, B, rc=20), text
assert not list(B.iterdir())
assert 'only for create' in run('list', *D, '--plugin', 'XOR1', A, rc=20) and 'only for create' in run('verify', '--level', '1', A, rc=20)
# files that are not what they say
Q = fresh('q')
(Q / 'JUNK.aap').write_bytes(b'not a library')
shutil.copy(P / 'RLE1.aap', Q / 'OTHR.aap')
out = run('plugins', '--plugin-dir', Q)
assert 'JUNK  cannot be used: plugin JUNK: cannot be loaded' in out and 'OTHR: the file has the name of another plugin' in out
# links, and small letters where the case matters
if not WIN:
    L = fresh('links')
    (L / 'rle1.aap').symlink_to(P / 'RLE1.aap')
    assert 'RLE1  Run length' in run('plugins', '--plugin-dir', L)
# never from the folder of the archive or the current one
shutil.copy(P / 'XOR1.aap', A / 'XOR1.aap')
(A / 'plugins').mkdir()
shutil.copy(P / 'XOR1.aap', A / 'plugins' / 'XOR1.aap')
cwd = os.getcwd()
os.chdir(A)
assert 'not found' in run('verify', '--plugin-dir', S, '--password-file', pw, A, rc=10)
os.chdir(cwd)
# the program that only reads can do it as well
x = subprocess.run([str(P.parent / ('amiarca-extract' + ('.exe' if WIN else ''))), 'verify', '--password-file', str(pw), str(A)], capture_output=True)
assert x.returncode == 0, x

# ---- permissions: executable and read-only survive, as does a long path
if not WIN:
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
if not WIN:                     # there symbolic links need special rights; junctions: see below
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
    (S2 / f).write_text(f, 'utf-8')
if not WIN:
    (S2 / 'lnk').symlink_to('ok')
(S2 / 'amiarca.cfg').write_bytes('# rules\r\n*.bak\r\n!keep.bak\r\n/T/\r\nä.tmp\r\n'.encode('latin-1'))
out = run('create', '--short-names', S2, S2 / 'backup', rc=5)
assert (S2 / 'backup' / 'ARCA0001.ACA').exists() and 'does not fit the Amiga: œuvre' in out and 'target folder, skipped' in out
files, dirs, *_ = spec.read([(S2 / 'backup' / 'ARCA0001.ACA').read_bytes()])
names = {k.decode() for k in files}
# case folding of patterns covers ASCII only outside the Amiga
assert names - {'Ä.tmp'} == {'keep.bak', 'd/T', 'ok', 'œuvre', 'amiarca.cfg'} and set(dirs) == {b'd'}
run('create', '--exclude-config', S2, W / 'nocfg', rc=5)
assert 'amiarca.cfg' not in run('list', W / 'nocfg')
run('create', S2, S2 / 'backup', rc=20)
run('create', S2, S2, rc=20)
run('create', W / 'missing', W / 'b', rc=20)
run('create', '--exclude', '*', '--config', S2 / 'ok', S2, W / 'b2')
run('create', '--segment-size', '5', S2, W / 'b3', rc=20)
run('verify', S2 / 'backup' / 'backup.sum')
run('verify', S2 / 'd', rc=20)
run('list', W / 'nowhere', rc=20)
run(rc=20)
assert 'AmiArca' in run('--help')
# unreadable file
if not WIN and os.geteuid():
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
# ---- only Windows
if WIN:
    import ctypes
    # names of devices, with and without extension
    E = [(1, n, b'%d' % i, 0, date, b'') for i, n in enumerate((
        b'NUL', b'aux', b'COM1', b'lpt9.x', b'CONIN$', b'CONOUT$', b'com\xb9', b'nul .txt', b'end ', b'NUL.tar.gz'))]
    A, R = fresh('a'), fresh('r')
    (A / 's').write_bytes(spec.write(E)[0])
    run('extract', A, R, rc=5)
    assert sorted(tree(R).values()) == sorted(e[2] for e in E)
    # backslash, drive and stream names do not leave the target
    for bad in (b'..\\evil', b'..\\..\\evil', b'\\evil', b'C:\\evil', b'C:evil', b'a/..\\evil', b'\\\\?\\C:\\evil', b'good:evil', b'.. /evil'):
        A, R = fresh('a'), fresh('r')
        (A / 's').write_bytes(spec.write([(1, bad, b'x', 0, date, b''), (1, b'good', b'y', 0, date, b'')])[0])
        run('extract', A, R, rc=10 if b':' in bad else 5)
        assert (R / 'good').read_bytes() == b'y'
        assert not [p for p in W.rglob('*evil*') if R not in p.parents], bad
        assert not os.path.exists('/evil') and not os.path.exists('evil'), bad
    # names that other programs avoid but Windows can store; dots and spaces at the end
    X, A, R = fresh('x'), fresh('a'), fresh('r')
    odd = {'aux.c': b'1', 'con.txt': b'2', 'foo': b'3', 'foo.': b'4', 'bar ': b'5', 'nul.d/x': b'6', 'dir./y': b'7'}
    for n, b in odd.items():
        p = '\\\\?\\%s\\%s' % (X, n.replace('/', '\\'))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f:
            f.write(b)
    run('create', X, A)
    files, *_ = spec.read([p.read_bytes() for p in A.glob('*.arca')])
    assert {k.decode(): v for k, v in files.items()} == odd
    run('extract', A, R, rc=5)
    assert sorted(v for v in tree(R).values() if v) == sorted(odd.values())
    # target that does not exist yet: nothing in the current folder
    C = fresh('cwd')
    old = os.getcwd()
    os.chdir(C)
    A = W / 'new' / 'deep'
    run('create', S, A)
    run('extract', A, W / 'new' / 'r' / 'deep')
    run('create', S, 'rel\\a')
    assert os.listdir(C) == ['rel'] and tree(W / 'new' / 'r' / 'deep') == want
    os.chdir(old)
    run('list', '\\\\?\\%s\\' % A)
    # junctions: not followed, neither in the target nor in the source
    O, A, R = fresh('outside'), fresh('a'), fresh('r')
    subprocess.run(['cmd', '/c', 'mklink', '/J', str(R / 'l'), str(O)], check=True, capture_output=True)
    (A / 's').write_bytes(spec.write([(1, b'l/f', b'x', 0, date, b'')])[0])
    run('extract', '--overwrite', A, R, rc=10)
    assert not list(O.iterdir())
    (O / 'secret').write_text('s')
    A = fresh('a')
    run('create', R, A, rc=5)
    assert 'secret' not in run('list', A)
    os.rmdir(R / 'l')
    # read-only file: saved, restored, replaced
    X, A, R = fresh('x'), fresh('a'), fresh('r')
    (X / 'ro').write_text('ro')
    (X / 'ro').chmod(stat.S_IREAD)
    run('create', X, A)
    run('extract', A, R)
    (R / 'ro').chmod(stat.S_IWRITE)
    (R / 'ro').write_text('x')
    (R / 'ro').chmod(stat.S_IREAD)
    run('extract', '--overwrite', A, R)
    assert tree(R) == {'ro': b'ro'} and not (R / 'ro').stat().st_mode & stat.S_IWRITE
    # paths far beyond 260 characters
    X, A, R = fresh('x'), fresh('a'), fresh('r')
    deep = '\\'.join('%03d' % i + 'n' * 103 for i in range(5))
    os.makedirs('\\\\?\\%s\\%s' % (X, deep))
    with open('\\\\?\\%s\\%s\\%s' % (X, deep, 'ä' * 100), 'w') as f:
        f.write('deep')
    run('create', X, A)
    for o in ((), ('--overwrite',)):
        run('extract', *o, A, R)
        with open('\\\\?\\%s\\%s\\%s' % (R, deep, 'ä' * 100)) as f:
            assert f.read() == 'deep'
    # file locked by another program
    X, A = fresh('x'), fresh('a')
    (X / 'locked').write_text('l')
    k = ctypes.WinDLL('kernel32')
    k.CreateFileW.restype = ctypes.c_void_p
    h = ctypes.c_void_p(k.CreateFileW(str(X / 'locked'), 0x80000000, 0, None, 3, 0, None))
    assert 'not readable: locked' in run('create', X, A, rc=5)
    k.CloseHandle(h)
    # characters outside the code page, backslash at the end, dates in summer and winter
    X, A, R = fresh('Ünï 日本'), W / 'Ä Ω', fresh('r')
    dates = {'winter': 1705312800, 'summer': 1721037600, 'after2038': 2300000000}
    for n, t in dates.items():
        (X / n).write_text(n)
        os.utime(X / n, (t, t))
    run('create', str(X) + '\\', str(A) + '\\')
    run('extract', str(A) + '\\', str(R) + '\\')
    assert {n: int((R / n).stat().st_mtime) for n in dates} == dates
    # the same folder in other letters and through a junction
    run('create', X, str(X).upper(), rc=20)
    subprocess.run(['cmd', '/c', 'mklink', '/J', str(W / 'link'), str(X)], check=True, capture_output=True)
    run('create', X, W / 'link', rc=20)
    os.rmdir(W / 'link')
print('test_host: %d program runs, ok' % count)
