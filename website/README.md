# Web page

`amiarca.html` is the source of https://planet-rk.de/ami/amiarca.html, in German like the other
pages there. `python3 website/preview.py` builds a preview, together with the manual made from
`dist/AmiArca_deutsch.guide`, in `build/website/`. In the preview the links to the other programs
and the visitor counter do not work.

The site itself is in the AmiCloud repository. Its copy of the page and of the pictures comes from
here: change them here first.

## What was done to publish it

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
