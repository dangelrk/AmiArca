#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""test_wincon.py -- questions of the command line program in a real Windows console.
   test_wincon.py PROGRAM WORKFOLDER      (the work folder is emptied)
   Uses a pseudo console like Windows Terminal: keys go in, the screen comes out."""
import ctypes
import os
import pathlib
import re
import shutil
import subprocess
import sys
import threading
import time
from ctypes import wintypes as w

prog, W = os.path.abspath(sys.argv[1]), pathlib.Path(sys.argv[2]).resolve()
shutil.rmtree(W, ignore_errors=True)
W.mkdir(parents=True)
k = ctypes.WinDLL('kernel32', use_last_error=True)
P = ctypes.c_void_p


class STARTUPINFOEX(ctypes.Structure):
    _fields_ = [('cb', w.DWORD), ('names', P * 3), ('nums', w.DWORD * 8), ('show', w.WORD * 2), ('res', P),
                ('std', P * 3), ('attr', P)]


class PROCESS(ctypes.Structure):
    _fields_ = [('process', w.HANDLE), ('thread', w.HANDLE), ('pid', w.DWORD), ('tid', w.DWORD)]


k.CreatePseudoConsole.argtypes = [w.DWORD, w.HANDLE, w.HANDLE, w.DWORD, P]
k.ClosePseudoConsole.argtypes = [P]
k.UpdateProcThreadAttribute.argtypes = [P, w.DWORD, ctypes.c_size_t, P, ctypes.c_size_t, P, P]
k.CreateProcessW.argtypes = [w.LPCWSTR, w.LPWSTR, P, P, w.BOOL, w.DWORD, P, w.LPCWSTR, P, P]


def check(ok):
    if not ok:
        raise ctypes.WinError(ctypes.get_last_error())


class Console:
    def __init__(self, *args, shell=''):
        r, self.inp, self.out, o = w.HANDLE(), w.HANDLE(), w.HANDLE(), w.HANDLE()
        check(k.CreatePipe(ctypes.byref(r), ctypes.byref(self.inp), None, 0))
        check(k.CreatePipe(ctypes.byref(self.out), ctypes.byref(o), None, 0))
        self.pc = P()
        assert k.CreatePseudoConsole(200 | 50 << 16, r, o, 0, ctypes.byref(self.pc)) == 0
        k.CloseHandle(r), k.CloseHandle(o)
        size = ctypes.c_size_t()
        k.InitializeProcThreadAttributeList(None, 1, 0, ctypes.byref(size))
        self.attr = ctypes.create_string_buffer(size.value)
        check(k.InitializeProcThreadAttributeList(self.attr, 1, 0, ctypes.byref(size)))
        check(k.UpdateProcThreadAttribute(self.attr, 0, 0x20016, self.pc, ctypes.sizeof(P), None, None))
        si, self.p = STARTUPINFOEX(), PROCESS()
        si.cb, si.attr = ctypes.sizeof(si), ctypes.addressof(self.attr)
        si.nums[7] = 0x100        # own (empty) standard handles, so that those of the pseudo console are used
        line = ctypes.create_unicode_buffer(shell % subprocess.list2cmdline([prog, *map(str, args)]) if shell else
                                           subprocess.list2cmdline([prog, *map(str, args)]))
        check(k.CreateProcessW(None, line, None, None, False, 0x80000, None, None, ctypes.byref(si), ctypes.byref(self.p)))
        self.raw = b''
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()

    def read(self):
        b, n = ctypes.create_string_buffer(4096), w.DWORD()
        while k.ReadFile(self.out, b, 4096, ctypes.byref(n), None) and n.value:
            self.raw += b.raw[:n.value]

    def text(self):
        return re.sub(r'\x1b(\[[0-9;?]*[A-Za-z]|\][^\x07]*\x07)', '', self.raw.decode('utf-8', 'replace'))

    def wait_for(self, s, times=1):
        for _ in range(200):
            if self.text().count(s) >= times:
                time.sleep(0.2)     # until the program really reads
                return
            time.sleep(0.05)
        raise AssertionError('no "%s" in:\n%s' % (s, self.text()))

    def type(self, s):
        b = s.encode('utf-8')
        check(k.WriteFile(self.inp, b, len(b), ctypes.byref(w.DWORD()), None))

    def end(self, rc):
        code = w.DWORD()
        hangs = k.WaitForSingleObject(self.p.process, 15000) != 0
        if hangs:
            k.TerminateProcess(self.p.process, 99)
        k.GetExitCodeProcess(self.p.process, ctypes.byref(code))
        k.ClosePseudoConsole(self.pc)
        self.reader.join(5)
        for h in (self.p.process, self.p.thread, self.inp, self.out):
            k.CloseHandle(h)
        assert not hangs and code.value == rc, 'hangs: %s, exit code %d instead of %d\n%s' % (hangs, code.value, rc, self.text())
        return self.text()


S, A, R = W / 'src', W / 'a', W / 'r'
S.mkdir()
(S / 'Grüße.txt').write_text('new')
(S / 'big').write_bytes(os.urandom(300000))
for args in (('create', '--segment-size', '100000', S, A), ('extract', A, R)):
    subprocess.run([prog, *map(str, args)], check=True, capture_output=True)

# existing files: no, then yes; umlauts are readable
(R / 'Grüße.txt').write_text('old')
(R / 'big').write_text('old')
c = Console('extract', A, R)
c.wait_for('Grüße.txt exists. Replace?')
c.type('n\r')
c.wait_for('big exists. Replace?')
c.type('y\r')
assert 'exists, skipped: Grüße.txt' in c.end(5)
assert (R / 'Grüße.txt').read_text() == 'old' and (R / 'big').read_bytes() == (S / 'big').read_bytes()

# a missing segment from a folder with characters outside of any single code page
other = W / 'Ördner ß Ω 日本'
other.mkdir()
seg = sorted(A.glob('*.arca'))[1]
seg.rename(other / seg.name)
c = Console('verify', A)
c.wait_for('Segment 2 is missing.')
c.type(str(other) + '\r')
assert 'Archive is intact.' in c.end(0)
c = Console('verify', A)
c.wait_for('Segment 2 is missing.')
c.type('"%s"\r' % other)      # as copied by the Explorer
assert 'Archive is intact.' in c.end(0)
c = Console('verify', A)
c.wait_for('Segment 2 is missing.')
c.type('-\r')
c.end(10)

# Ctrl+C ends questions and leaves nothing behind
c = Console('verify', A)
c.wait_for('Segment 2 is missing.')
c.type('\x03')
assert 'aborted' in c.end(20)
(R / 'big').write_text('old')
before = sorted(p.name for p in R.iterdir())
c = Console('extract', A, R)
c.wait_for('exists. Replace?')
c.type('\x03')
assert 'aborted' in c.end(20)
assert (R / 'big').read_text() == 'old' and sorted(p.name for p in R.iterdir()) == before
# without visible messages there are no questions
c = Console('extract', A, R, shell='cmd /c "%s 2>NUL"')
c.end(10)
assert (R / 'big').read_text() == 'old'
# passwords: twice for a new one, not visible, again if wrong
PLUG = pathlib.Path(__file__).resolve().parent.parent / 'bin' / 'host' / 'plugins'
E = W / 'e'
c = Console('create', '--plugin-dir', PLUG, '--plugin', 'XOR1', S, E)
c.wait_for('Password for the plugin XOR1:')
c.type('"gehäim"\r')
c.wait_for('The same again:')
c.type('other\r')
c.wait_for('These were different.')
c.wait_for('Password for the plugin XOR1:', 2)
c.type('"gehäim"\r')
c.wait_for('The same again:', 2)
c.type('"gehäim"\r')
assert 'gehäim' not in c.end(0)
c = Console('list', '--plugin-dir', PLUG, E)
c.wait_for('Password for the plugin')
c.type('gehäim\r')
c.wait_for('Wrong password.')
c.type('"gehäim"\r')
assert 'big' in c.end(0)
c = Console('extract', '--plugin-dir', PLUG, E, W / 'r2')
c.wait_for('Password for the plugin')
c.type('\x03')
assert 'aborted' in c.end(20)
# the code page comes back, also after a wrong command line
c = Console('list', A, '--report', shell='cmd /c "chcp 850 >NUL & %s & chcp"')
assert re.search(r'needs a value[^0-9]*850', c.end(0))
print('test_wincon: ok')
