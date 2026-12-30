# Entscheidungen

Datum jeweils 30.12.2026. „Messung“ verweist auf den Anhang.

| Nr. | Entscheidung | Grund |
|---|---|---|
| E1 | Eigenes Repository ohne AmiCloudCore | siehe PLAN.md, Abschnitt 2 |
| E2 | Kickstart ab 2.04 | Vorgabe des Auftraggebers |
| E3 | Kompression wählbar: keine, LZ4 schnell; LZ4 gründlich, falls die Messung in Phase 2 es rechtfertigt | Vorgabe; ein Format und ein Entpacker für alle Stufen |
| E4 | Eigener LZ4-Packer statt der LZ4-Quelle | auf dem 68000 zwölfmal so schnell (52,5 statt 4,3 KB/s), einige KB statt 27 KB groß, auf allen Plattformen dieselben Bytes. Preis: 68,3 statt 65,3 % Archivgröße |
| E5 | **Kein Deflate** in Version 1 (Auftraggeber) | 16- bis 22-mal langsamer beim Packen als LZ4 (Stufe 1), auf dem A500 fast 3 h je 29 MB; spart zlib, rund 70 KB RAM und viel Testaufwand. Nummer 2 bleibt im Format vorgemerkt |
| E6 | Blockgröße 16/32/64 KB, **Standard 64 KB** | 1,6 Prozentpunkte kleiner als 32 KB (gründlich: 2,7), gleich schnell, kostet 64 KB RAM mehr. LZ4 kann ohnehin nur 64 KB zurückgreifen |
| E7 | CRC32 über Rohdaten jedes Blocks und über jedes Segment, **keine** CRC32 je Datei | Jeder Durchgang kostet auf dem 68000 Zeit; die Datei-Prüfsumme würde nichts zusätzlich erkennen |
| E8 | CRC32 in Assembler | 111,5 statt 39,7 KB/s |
| E9 | Kein Datensatz über Blockgrenzen | jeder heile Block ist für sich auswertbar; „Weitermachen nach Fehlern“ wird einfach |
| E10 | Archiv-ID auch im Blockkopf | sonst könnte die Suche nach einem Schaden in einem mitgesicherten Archiv landen |
| E11 | Vorauswahl LZ4 schnell auf allen Rechnern | Messung |
| E13 | Schnittstelle für weitere Verfahren | Wunsch des Auftraggebers; siehe architecture.md und archive-format.md, Abschnitt 4 |
| E14 | Keine Gruppierung nach Dateityp | bringt höchstens 0,3 Prozentpunkte; verlangt Sortieren aller Dateien im RAM und zerreißt die Ordnerreihenfolge |
| E15 | Nicht „solid“ über Blockgrenzen | beim schnellen Packen kein Gewinn gegenüber 64-KB-Blöcken; ein defekter Block würde alle folgenden unlesbar machen |
| E16 | Externe Packer über XPK, Verfahren 3 | Wunsch des Auftraggebers; ein Anschluss deckt viele Packer ab, auch PowerPacker (`PWPK`). Nur Amiga, nie Vorauswahl. Anbindung in Phase 4 |
| E17 | Formatversion 1 festgelegt | Auftraggeber, 30.12.2026 |

## Anhang: Messung Kompression

**Daten:** 1915 Dateien (28,9 MB) aus einer Kopie einer OS-3.2.3-Systempartition;
für die Zeitmessung daraus 384 KB, gleichmäßig verteilt. Die Probe
packt sich fast genauso wie das Ganze (LZ4 68,3 zu 66,3 %, Deflate Stufe 1
52,0 zu 51,7 %).

**Zeiten:** nur Rechenzeit, ohne Laufwerk. `make proto` baut den Test
(`proto/bench.c`), 32-KB-Blöcke.

### A500, 68000 mit 7 MHz, 512 KB Chip + 512 KB Slow

FS-UAE 3.2.35, Modell A500, OS 3.2.3. **Emulation, keine echte Hardware.**

| Verfahren | Größe | Packen KB/s | Entpacken KB/s | Arbeitsspeicher |
|---|---|---|---|---|
| LZ4, Originalquelle | 65,3 % | 4,3 | 38,0 | 16 KB |
| LZ4, eigene C-Fassung | 68,3 % | 18,2 | 98,9 | 16 KB |
| **LZ4, eigener Assembler** | **68,3 %** | **52,5** | **135,2** | **16 KB** |
| **Deflate 1, Fenster 8 KB** | **52,0 %** | **2,9** | **22,8** | **70 KB** |
| Deflate 1, Fenster 16 KB | 51,6 % | 3,3 | 25,4 | 134 KB |
| Deflate 3, Fenster 16 KB | 51,0 % | 3,0 | 26,3 | 134 KB |
| Deflate 6, Fenster 16 KB | 49,4 % | 2,0 | 27,1 | 134 KB |

CRC32: C 39,7 KB/s, zlib 54,9 KB/s, Assembler 111,5 KB/s.

Blockgröße (Assembler-LZ4): 16 KB 69,7 %, 32 KB 68,3 %, 64 KB 68,1 %, jeweils
rund 52 KB/s.

### Hochrechnung A500: ganzes Backup

Aus den Werten oben **berechnet** (Packen + CRC32 über Rohdaten und Segmente).
Laufwerkszeiten kommen dazu und sind noch nicht gemessen.

| Einstellung | Backup | Prüfen | 28,9-MB-Systempartition |
|---|---|---|---|
| Keine | 196 MB/h | 196 MB/h | 8 + 8 min |
| LZ4 | 103 MB/h | 156 MB/h | 16 + 11 min |
| Deflate 1 | 10 MB/h | 61 MB/h | 2 h 49 min + 27 min |
| Deflate 6 | 7 MB/h | 70 MB/h | 4 h 1 min + 24 min |

### A1200, emuliert

Grundausstattung: FS-UAE, 68EC020/14 MHz, nur 2 MB Chip-RAM. Turbokarte: WinUAE
6.1.0, 68030/50 MHz zyklengenau, 32-Bit-RAM (`tools/emu030.sh`). Beides OS 3.2.3.

| Verfahren | Größe | Packen 020 | Entpacken 020 | Packen 030 | Entpacken 030 |
|---|---|---|---|---|---|
| **LZ4, eigener Assembler** | **68,3 %** | **155** | **386** | **878** | **2294** |
| LZ4, eigene C-Fassung | 68,3 % | 58 | 343 | 341 | 1723 |
| Deflate 1, Fenster 8 KB | 52,0 % | 7,0 | 79 | 45 | 463 |
| Deflate 1, Fenster 32 KB | 51,3 % | 8,6 | 94 | 55 | 554 |
| Deflate 6, Fenster 32 KB | 48,7 % | 5,3 | 101 | 35 | 597 |

Angaben in KB/s. CRC32 in Assembler: 371 (020) und 2064 KB/s (030).

Hochrechnung für 28,9 MB, Backup + Prüfen, ohne Laufwerk:

| Einstellung | A1200 Grundausstattung | A1200 68030/50 |
|---|---|---|
| Keine | 5 min | 1 min |
| **LZ4** | **9 min** | **1,5 min** |
| Deflate 1, Fenster 32 KB | 64 min | 10 min |
| Deflate 6, Fenster 32 KB | 97 min | 15 min |

**Genauigkeit** (`proto/calib.c`, Schleifen mit bekannter Taktzahl): Der
emulierte 68030 braucht 4,1 statt 6 Takte für `dbra` und knapp 24 statt 28 für
`mulu.w`, ist also bis zu 1,5-mal zu schnell. Der emulierte 68EC020 ist bei `dbra`
eher zu langsam (8,3 statt 6), bei `mulu.w` richtig. Die Verhältnisse zwischen
den Verfahren sind belastbar, die Zeiten nur ungefähr. Messung auf echter
Hardware steht aus.

### Gründlicheres LZ4

Größe aller 28,9 MB mit dem offiziellen LZ4-HC (Mac), gleiches Blockformat,
gleicher Entpacker:

| Stufe | 32-KB-Blöcke | 64-KB-Blöcke |
|---|---|---|
| eigener schneller Packer | 66,3 % | 64,4 % |
| HC 2 | 61,4 % | 59,1 % |
| HC 3 | 59,4 % | 56,7 % |
| HC 9 | 59,1 % | 56,2 % |

Zum Vergleich Deflate 1 mit 32 KB: 51,7 %. Mehr als Stufe 3 lohnt nicht. Die
Geschwindigkeit auf dem Amiga ist noch nicht gemessen.

### Freier Speicher

A500 mit 1 MB, OS 3.2.3, ohne Workbench: 938 KB frei nach dem Start, davon
größter Block 514 KB. Mit geladenem Testprogramm (77 KB, enthält alle
Verfahren) und 32 KB Stack bleiben 815 KB. Alle gemessenen Einstellungen liefen
dort. Das Speicherbudget ist damit auf der Bootdiskette unkritisch; mit
laufender Workbench ist es noch zu messen.

### Prüfung des eigenen LZ4-Codes

`proto/test_alz4.c`: auf dem Mac 500.540 Fälle mit AddressSanitizer und
UBSan, darunter Randgrößen, Austausch mit der offiziellen Bibliothek 1.12.0 in
beide Richtungen und defekte Daten; auf dem emulierten 68000 2.064 Fälle, C gegen
Assembler. Keine Fehler.

### Gruppierung, Blockgröße und „solid“

Alle 28,9 MB, auf dem Mac gerechnet, samt geschätzter Satzköpfe (daher leicht andere
Werte als oben). Größe in Prozent des Originals. „Solid“: 32-KB-Blöcke, die auf
die vorigen 64 KB zurückgreifen dürfen.

| Reihenfolge | eigener 32 KB | eigener 64 KB | LZ4 64 KB | LZ4 256 KB | LZ4 solid | HC3 32 KB | HC3 64 KB | HC3 256 KB | HC3 solid |
|---|---|---|---|---|---|---|---|---|---|
| Ordner | 66,9 | **65,3** | 62,6 | 63,3 | 62,7 | 59,6 | **56,9** | 53,8 | 52,8 |
| Typ innerhalb des Ordners | 66,8 | 65,1 | 62,4 | 63,2 | 62,6 | 59,5 | 56,8 | 53,8 | 52,8 |
| Typ über alles | 66,8 | 65,0 | 62,4 | 63,1 | 62,5 | 59,5 | 56,8 | 53,7 | 52,7 |
| Typ und Name über alles | 66,7 | 65,3 | 62,5 | 63,1 | 62,6 | 59,4 | 57,1 | 54,3 | 53,4 |

76 % der Daten sind ausführbare Dateien; schon in Ordnerreihenfolge liegt daher
meist Gleiches neben Gleichem.

### LZ4 gründlich

Eigener Packer in C (`aa_lz4_pack_hc`), 64-KB-Blöcke, vor dem Packen werden alle
Positionen verkettet. Größe über alle 28,9 MB auf dem Mac; Tempo im Emulator
mit `proto/bench_hc.c` und einer Stichprobe von 384 KB (A500: 128 KB).

| Suchtiefe | Größe | 68030/50 | A1200 (68EC020/14) | A500 |
|---|---|---|---|---|
| schnelle Stufe (Assembler) | 64,5 % | 853 KB/s | 154 KB/s | 64 KB/s |
| 1 | 61,4 % | 131 KB/s | 21 KB/s | 5 KB/s |
| 4 | 58,0 % | 117 KB/s | 19 KB/s | 5 KB/s |
| **8 (eingestellt)** | **57,3 %** | **108 KB/s** | **17 KB/s** | **4 KB/s** |
| 16 | 56,9 % | 101 KB/s | – | – |

Zusätzlicher Speicher beim Packen: 128 KB. Entpacken ist gleich schnell. Reines
Packen von 28,9 MB: 030/50 etwa 4,4 Minuten statt 0,6, einfacher A1200 etwa
28 Minuten statt 3, A500 etwa 2 Stunden statt 7 Minuten. Assembler ist dabei nicht
ausgereizt.
