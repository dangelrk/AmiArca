# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""Screenshots of gui_drive.c as PNG."""
import struct, zlib


def png(f):
    head, pal, px = f.read_bytes().split(b'\n', 2)
    w, h = map(int, head.split())
    pal = [int(c) for c in pal.split()]
    raw, tall = b'', 1 if h >= 400 else 2          # hires pixels are twice as high as wide
    for y in range(h):
        row = b''.join(bytes(((pal[c] >> s & 15) * 17) for s in (8, 4, 0)) for c in px[y * w:y * w + w])
        raw += (b'\0' + row) * tall
    def chunk(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    f.with_name(f.name + '.png').write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h * tall, 8, 2, 0, 0, 0)) +
                                 chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
    return w, h
