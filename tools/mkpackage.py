#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Ronny Krueger
"""Collects the files of a release for Aminet and packs them. Nothing is uploaded.

  mkpackage.py AMIGAOS_FOLDER

AMIGAOS_FOLDER holds C/lha; the archive is packed in the emulator, so that
protection bits are right. Only the programs with their manuals: the sources are on
GitHub. The result is in a new folder build/release-DATE-TIME:
AmiArca.lha, AmiArca.readme, AmiArca-Boot.adf.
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


def mkicon(path, *args):
    path.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, ROOT / 'tools/mkicon.py', path, *args], check=True)


# name, picture, type and options, position (640x256, then the two sets in the drawer Icons)
VIEW = 'tool=SYS:Utilities/MultiView'
ICONS = [
    ('AmiArca', 'chest', ['tool', 'stack=16384'], '45,6', '45,6'),
    ('AmiArca.020', 'chest', ['tool', 'stack=16384'], '185,6', '185,6'),
    ('Make-Bootdisk', 'bootdisk', ['project', 'tool=Installer', 'tt=APPNAME=AmiArca', 'tt=MINUSER=AVERAGE', 'tt=DEFUSER=AVERAGE',
                                   'tt=PRETEND=FALSE', 'tt=LOGFILE=T:AmiArca-install.log'], '325,6', '325,6'),
    ('AmiArca.guide', 'guide', ['project', VIEW], '52,46', '52,70'),
    ('AmiArca_deutsch.guide', 'guide', ['project', VIEW], '212,46', '212,70'),
    ('LICENSE', 'doc', ['project', VIEW], '352,46', '352,70'),
]


for f in ('AmiArca', 'AmiArca.020', 'AmiArcaCLI', 'AmiArcaCLI.020', 'AmiArca-Boot.adf'):
    b = (ROOT / 'bin/amiga' / f).read_bytes()
    if f.endswith('.adf'):
        (out / f).write_bytes(b)
    else:
        assert ('AmiArca%s %s (' % ('CLI' if 'CLI' in f else '', version)).encode() in b, f + ' has another version'
    (D / f).write_bytes(b)
for g in ('AmiArca.guide', 'AmiArca_deutsch.guide'):
    text('dist/' + g, D / g)
text('dist/AmiArca.readme', out / 'AmiArca.readme')
shutil.copy(ROOT / 'LICENSE', D); shutil.copy(ROOT / 'LICENSE-PLUGINS', D); shutil.copy(ROOT / 'dist/Make-Bootdisk', D)
# for writing plugins: same layout as in the sources, so that the Makefile works
for f in sorted((ROOT / 'plugins').iterdir()):
    if f.suffix not in ('.c', '.s') and f.name not in ('Makefile', 'LICENSE'):
        continue
    (D / 'Developer/plugins').mkdir(parents=True, exist_ok=True)
    (D / 'Developer/plugins' / f.name).write_bytes(f.read_bytes().replace(b'\r\n', b'\n'))
(D / 'Developer/include').mkdir()
for src, dst in (('include/amiarca_plugin.h', 'include/amiarca_plugin.h'), ('docs/plugins.md', 'plugins.md')):
    b = (ROOT / src).read_bytes().replace(b'\r\n', b'\n')
    if dst == 'plugins.md':             # it is one level higher here, and the other documents are missing
        b = b.replace(b'(../', b'(').replace(b'(archive-format.md', b'(https://github.com/dangelrk/AmiArca/blob/main/docs/archive-format.md').replace(b'(LICENSE-PLUGINS)', b'(../LICENSE-PLUGINS)')
    (D / 'Developer' / dst).write_bytes(b)
for name, picture, args, pos, pos2 in ICONS:
    assert (D / name).exists(), name
    mkicon(D / (name + '.info'), picture, *args, 'pos=' + pos)
    mkicon(D / 'Icons/640x512' / (name + '.info'), picture + ':full', *args, 'pos=' + pos2)
    mkicon(D / 'Icons/RTG' / (name + '.info'), picture + ':rtg', *args, 'pos=' + pos2)
mkicon(D / 'Icons/640x512.info', 'drawer', 'drawer', 'pos=50,6', 'win=60,40,460,150')
mkicon(D / 'Icons/RTG.info', 'drawer:rtg', 'drawer', 'pos=170,6', 'win=60,40,460,150')
mkicon(D / 'Icons.info', 'drawer', 'drawer', 'pos=52,112', 'win=50,30,300,90')
mkicon(D / 'Developer.info', 'drawer', 'drawer', 'pos=212,112', 'win=50,30,300,90')
mkicon(work / 'AmiArca.info', 'drawer', 'drawer', 'win=40,20,480,172')
shutil.copy(system / 'C/lha', work / 'lha')
subprocess.run([ROOT / 'tools/emu.sh', 'a1200', work, 'lha >DH0:out.txt -r -e a AmiArca.lha AmiArca.info AmiArca', '300'], check=True)
lha = work / 'AmiArca.lha'
assert lha.exists(), (work / 'out.txt').read_text('latin-1')
shutil.copy(lha, out / 'AmiArca.lha')
print(out)
