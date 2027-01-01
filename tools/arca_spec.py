#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""arca_spec.py -- executable version of docs/archive-format.md.

Not a program for users: a deliberately simple writer and reader to check the
specification and to produce examples. Everything in memory.

  arca_spec.py selftest     round trips, missing segments, damaged bytes
  arca_spec.py check FOLDER  check an archive of test_core against contents.txt
  arca_spec.py export FOLDER write archives and list*.txt for test_core
  arca_spec.py example      the example archive of the specification as a hex dump
"""
import functools
import pathlib
import random
import struct
import sys
import zlib

NONE32 = 0xFFFFFFFF
STORE, LZ4, ARCA, PLUGIN = 0, 1, 2, 5
crc = zlib.crc32


class Bad(Exception):
    pass


# ---------------------------------------------------------------- writer
def rec(kind, num, body):
    return struct.pack('>BBHII', 0xAA, kind, 0, num, len(body)) + body


def tlv(i, data):
    return struct.pack('>HH', i, len(data)) + data


@functools.lru_cache(None)
def lz4(d):
    """simplest packer for the LZ4 block format"""
    out, seen, i, lit = bytearray(), {}, 0, 0

    def run(n):
        n -= 15
        while n >= 255:
            out.append(255); n -= 255
        out.append(n)

    def seq(end, off, ml):
        n = end - lit
        out.append(min(n, 15) << 4 | (min(ml - 4, 15) if off else 0))
        if n >= 15:
            run(n)
        out.extend(d[lit:end])
        if off:
            out.extend((off & 255, off >> 8))
            if ml - 4 >= 15:
                run(ml - 4)

    while i + 12 <= len(d):
        k = d[i:i + 4]
        j = seen.get(k)
        seen[k] = i
        if j is None or i - j > 65535:
            i += 1
            continue
        n = 4
        while i + n < len(d) - 5 and d[i + n] == d[j + n]:
            n += 1
        seq(i, i - j, n)
        i += n
        lit = i
    seq(len(d), 0, 0)
    return bytes(out)


def write(entries, blocksize=65536, segsize=840000, method=LZ4, arcid=0x0123456789ABCDEF, info=b'', utf8=False):
    """entries: (kind, path, contents, protection, date(3), comment)"""
    blocks, buf = [], bytearray()          # (kind, raw data)

    def flush(kind):
        if buf:
            blocks.append((kind, bytes(buf)))
            buf.clear()

    def put(r, kind=1):
        if len(buf) + len(r) > blocksize:
            flush(kind)
        buf.extend(r)

    put(rec(1, 0, info))
    cat, total = [], 0
    for num, (kind, path, data, prot, date, comment) in enumerate(entries, 1):
        extra = tlv(0x8001, comment) if comment else b''
        if kind == 3:
            extra = tlv(1, data) + extra
        size = len(data) if kind == 1 else 0
        total += size
        r = rec(2, num, struct.pack('>BBHIIIIQ', kind, int(utf8), len(path), prot, *date, size) + path + extra)
        if len(buf) + len(r) > blocksize:
            flush(1)
        cat.append((len(blocks), len(buf), size, prot, date, kind, path))
        buf.extend(r)
        if kind == 1:
            pos = 0
            while pos < size:
                room = blocksize - len(buf) - 20
                if room < 1:
                    flush(1)
                    continue
                part = data[pos:pos + room]
                put(rec(3, num, struct.pack('>Q', pos) + part))
                pos += len(part)
            put(rec(4, num, struct.pack('>QI', size, 0)))
    flush(1)
    ndata = len(blocks)

    stream, starts = bytearray(), []

    def emit(kind, raw):
        stored, m = raw, STORE
        if method == LZ4 and kind != 3:
            z = lz4(raw)
            if len(z) < len(raw):
                stored, m = z, LZ4
        starts.append(len(stream))
        h = b'AAbk' + struct.pack('>BBHIIIII', kind, m, 0, len(starts) - 1, len(raw), len(stored),
                                  arcid & NONE32, crc(raw))
        stream.extend(h + struct.pack('>I', crc(h)) + stored)

    for kind, raw in blocks:
        emit(kind, raw)
    blocks.clear()
    for num, (b, off, size, prot, date, kind, path) in enumerate(cat, 1):
        put(rec(16, num, struct.pack('>QIIQIIIIBBH', starts[b], off, 0, size, prot, *date, kind, int(utf8), len(path)) + path), 2)
    flush(2)
    catpos = len(stream)
    for kind, raw in blocks:
        emit(kind, raw)
    # segment limits: never split the end block (96 bytes)
    room = segsize - 80
    cuts, pos = [], 0
    while len(stream) - pos > room:
        cuts.append((pos, pos + room))
        pos += room
    if len(stream) - pos + 96 > room:
        cuts.append((pos, len(stream)))
        pos = len(stream)
    cuts.append((pos, len(stream) + 96))
    ncat = len(blocks)
    emit(3, struct.pack('>QQIIIIQQIIII', catpos, len(stream) - catpos, ncat, ndata, len(cat),
                        len(cuts), len(stream) + 96, total, 0, *(entries[0][4] if entries else (0, 0, 0))))
    segs = []
    for n, (a, b) in enumerate(cuts, 1):
        first = next((s - a for s in starts if a <= s < b), NONE32)
        h = b'AmiArca\x1a' + struct.pack('>HHIIQIQIIIII', 1, 64, 0, 0, arcid, n, a, first, blocksize, segsize,
                                      1 | 1 << method, 0)
        s = h + struct.pack('>I', crc(h)) + stream[a:b]
        s += b'AAsf' + struct.pack('>II', b - a, n == len(cuts))
        segs.append(bytes(s + struct.pack('>I', crc(s))))
        assert len(segs[-1]) <= segsize
    return segs


# ------------------------------------------------------------------- reader
def unlz4(s, cap):
    out, i = bytearray(), 0
    def ext(n):
        nonlocal i
        if n == 15:
            while True:
                b = s[i]; i += 1; n += b
                if b != 255:
                    break
        return n
    while True:
        t = s[i]; i += 1
        n = ext(t >> 4)
        if i + n > len(s):
            raise Bad('LZ4')
        out += s[i:i + n]; i += n
        if i == len(s):
            break
        off = s[i] | s[i + 1] << 8; i += 2
        n = ext(t & 15) + 4
        if not 0 < off <= len(out) or len(out) + n > cap:
            raise Bad('LZ4')
        for _ in range(n):
            out.append(out[-off])
    return bytes(out)


def codes(lens, limit):
    """canonical Huffman codes: {(length, code): symbol}"""
    used = sorted((l, i) for i, l in enumerate(lens) if l)
    if not used:
        return {}
    if used[-1][0] > limit:
        raise Bad('arca: code length')
    if len(used) == 1:
        if used[0][0] != 1:
            raise Bad('arca: code length')
        return {(1, 0): used[0][1], (1, 1): used[0][1]}
    d, code, last = {}, 0, 0
    for l, i in used:
        code <<= l - last
        last = l
        d[l, code] = i
        code += 1
    if code != 1 << last:
        raise Bad('arca: incomplete code')
    return d


def unarca(s, cap):
    """method 2, section 4a"""
    out, at, dist = bytearray(), 0, 1
    nib = lambda b: [n for x in b for n in (x >> 4, x & 15)]
    while at < len(s):
        nq, words, tail = struct.unpack_from('>HHH', s + bytes(6), at)
        huff, nq = nq >> 15, nq & 0x7FFF
        lens = [nib(s[at + 6 + 17 * k:at + 23 + 17 * k]) for k in range(3)]
        if nq > 4096 or s[at + 57] or any(any(l[32:]) for l in lens):
            raise Bad('arca: header')
        tabs = [codes(l, 8) for l in lens]
        at += 58
        if huff:
            lit = codes(nib(s[at:at + 128]), 11)
            at += 128
        end = at + 2 * words
        if end > len(s):
            raise Bad('arca: bit stream')
        bits, pos, lp = ''.join(format(x, '08b') for x in s[at:end]), 0, end

        def symbol(t):
            nonlocal pos
            for n in range(1, 12):
                if (n, int(bits[pos:pos + n] or '0', 2)) in t and pos + n <= len(bits):
                    pos += n
                    return t[n, int(bits[pos - n:pos], 2)]
            raise Bad('arca: code')

        def value(t):
            nonlocal pos
            v = symbol(t)
            if v < 4:
                return v
            x = v // 2 - 1
            pos += x
            if pos > len(bits):
                raise Bad('arca: bits')
            return ((2 | v & 1) << x) + int(bits[pos - x:pos], 2)

        def literals(n):
            nonlocal lp
            if len(out) + n > cap:
                raise Bad('arca: length')
            if huff:
                out.extend(symbol(lit) for _ in range(n))
            else:
                if lp + n > len(s):
                    raise Bad('arca: literals')
                out.extend(s[lp:lp + n])
                lp += n

        for _ in range(nq):
            literals(value(tabs[0]))
            n = value(tabs[1]) + 2
            dist = value(tabs[2]) or dist
            if dist > len(out) or len(out) + n > cap:
                raise Bad('arca: copy')
            for _ in range(n):
                out.append(out[-dist])
        literals(tail)
        if not 17 <= len(bits) - pos <= 32 or '1' in bits[pos:]:
            raise Bad('arca: end')
        at = lp + (lp - end & 1)
    return bytes(out)


def rle1(s, num, c, password, kind, aid):
    out, i = bytearray(), 0
    while i < len(s):
        k = s[i]
        i += 1
        if k < 128:
            out += s[i:i + k + 1]
            i += k + 1
        else:
            out += s[i:i + 1] * (k - 125)
            i += 1
    return bytes(out), c


def xor1(s, num, c, password, kind, aid):
    """demo plugin with a password, plugins/xor1.c"""
    def step(x):
        x ^= x << 13 & NONE32
        x ^= x >> 17
        return x ^ x << 5 & NONE32
    key = 0x12345678
    for p in password:
        key = step(key ^ p) + 1 & NONE32
    x = (step(key ^ int.from_bytes(s[:4], 'big') or 1) ^ num) or 1
    x = (step(x) ^ aid & NONE32 ^ kind << 28) or 1
    d = bytearray()
    for b in s[4:]:
        x = step(x)
        d.append(b ^ x >> 11 & 255)
    return (bytes(d[8:]) if not d[0] else ('arca', bytes(d[8:]))), int.from_bytes(d[4:8], 'big')


PLUGINS = {b'RLE1': rle1, b'XOR1': xor1}


def unplug(s, n, num, c, password, kind, aid):
    """method 5: -> raw data, CRC32 they must have"""
    if len(s) < 13 or struct.unpack('>I', s[:4])[0] != crc(s[4:]) or s[4:8] not in PLUGINS or s[8:12] != b'\0\1\0\0':
        raise Bad('plugin')
    r, c = PLUGINS[s[4:8]](s[12:], num, c, password, kind, aid)
    return (unarca(r[1], n) if isinstance(r, tuple) else r), c


def unpack(m, s, n):
    try:
        if m == STORE:
            r = s
        elif m == LZ4:
            r = unlz4(s, n)
        elif m == ARCA:
            r = unarca(s, n)
        else:
            raise Bad('method')
    except IndexError as e:
        raise Bad(str(e))
    if len(r) != n:
        raise Bad('length')
    return r


def path_ok(p):
    if not p or len(p) > 2048 or any(c < 32 or c == 127 or c == 58 for c in p):
        return False
    parts = p.split(b'/')
    return len(parts) <= 128 and all(x not in (b'', b'.', b'..') and len(x) <= 255 for x in parts)


def blockhead(s, i, bs, ident):
    h = s[i:i + 32]
    if len(h) < 32 or h[:4] != b'AAbk' or crc(h[:28]) != struct.unpack('>I', h[28:])[0]:
        return None
    kind, m, flags, num, raw, stored, aid, c = struct.unpack('>BBHIIIII', h[4:28])
    if aid != ident & NONE32 or flags or not 1 <= raw <= bs or not 1 <= stored <= raw + 256 * (m == PLUGIN) or (m == STORE and stored != raw):
        return None
    return kind, m, num, raw, stored, c


def read(segs, password=b'sesame'):
    """-> (files {path: contents}, folders, problems [text], lost, end)"""
    known, problems, bs, ident = {}, [], None, None
    for s in segs:
        if len(s) < 80 or s[:8] != b'AmiArca\x1a' or crc(s[:60]) != struct.unpack('>I', s[60:64])[0]:
            problems.append('segment header damaged')
            continue
        ver, hl, crit, _, aid, n, pos, first, b, _, methods, _ = struct.unpack('>HHIIQIQIIIII', s[8:60])
        if ver != 1 or hl != 64 or crit & ~1 or b not in (16384, 32768, 65536):
            raise Bad('unknown version')
        if methods & ~(1 << STORE | 1 << LZ4 | 1 << ARCA | 1 << PLUGIN):
            problems.append('archive uses unknown methods')
        ident = ident or aid
        if aid != ident or n in known:
            problems.append('segment foreign or duplicate')
            continue
        bs = b
        if crc(s[:-4]) != struct.unpack('>I', s[-4:])[0]:
            problems.append('segment %d damaged' % n)
        known[n] = (pos, s[64:-16])
    # build contiguous pieces of the block stream
    runs = []
    for n in sorted(known):
        pos, d = known[n]
        if runs and runs[-1][0] + len(runs[-1][1]) == pos:
            runs[-1][1].extend(d)
        else:
            runs.append((pos, bytearray(d)))
    raws, cat, end = [], {}, None
    for base, s in runs:
        i = 0
        while i < len(s):
            h = blockhead(s, i, bs, ident)
            if not h:                       # find the next valid header
                i = s.find(b'AAbk', i + 1)
                if i < 0:
                    break
                continue
            kind, m, num, raw, stored, c = h
            d = bytes(s[i + 32:i + 32 + stored])
            i += 32 + stored
            try:
                if len(d) != stored:
                    r = None
                elif m == PLUGIN:
                    r, c = unplug(d, raw, num, c, password, kind, ident)
                else:
                    r = unpack(m, d, raw)
                if r is None or len(r) != raw or crc(r) != c:
                    raise Bad('CRC')
            except Bad as e:
                problems.append('block %d damaged (%s)' % (num, e))
                # the header is fine, but the segment may end in the middle
                continue
            if kind == 3:
                end = struct.unpack('>QQIIIIQQIIII', r)
            else:
                raws.append(r)
    files, dirs, open_ = {}, [], {}
    for r in raws:
        i = 0
        while i < len(r):
            aa, kind, _, num, ln = struct.unpack('>BBHII', r[i:i + 12])
            if aa != 0xAA or i + 12 + ln > len(r):
                raise Bad('record')
            b = r[i + 12:i + 12 + ln]
            i += 12 + ln
            if kind == 2:
                k, enc, pl = struct.unpack('>BBH', b[:4])
                p = b[28:28 + pl]
                if not path_ok(p):
                    raise Bad('path %r' % p)
                if k == 1:
                    open_[num] = [p, bytearray()]
                elif k == 2:
                    dirs.append(p)
            elif kind == 3 and num in open_:
                if struct.unpack('>Q', b[:8])[0] == len(open_[num][1]):
                    open_[num][1].extend(b[8:])
            elif kind == 4 and num in open_:
                p, d = open_.pop(num)
                if struct.unpack('>QI', b) == (len(d), 0):
                    files[p] = bytes(d)
            elif kind == 16:
                pl = struct.unpack('>H', b[42:44])[0]
                cat[num] = (b[40], b[44:44 + pl])
    lost = [p for k, p in cat.values() if k == 1 and p not in files]
    return files, dirs, problems, lost, end


# ------------------------------------------------------------------- tests
def selftest():
    rnd = random.Random(1)
    date = (17895, 1080, 0)
    entries, want = [], {}
    for d in range(12):
        dn = b'Folder%d' % d
        entries.append((2, dn, b'', 0, date, b''))
        for f in range(25 if d else 0):     # Folder0 stays empty
            p = dn + b'/File%d' % f
            n = rnd.choice((0, 1, 50, 3000, 20000, 90000))
            data = bytes(rnd.choice(b'abcdefgh ') for _ in range(n // 2)) + rnd.randbytes(n - n // 2)
            entries.append((1, p, data, 0, date, b'Comment \xe4' if f % 3 else b''))
            want[p] = data
    runs = damaged = 0
    for bs in (16384, 32768, 65536):
        for m in (STORE, LZ4):
            for ss in (1024, 5000, 40000, 840000, 100000000):
                segs = write(entries, bs, ss, m)
                files, dirs, prob, lost, end = read(segs)
                assert files == want and len(dirs) == 12 and not prob and not lost
                assert end[5] == len(segs) and end[4] == len(entries)
                runs += 1
                if ss < 5000:
                    continue
                for t in range(6):
                    s = list(segs)
                    what = rnd.randrange(3)
                    k = rnd.randrange(len(s))
                    if what == 0 and len(s) > 1:
                        del s[k]
                    elif what == 1:
                        rnd.shuffle(s)      # order does not matter
                    else:
                        x = bytearray(s[k]); o = rnd.randrange(64, len(x)); x[o] ^= 1 + rnd.randrange(255); s[k] = bytes(x)
                    files, dirs, prob, lost, end = read(s)
                    for p, d in files.items():
                        assert want[p] == d, 'wrong contents reported as intact'
                    span = (ss if what == 0 else 0) + 3 * bs
                    gone = sum(len(want[p]) for p in want if p not in files)
                    if what == 1:
                        assert files == want
                    # lost: only files that touch the gap
                    if m == STORE and what == 2:
                        assert gone <= span + 2 * 90000, (gone, span)
                    damaged += 1
    # unknown method in a block: report it, read the rest anyway
    s = bytearray(write([(1, b'a', b'1' * 100000, 0, date, b''), (1, b'b', b'2' * 100, 0, date, b'')],
                        method=STORE)[0])
    s[64 + 5] = 77
    s[64 + 28:64 + 32] = struct.pack('>I', crc(s[64:64 + 28]))
    files, _, prob, lost, _ = read([bytes(s)])
    assert files == {b'b': b'2' * 100} and lost == [b'a'] and prob
    # archive inside an archive: after damage the reader must not continue in
    # the blocks of the saved .arca file
    inner = write([(1, b'wrong%d' % i, b'x' * 9000, 0, date, b'') for i in range(9)], arcid=99, method=STORE)[0]
    s = write([(1, b'a', b'1' * 100, 0, date, b''), (1, b'in.arca', inner, 0, date, b''),
               (1, b'z', b'2' * 40000, 0, date, b'')], segsize=10 ** 8, method=STORE)
    x = bytearray(s[0]); x[64 + 14] ^= 1     # raw length in the first block header
    files = read([bytes(x)])[0]
    assert b'z' in files and not any(p.startswith(b'wrong') for p in files)
    print('Self test: %d archives, %d damaged cases, ok' % (runs, damaged))


def check(d):
    d = pathlib.Path(d)
    files, dirs, prob, lost, end = read([p.read_bytes() for p in d.glob('*.arca')])
    want = {}
    for l in (d / 'contents.txt').read_text('latin-1').splitlines():
        want[l[9:].encode('latin-1')] = int(l[:8], 16)
    assert {p: crc(x) for p, x in files.items()} == want and not prob and not lost and end
    # backup.sum: lines and checksums of the segments
    b = (d / 'backup.sum').read_bytes()
    body, tail = b[:b.rindex(b'crc=')], b[b.rindex(b'crc='):]
    assert int(tail[4:], 16) == crc(body)
    segs = [l[8:].split(b' ', 3) for l in body.splitlines() if l.startswith(b'segment=')]
    assert len(segs) == end[5]
    for n, size, c, name in segs:
        x = (d / name.decode()).read_bytes()
        assert len(x) == int(size) and crc(x[:-4]) == int(c, 16)
    print('%s: %d files, %d segments ok' % (d.name, len(files), len(segs)))


def export(d):
    d = pathlib.Path(d)
    rnd = random.Random(3)
    entries = [(2, b'Folder', b'', 0, (17895, 1, 2), b'')]
    for f in range(30):
        n = rnd.choice((0, 1, 500, 20000, 90000))
        data = bytes(rnd.choice(b'abcdef ') for _ in range(n // 2)) + rnd.randbytes(n - n // 2)
        entries.append((1, b'Folder/f%d' % f, data, 0, (17895, 1, 2), b'K' * (f % 3)))
    k = 0
    for bs in (16384, 32768, 65536):
        for m in (STORE, LZ4):
            for ss in (1024, 5000, 840000):
                l = []
                for i, s in enumerate(write(entries, bs, ss, m), 1):
                    p = d / ('a%d_%d' % (k, i))
                    p.write_bytes(s)
                    l.append('+%s' % p)
                l += ['%08X %s' % (crc(x[2]), x[1].decode()) for x in entries if x[0] == 1]
                (d / ('list%d.txt' % k)).write_text('\n'.join(l) + '\n')
                k += 1


def example():
    date = (17895, 1080, 0)
    segs = write([(2, b'Empty', b'', 0, date, b''),
                  (1, b'Hello', b'Hello Amiga!\n', 0, date, b'Gr\xfc\xdfe')], method=STORE)
    s = segs[0]
    assert len(segs) == 1 and read(segs)[0] == {b'Hello': b'Hello Amiga!\n'}
    for i in range(0, len(s), 16):
        r = s[i:i + 16]
        print('%04X  %-47s  %s' % (i, r.hex(' ').upper(), ''.join(chr(c) if 32 <= c < 127 else '.' for c in r)))


if __name__ == '__main__':
    {'selftest': selftest, 'example': example, 'check': check, 'export': export}[sys.argv[1]](*sys.argv[2:])
