#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""Runs dist/Make-Bootdisk with the Installer in the emulator, boots from the
disk it made and saves a folder. C/Info is missing in the system and has to come
from a "Workbench3.2" disk in DF1:.

test_make_bootdisk.py AMIARCA GUI_DRIVE HOST_AMIARCA FOLDER AMIGAOS_FOLDER [KEYMAP]
"""
import importlib.util, os, pathlib, shutil, subprocess, sys

prog, drive, host = map(pathlib.Path, sys.argv[1:4])
W, OS = pathlib.Path(sys.argv[4]).resolve(), pathlib.Path(sys.argv[5])
keymap = sys.argv[6] if len(sys.argv) > 6 else 'd'
machine = os.environ.get('AA_MACHINE', 'a1200')      # a500: no question, and the programs for the 68000
suffix = '' if machine == 'a500' else '.020'
ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tests'))
from shot import png
spec = importlib.util.spec_from_file_location('mk', ROOT / 'tools/mkbootdisk.py')
mk = importlib.util.module_from_spec(spec); spec.loader.exec_module(mk)

shutil.rmtree(W, ignore_errors=True)
A, B = W / 'make', W / 'boot'
for d in ('AmiArca', 'T', 'Env'): (A / d).mkdir(parents=True)
for f in ('Libs/asl.library', 'Libs/icon.library', 'Libs/workbench.library', 'C/Install', 'C/Dir', 'C/Copy', 'C/Assign', 'C/SetClock', 'C/Wait',
          'C/SetKeyboard', 'System/Format', 'System/Installer', 'Devs/Keymaps/' + keymap):
    (A / f).parent.mkdir(parents=True, exist_ok=True); shutil.copy(OS / f, A / f)
shutil.copy(prog, A / 'AmiArca/AmiArca'); shutil.copy(prog.with_name('AmiArcaCLI'), A / 'AmiArca/AmiArcaCLI'); shutil.copy(ROOT / 'dist/Make-Bootdisk', A / 'AmiArca')
for f in ('AmiArca.020', 'AmiArcaCLI.020', 'AmiArca.info', 'AmiArca.020.info'): shutil.copy(prog.with_name(f), A / 'AmiArca' / f)
shutil.copy(drive, A / 'gui_drive')
new, wb = W / 'new.adf', W / 'wb.adf'
new.write_bytes(bytes(901120))
d = mk.Disk('Workbench3.2'); d.file(d.folder(mk.ROOT, 'C'), 'Info', (OS / 'C/Info').read_bytes()); wb.write_bytes(d.finish()); before = wb.read_bytes()
steps = ['wait 400'] + ['at 140 -24', 'wait 150'] * 6
for i in range(1, 25): steps += ['wait 500', 'shot DH0:s%d' % i, 'at 140 -39', 'wait 100', 'at 140 -24']
(A / 'steps').write_text('\n'.join(steps) + '\n')
subprocess.run([ROOT / 'tools/emu.sh', machine, A, '''Assign T: DH0:T
Assign ENV: DH0:Env
Assign KEYMAPS: DEVS:Keymaps
SetKeyboard %s
Run >NIL: <NIL: DH0:gui_drive DH0:steps >DH0:drive.txt
CD AmiArca
SYS:System/Installer SCRIPT Make-Bootdisk APPNAME AmiArca MINUSER AVERAGE''' % keymap, os.environ.get('AA_TIME', '330')], env=dict(os.environ, EXTRA='''ntsc_mode = 1
floppy_drive_0 = %s
floppy_drive_0_type = A500
floppy_drive_1 = %s
floppy_drive_1_type = A500
writable_floppy_images = 1''' % (new, wb)))
for i in range(1, 25):
    if (A / ('s%d' % i)).exists(): png(A / ('s%d' % i))
assert wb.read_bytes() == before, 'the disk of the system was changed'
b = new.read_bytes()
for f in [OS / 'Libs/asl.library', OS / 'C/Info', OS / 'Devs/Keymaps' / keymap] + [A / 'AmiArca' / f for f in ('AmiArca' + suffix, 'AmiArcaCLI' + suffix, 'AmiArca' + suffix + '.info')]:
    data = f.read_bytes()       # FFS: whole blocks
    assert all(data[i:i + 512] in b for i in range(0, len(data), 512)), f'{f} is missing'
assert b'\x0cAmiArca.info' in b and b'AmiArca.020' not in b, 'names of the programs'
old = b'Echo "AmiArca is being loaded..."'
assert b.count(old) == 1 and ('AmiArcaCLI KEYMAP SYS:Keymaps/%s\n' % keymap).encode() in b, 'no Startup-Sequence'
assert b[12:16] != bytes(4), 'no boot block'
print('disk made')

# boot from it; the driver is started in place of the greeting
(B / 'src').mkdir(parents=True); (B / 'src/text').write_bytes(b'Hello Amiga\n' * 5000)
shutil.copy(drive, B / 'g')
(B / 'steps').write_text('\n'.join(['open', 'click 1', 'type DH0:src\\n', 'click 3', 'type DH0:arc\\n', 'type b', 'idle', 'shot DH0:end', 'close']) + '\n')
test = W / 'test.adf'
i = b.index(b'FailAt 21\n'); e = b.index(b'\0', i)
text = b[i:e].replace(old, b'Run >NIL: <NIL: DH0:g DH0:steps >DH0:o'); text = text[:text.index(b'Echo "*N')]
test.write_bytes(b[:i] + text.ljust(e - i, b'\n') + b[e:])
subprocess.run([ROOT / 'tools/emu.sh', machine, B, 'Echo >DH0:wrong.txt x', '100'], env=dict(os.environ, EXTRA='''ntsc_mode = 1
floppy_drive_0 = %s
floppy_drive_0_type = A500''' % test))
if (B / 'end').exists(): png(B / 'end')
assert not (B / 'wrong.txt').exists() and 'driver ok' in (B / 'o').read_text('latin1')
subprocess.run([host, 'extract', B / 'arc', B / 'x'], check=True, stdout=subprocess.DEVNULL)
assert (B / 'x/text').read_bytes() == (B / 'src/text').read_bytes()
print('test_make_bootdisk: ok')
