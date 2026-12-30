#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""Writes a bootable Amiga disk (880 KB, FFS) that starts AmiArca.

  mkbootdisk.py OUT.adf AMIARCA README [--system FOLDER] [--keymap d]

--system FOLDER   an installed AmigaOS of your own: adds the file requester,
                  clock, keymap and a few commands. Such a disk is for your own
                  use only, these files must not be passed on.
"""
import argparse, datetime, struct
from pathlib import Path

N, ROOT = 1760, 880
T_HEADER, T_LIST = 2, 16


class Disk:
    def __init__(self, name):
        self.b = bytearray(N * 512)
        self.used = {0, 1, ROOT, ROOT + 1}
        t = datetime.datetime.now() - datetime.datetime(1978, 1, 1)
        self.date = (t.days, t.seconds // 60, t.seconds % 60 * 50)
        self.head(ROOT, name, 1, 0)
        self.put(ROOT, 4, 0)
        self.put(ROOT, 12, 72)
        self.put(ROOT, 312, 0xFFFFFFFF, ROOT + 1)
        self.put(ROOT, 472, *self.date, *self.date)

    def put(self, n, off, *v):
        struct.pack_into('>%dI' % len(v), self.b, n * 512 + off, *(x & 0xFFFFFFFF for x in v))

    def get(self, n, off):
        return struct.unpack_from('>I', self.b, n * 512 + off)[0]

    def alloc(self):
        # upwards from the root block, then the lower half
        for n in list(range(ROOT + 2, N)) + list(range(2, ROOT)):
            if n not in self.used:
                self.used.add(n)
                return n
        raise SystemExit('the disk is full')

    def head(self, n, name, kind, parent):
        self.put(n, 0, T_HEADER, n)
        self.put(n, 420, *self.date)
        raw = name.encode('latin-1')
        assert 0 < len(raw) <= 30
        self.b[n * 512 + 432:n * 512 + 433 + len(raw)] = bytes([len(raw)]) + raw
        self.put(n, 500, parent)
        self.put(n, 508, kind)

    def enter(self, parent, name, kind):
        n = self.alloc()
        self.head(n, name, kind, parent)
        h = len(name)
        for c in name.encode('latin-1'):
            if 97 <= c <= 122:
                c -= 32
            h = (h * 13 + c) & 0x7FF
        slot = 24 + h % 72 * 4
        self.put(n, 496, self.get(parent, slot))
        self.put(parent, slot, n)
        return n

    def folder(self, parent, name):
        return self.enter(parent, name, 2)

    def file(self, parent, name, data, prot=0):
        n = cur = self.enter(parent, name, -3)
        self.put(n, 320, prot, len(data))
        k = 0
        for i in range(0, len(data), 512):
            if k == 72:
                x = self.alloc()
                self.put(x, 0, T_LIST, x)
                self.put(x, 500, n)
                self.put(x, 508, -3)
                self.put(cur, 504, x)
                cur, k = x, 0
            d = self.alloc()
            self.b[d * 512:d * 512 + len(data[i:i + 512])] = data[i:i + 512]
            if i == 0:
                self.put(n, 16, d)
            self.put(cur, 24 + (71 - k) * 4, d)
            k += 1
            self.put(cur, 8, k)

    def finish(self):
        # bitmap: set bit = free, block 2 first
        for i in range(55):
            self.put(ROOT + 1, 4 + i * 4, sum(1 << k for k in range(32) if i * 32 + k + 2 < N and i * 32 + k + 2 not in self.used))
        for n in range(2, N):
            off = 0 if n == ROOT + 1 else 20
            if n == ROOT + 1 or (n in self.used and self.get(n, 0) in (T_HEADER, T_LIST) and self.get(n, 4) in (n, 0) and
                                 self.get(n, 508) in (1, 2, 0xFFFFFFFD)):
                self.put(n, off, 0)
                self.put(n, off, -sum(struct.unpack_from('>128I', self.b, n * 512)))
        # Boot block: find dos.library in the ROM, hand its start address to the system
        code = bytes.fromhex('43FA0018' '4EAEFFA0' '4A80' '670A' '2040' '20680016' '7000' '4E75' '70FF' '4E75') + b'dos.library\0'
        self.b[0:12] = b'DOS\1' + bytes(4) + struct.pack('>I', ROOT)
        self.b[12:12 + len(code)] = code
        s = 0
        for v in struct.unpack_from('>256I', self.b, 0):
            s += v
            s = (s & 0xFFFFFFFF) + (s >> 32)
        self.put(0, 4, ~s)
        return bytes(self.b)


def find(folder, path):
    """a file below folder, case does not matter"""
    for part in path.split('/'):
        folder = next((p for p in folder.iterdir() if p.name.lower() == part.lower()), None) if folder and folder.is_dir() else None
    return folder


def main():
    a = argparse.ArgumentParser()
    for x in ('out', 'amiarca', 'readme'):
        a.add_argument(x, type=Path)
    a.add_argument('--system', type=Path)
    a.add_argument('--keymap')
    a.add_argument('--before', action='append', default=[], help='for tests: line before the start of AmiArca')
    a.add_argument('--after', action='append', default=[])
    o = a.parse_args()
    d = Disk('AmiArca')
    dirs = {'': ROOT}

    def add(path, data, prot=0):
        up, _, name = path.rpartition('/')
        if up not in dirs:
            dirs[up] = d.folder(ROOT, up) if '/' not in up else d.folder(dirs[up.rpartition('/')[0]], up.rpartition('/')[2])
        d.file(dirs[up], name, data, prot)

    s = ['FailAt 21']       # SetClock fails without a battery backed clock
    if o.system:
        def take(path, needed=False):
            f = find(o.system, path)
            if f:
                if '/' in path.partition('/')[2] and path.rpartition('/')[0].partition('/')[0] not in dirs:
                    top = path.partition('/')[0]
                    dirs[top] = d.folder(ROOT, top)
                add(path, f.read_bytes())
            elif needed:
                raise SystemExit('%s not found in %s' % (path, o.system))
            else:
                print('not found, left out:', path)
            return f
        take('Libs/asl.library', True)
        for x in ('Libs/icon.library', 'Libs/workbench.library', 'Libs/powerpacker.library', 'C/Dir', 'C/Info', 'C/Copy', 'C/Assign'):
            take(x)
        if take('C/SetClock'):
            s.append('SetClock >NIL: LOAD')
        if o.keymap:
            take('Devs/Keymaps/' + o.keymap, True)
            take('C/SetKeyboard', True)
            if not find(o.system, 'C/Assign'):
                raise SystemExit('C/Assign is needed for the keymap')
            s.append('Assign >NIL: KEYMAPS: SYS:Devs/Keymaps')
            s.append('SetKeyboard >NIL: ' + o.keymap)
    s += ['Echo "AmiArca is being loaded..."'] + o.before + ['AmiArca'] + o.after
    s += ['Echo "*NType AmiArca to start it again. The disk may be removed after the start."']
    add('S/Startup-Sequence', ('\n'.join(s) + '\n').encode('latin-1'), 0x40)
    add('AmiArca', o.amiarca.read_bytes())
    add('AmiArca.readme', o.readme.read_bytes())
    o.out.write_bytes(d.finish())
    print('%s: %d KB free' % (o.out, (N - len(d.used)) // 2))


main()
