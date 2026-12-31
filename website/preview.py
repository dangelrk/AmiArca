#!/usr/bin/env python3
"""Builds the draft of the AmiArca web pages into build/website/ (git-ignored).

    python3 website/preview.py

Uses the generator of the real site (../AmiCloud/website/build.py) without changing it or
its dist/ folder, so the draft cannot be uploaded with the other pages by accident.
"""
import re
import shutil
import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
SITE = ROOT.parent / 'AmiCloud/website'
sys.path.insert(0, str(SITE))
import build  # noqa: E402

OUT = ROOT / 'build/website'
version = re.search(r'AA_VERSION\s+"(.*?)"', (ROOT / 'include/version.h').read_text())[1]
versions = {**build.lies_versionen(), 'amiarca': version}
build.PROJEKTE['amiarca'] = ('AmiArca', 'Backup')
build.DOWNLOADS['amiarca'] = 'https://aminet.net/package/disk/bakup/AmiArca'
build.LHA['amiarca'] = '/files/ami/AmiArca.lha'
build.GITHUB['amiarca'] = 'https://github.com/dangelrk/AmiArca'
build.HANDBUCH_BILDER['amiarca'] = {
    'node-window': [('ar-laeuft', 'AmiArca sichert eine Partition.')],
    'node-restore': [('ar-frage', 'Rückfrage bei einer vorhandenen Datei.')],
    'node-verify': [('ar-cli', 'AmiArcaCLI LIST zeigt den Inhalt eines Archivs.')],
}
build.SRC, build.IMG, build.DIST = HERE, HERE / 'img', OUT
(OUT / 'assets').mkdir(parents=True, exist_ok=True)
(OUT / 'img').mkdir(exist_ok=True)
shutil.copy(SITE / 'src/assets/style.css', OUT / 'assets')
build.baue_seite('amiarca', versions)


def numbered(m):
    items = re.split(r'(?:^|\n)\d+\. ', m[1])[1:]
    return '<ol>' + ''.join('<li>%s</li>' % ' '.join(i.split()) for i in items) + '</ol>'


guide = (ROOT / 'dist/AmiArca_deutsch.guide').read_text('utf-8').replace('@VERSION@', version)
guide = re.sub(r'^@(toc|next|prev) .*\n', '', guide, flags=re.M)
part, contents = build.guide_nach_html(guide)
part = re.sub(r'<pre>(1\. .*?)</pre>', numbered, part, flags=re.S)
part = re.sub(r'(?<!["=])(https://github\.com/[\w/]+)', r'<a href="\1">\1</a>', part)
body = (f'<main class="wrap"><h1>AmiArca</h1><p class="lead">Handbuch – Backup für AmigaOS · Version {version}</p>'
        f'<nav class="inhalt"><strong>Inhalt</strong><ol>{"".join(contents)}</ol></nav>{part}</main>')
build.handbuch_seite('amiarca', '', body, versions)

for page in OUT.glob('*.html'):
    s = page.read_text('utf-8')
    page.write_text(s.replace('</head>', '<meta name="robots" content="noindex, nofollow">\n</head>', 1), 'utf-8')
    for name in set(re.findall(r'img/([\w-]+\.png)', s)):
        shutil.copy(HERE / 'img' / name, OUT / 'img')
if build.fehlende_bilder:
    sys.exit('missing pictures: ' + ', '.join(sorted(build.fehlende_bilder)))
print(OUT / 'amiarca.html')
