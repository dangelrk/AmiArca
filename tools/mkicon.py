#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""Writes Workbench icons.

    mkicon.py OUTPUT.info PICTURE[:full|:rtg] TYPE [tool=T] [tt=TOOLTYPE ...] [stack=N] [pos=X,Y] [win=X,Y,W,H]
    mkicon.py --sheet OUTPUT.png        all pictures, to look at

PICTURE  chest, bootdisk, drawer, doc, guide. Plain: for 640x256 (pixels 1:2); :full for
         640x512 and other square pixels; :rtg the same with a colour picture for icon.library
         of OS 3.5 and later. Older versions show the classic part.
TYPE     drawer, tool, project

Same family of pictures as AmiCloud, AmiVCS and AmiDevIDE: what it is about on top of what it does."""
import struct
import sys
import zlib

# . grey  # black  o white  + blue
ART = {
    "drawer": """
....................................
..################################..
..#oooooooooooooooooooooooooooooo#+.
..#o############################o#+.
..#o#++++++++++++++++++++++++++#o#+.
..#o############################o#+.
..#oooooooooooooooooooooooooooooo#+.
..#oooooooooo##########oooooooooo#+.
..#oooooooooo#++++++++#oooooooooo#+.
..#oooooooooo##########oooooooooo#+.
..#oooooooooooooooooooooooooooooo#+.
..#oooooooooooooooooooooooooooooo#+.
..################################+.
...+++++++++++++++++++++++++++++++..
""",
    "doc": """
......####################..........
......#ooooooooooooooooo#o#.........
......#ooooooooooooooooo#oo#........
......#oo###########oooo#ooo#.......
......#ooooooooooooooooo#####+......
......#oo##############ooooo#+......
......#oooooooooooooooooooooo#+.....
......#oo#############oooooo#+......
......#oooooooooooooooooooooo#+.....
......#oo################ooo#+......
......#oooooooooooooooooooooo#+.....
......#oo##########oooooooooo#+.....
......#oooooooooooooooooooooo#+.....
......########################+.....
.......++++++++++++++++++++++++.....
""",
    "guide": """
......####################..........
......#ooooooooooooooooo#o#.........
......#oooooooo++++oooooo#oo#.......
......#oooooo++++++++ooo#ooo#.......
......#ooooo+++oooo+++oo#####+......
......#oooooooooooo+++ooooooo#+.....
......#oooooooooo++++oooooooo#+.....
......#oooooooo++++oooooooooo#+.....
......#oooooooo+++ooooooooooo#+.....
......#oooooooooooooooooooooo#+.....
......#oooooooo+++ooooooooooo#+.....
......#oooooooo+++ooooooooooo#+.....
......#oooooooooooooooooooooo#+.....
......########################+.....
.......++++++++++++++++++++++++.....
""",
}
# The base of the boot disk: a drive. "@N": the first N rows are empty.
DRIVE = ("""
@12
...oooooooooooooooooooooooooooooooooooooooooooS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggg#######ggSS...
...ooggg##########################gg#LLLLLoggSS...
...oogggooooooooooooooooooooooooooggoooooooggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...oSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS...
""", """
@25
...ooooooooooooooooooooooooooooooooooooooooooSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggg######oggSS...
...ooggg##########################gg#LLLLLoggSS...
...ooggg##########################gg#LLLLLoggSS...
...oogggoooooooooooooooooooooooooogg#LLLLLoggSS...
...ooggggggggggggggggggggggggggggggg#ooooooggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...ooggggggggggggggggggggggggggggggggggggggggSS...
...oSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS...
""")
W = 50
# Letters of the drawn pictures: ' ' transparent, g case, S shadow, + blue, L green, K gold,
# w wood, l light wood, d dark wood, m metal
PLAIN = {' ': 0, '.': 0, '#': 1, 'o': 2, '+': 3, 'g': 0, 'S': 1, 'L': 3, 'K': 3, 'w': 0, 'l': 2, 'd': 1, 'm': 0}
PALETTE = [(170, 170, 170), (16, 24, 40), (255, 255, 255), (62, 126, 214), (128, 178, 240), (38, 86, 164),
           (222, 222, 222), (184, 184, 184), (120, 120, 120), (48, 190, 88), (244, 184, 56),
           (176, 112, 58), (214, 152, 88), (112, 66, 32), (200, 206, 214)]
RTG = {' ': 0, '.': 0, '#': 1, 'o': 2, 'S': 8, 'L': 9, 'K': 10, 'w': 11, 'l': 12, 'd': 13, 'm': 14}


class Canvas:
    def __init__(self, h):
        self.g = [[' '] * W for _ in range(h)]

    def box(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.g[y][x] = c

    def frame(self, x0, y0, x1, y1, c, fill):
        self.box(x0, y0, x1, y1, c)
        self.box(x0 + 1, y0 + 1, x1 - 1, y1 - 1, fill)


def floppy(c, full, bottom):
    """A 3.5 inch disk with the shutter down, cut off below the row BOTTOM"""
    k = 2 if full else 1
    whole = [[' '] * W for _ in range(len(c.g) + 20)]
    d = Canvas(1); d.g = whole
    d.frame(12, 0, 37, 13 * k, '#', '+')
    d.box(13, 1, 13, 13 * k - 1, 'o')                       # light from the left
    d.box(13, 1, 36, 1, 'o') if full else None
    d.box(16, 1 if not full else 2, 33, 6 * k, 'o')         # label
    for y in ((2, 4) if not full else (4, 7, 10)):
        d.box(18, y, 31 if y < 5 else 26, y, '#')
    d.frame(18, 8 * k, 32, 13 * k, '#', 'm')                # shutter
    d.box(27, 9 * k, 29, 12 * k, '#')
    whole[0][12] = whole[0][37] = ' '
    for y in range(bottom + 1):
        for x in range(W):
            if whole[y][x] != ' ':
                c.g[y][x] = whole[y][x]


def chest(full):
    k = 2 if full else 1
    c = Canvas(21 * k)
    top, rim, end = 4 * k, 10 * k, 21 * k - 1
    # the open lid behind the disk, with rounded corners
    for y in range(top, rim + 1):
        i = max(0, (3, 1, 0)[min(2, (y - top) // k)]) if not full else (5, 3, 2, 1, 1, 0)[min(5, y - top)]
        c.box(3 + i, y, 46 - i, y, 'd' if y > top else '#')
        c.g[y][3 + i] = c.g[y][46 - i] = '#'
        if y > top:
            for x in (4 + i, 5 + i, 44 - i, 45 - i):
                c.g[y][x] = 'w'
    c.box(8, top + 1, 41, top + 1, 'l')
    # inside, disk, front
    c.box(3, rim, 46, rim + 2 * k - 1, '#')
    floppy(c, full, rim + k - 1)
    y0 = rim + k
    c.frame(2, y0, 47, end, '#', 'w')
    c.box(3, y0 + 1, 46, y0 + 1, 'l')
    c.box(3, y0 + 1, 3, end - 1, 'l')
    for y in ((y0 + 5,) if not full else (y0 + 6, y0 + 12)):    # planks
        c.box(4, y, 46, y, 'd')
    for x in (8, 37):                                           # bands
        c.box(x, y0, x + 4, end, '#')
        c.box(x + 1, y0 + 1, x + 3, end - 1, 'K')
        if full:
            for y in (y0 + 3, end - 3):
                c.g[y][x + 2] = '#'
    c.frame(20, y0, 29, y0 + (5 if not full else 11), '#', 'K') # lock
    c.box(21, y0 + 1, 28, y0 + 1, 'o')
    c.box(24, y0 + (2 if not full else 4), 25, y0 + (3 if not full else 8), '#')
    if full:
        c.box(23, y0 + 4, 26, y0 + 5, '#')
    return c.g


def bootdisk(full):
    c = Canvas(42 if full else 21)
    rows = DRIVE[full].strip('\n').split('\n')
    base = int(rows[0][1:])
    for y, row in enumerate(rows[1:], base):
        for x, ch in enumerate(row):
            if ch != '.':
                c.g[y][x] = ch
    # a slot in the top, the disk goes in
    slot = base + (2 if full else 1)
    c.box(9, base, 40, slot, '#')
    floppy(c, full, slot - 1)
    return c.g


DRAWN = {'chest': chest, 'bootdisk': bootdisk}


def plain(name, full):
    if name in DRAWN:
        return [[PLAIN[c] for c in r] for r in DRAWN[name](full)]
    rows = ART[name].strip('\n').split('\n')
    w = max(map(len, rows))
    return [[PLAIN[c] for c in r.ljust(w, '.')] for r in rows for _ in range(2 if full else 1)]


def art_rtg(name):
    """The simple pictures: blue outside the outline is a shadow, so it becomes grey"""
    g = plain(name, True)
    h, w = len(g), len(g[0])
    seen, todo = set(), [(0, 0)]
    while todo:
        x, y = todo.pop()
        if (x, y) in seen or not (0 <= x < w and 0 <= y < h) or g[y][x] not in (0, 3):
            continue
        seen.add((x, y))
        g[y][x] = 8 if g[y][x] == 3 else 0
        todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    return g


def rtg(name):
    if name in ART:
        return art_rtg(name)
    out = []
    for y, r in enumerate(DRAWN[name](True)):
        d = [(x + y) % 2 * 2 for x in range(W)]
        out.append([(4 if y < 8 + d[x] else 3 if y < 18 + d[x] else 5) if c == '+' else
                    (6 if y < 31 + d[x] else 7) if c == 'g' else RTG[c] for x, c in enumerate(r)])
    return out


def chunk(tag, data):
    return tag + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)


def colour_icon(g):
    """FORM ICON behind the classic icon: normal and selected (darker palette), not compressed"""
    h, w, n = len(g), len(g[0]), len(PALETTE)
    pix = bytes(v for r in g for v in r)
    body = chunk(b'FACE', struct.pack('>BBBBH', w - 1, h - 1, 1, 0x11, 3 * n - 1))
    for percent in (100, 65):
        pal = bytes(v * percent // 100 for c in PALETTE for v in c)
        body += chunk(b'IMAG', struct.pack('>BBBBBBHH', 0, n - 1, 3, 0, 0, (n - 1).bit_length(),
                                           len(pix) - 1, len(pal) - 1) + pix + pal)
    return chunk(b'FORM', b'ICON' + body)


def planar(g):
    out = b''
    for p in range(2):
        for r in g:
            bits = ''.join(str(v >> p & 1) for v in r).ljust((len(r) + 15) // 16 * 16, '0')
            out += int(bits, 2).to_bytes(len(bits) // 8, 'big')
    return out


def build(picture, kind, tool=None, types=(), stack=0, pos=(-0x80000000,) * 2, win=(40, 20, 480, 172)):
    name, _, res = picture.partition(':')
    assert res in ('', 'full', 'rtg'), picture
    g = plain(name, bool(res))
    h, w = len(g), len(g[0])
    drawer = kind == 'drawer'
    text = lambda t: struct.pack('>I', len(t) + 1) + t.encode('latin-1') + b'\0'
    d = struct.pack('>HHIhhhhHHHIIIIIHI', 0xE310, 1, 0, 0, 0, w, h, 4, 3, 1, 1, 0, 0, 0, 0, 0, 1)
    d += struct.pack('>BBIIiiIIi', {'drawer': 2, 'tool': 3, 'project': 4}[kind], 0, bool(tool), bool(types),
                     *pos, drawer, 0, stack)
    assert len(d) == 78
    if drawer:                          # struct DrawerData: window and position
        d += struct.pack('>hhhhBBIIIIIIIhhHHH', *win, 255, 255, 0, 0, 0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1)
        d += struct.pack('>ii', 0, 0)
    d += struct.pack('>hhhhhIBBI', 0, 0, w, h, 2, 1, 3, 0, 0) + planar(g)
    if tool:
        d += text(tool)
    if types:
        d += struct.pack('>I', (len(types) + 1) * 4) + b''.join(map(text, types))
    if drawer:
        d += struct.pack('>IH', 0, 0)
    return d + (colour_icon(rtg(name)) if res == 'rtg' else b'')


def sheet(path, z=4):
    """All pictures side by side: plain (stretched like on 640x256), full, colour"""
    wb = [(170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187)]
    rows = []
    for name in (*DRAWN, *ART):
        pics = [[r for r in plain(name, False) for _ in '12'], plain(name, True)]
        pics = [[[wb[v] for v in r] for r in p] for p in pics]
        pics.append([[PALETTE[v] for v in r] for r in rtg(name)])
        for y in range(46):
            line = []
            for p in pics:
                r = p[y] if y < len(p) else []
                line += r + [wb[0]] * (56 - len(r))
            rows += [b'\0' + b''.join(bytes(c) * z for c in line)] * z
    png = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + png(b'IHDR', struct.pack('>IIBBBBB', 168 * z, len(rows), 8, 2, 0, 0, 0))
                           + png(b'IDAT', zlib.compress(b''.join(rows))) + png(b'IEND', b''))


def main(a):
    if a[:1] == ['--sheet']:
        return sheet(a[1])
    o = {'types': []}
    for s in a[3:]:
        k, v = s.split('=', 1)
        if k == 'tt':
            o['types'].append(v)
        elif k in ('pos', 'win'):
            o[k] = tuple(map(int, v.split(',')))
        else:
            o[k] = int(v) if k == 'stack' else v
    open(a[0], 'wb').write(build(a[1], a[2], **o))


if __name__ == '__main__':
    main(sys.argv[1:]) if len(sys.argv) > 2 else sys.exit(__doc__)
