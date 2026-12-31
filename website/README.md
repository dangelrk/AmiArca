# Web page (draft)

`amiarca.html` is the page for https://planet-rk.de/ami/, in German like the other pages
there. **It is not published and nothing links to it.** `python3 website/preview.py` builds it,
together with the manual made from `dist/AmiArca_deutsch.guide`, into `build/website/`.
In the preview the links to the other programs and the visitor counter do not work.

The site itself is in the AmiCloud repository, which is public. That is why the draft is kept here.

## Publishing, after the release

1. AmiArca.lha is on Aminet (`disk/bakup`), and the GitHub repository is public.
2. PlanetRK: add AmiArca to `PROGRAMME` in `website/tools/ami_archive.py`, put
   `AmiArca-<version>.lha` and `.readme` into the release folder, run the script.
3. AmiCloud: copy `amiarca.html` to `website/src/` and `img/ar-*.png` to `website/img/`; take
   the entries for `PROJEKTE`, `DOWNLOADS`, `LHA`, `GITHUB`, `HANDBUCH_BILDER`, the version and
   the manual from `preview.py` into `website/build.py`. The entry in `PROJEKTE` puts AmiArca
   into the navigation of every page.
4. Add a card to `website/src/index.html` there ("Vier Programme" becomes five) and to
   `website/src/index.html` of PlanetRK.
5. Build and upload both, PlanetRK first.
