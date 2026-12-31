#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ronny Krueger
"""Collects the files of a release for Aminet and packs them. Nothing is uploaded.

  mkpackage.py AMIGAOS_FOLDER

AMIGAOS_FOLDER holds C/lha; the archive is packed in the emulator, so that
protection bits are right. The result is in a new folder build/release-DATE-TIME:
AmiArca.lha, AmiArca.readme, AmiArca-Boot.adf. The sources come from git (HEAD).
"""
import datetime, pathlib, re, shutil, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
system = pathlib.Path(sys.argv[1])
now = datetime.datetime.now()
out = ROOT / ('build/release-' + now.strftime('%Y%m%d-%H%M%S'))
work, D = out / 'work', out / 'work/AmiArca'
D.mkdir(parents=True)
version = re.search(r'AA_VERSION\s+"(.*?)"', (ROOT / 'include/version.h').read_text())[1]


def text(src, dst):
    s = (ROOT / src).read_text('utf-8').replace('@VERSION@', version).replace('@DATE@', now.strftime('%d.%m.%Y'))
    dst.write_bytes(s.encode('latin-1'))


def icon(name, *args):
    subprocess.run([sys.executable, ROOT / 'tools/mkicon.py', D / (name + '.info'), *args], check=True)


for f in ('AmiArca', 'AmiArca.020', 'AmiArcaCLI', 'AmiArcaCLI.020', 'AmiArca-Boot.adf'):
    b = (ROOT / 'bin/amiga' / f).read_bytes()
    if f.endswith('.adf'):
        (out / f).write_bytes(b)
    else:
        assert ('AmiArca%s %s (' % ('CLI' if 'CLI' in f else '', version)).encode() in b, f + ' has another version'
    (D / f).write_bytes(b)
text('dist/AmiArca.guide', D / 'AmiArca.guide')
text('dist/AmiArca.readme', out / 'AmiArca.readme')
shutil.copy(ROOT / 'LICENSE', D); shutil.copy(ROOT / 'dist/Make-Bootdisk', D)
icon('AmiArca'); icon('AmiArca.020'); icon('AmiArca.guide', 'MultiView')
icon('Make-Bootdisk', 'Installer', 'APPNAME=AmiArca', 'MINUSER=AVERAGE', 'DEFUSER=AVERAGE', 'PRETEND=FALSE', 'LOGFILE=T:AmiArca-install.log')
subprocess.run([sys.executable, ROOT / 'tools/mkicon.py', work / 'AmiArca.info', '--drawer'], check=True)
src = D / 'Source'; src.mkdir()
paths = ['Makefile', 'README.md', 'LICENSE', 'local.mk.example', 'docs', 'dist', 'include', 'src', 'tests', 'tools']
subprocess.run('git archive HEAD %s | tar -x -C "%s"' % (' '.join(paths), src), shell=True, check=True, cwd=ROOT)
shutil.copy(system / 'C/lha', work / 'lha')
subprocess.run([ROOT / 'tools/emu.sh', 'a1200', work, 'lha >DH0:out.txt -r -e a AmiArca.lha AmiArca.info AmiArca', '300'], check=True)
lha = work / 'AmiArca.lha'
assert lha.exists(), (work / 'out.txt').read_text('latin-1')
shutil.copy(lha, out / 'AmiArca.lha')
print(out)
