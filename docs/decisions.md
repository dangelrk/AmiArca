# Entscheidungen

Datum jeweils 30.12.2026. „Messung“ verweist auf den Anhang.

| Nr. | Entscheidung | Grund |
|---|---|---|
| E1 | Eigenes Repository ohne AmiCloudCore | siehe PLAN.md, Abschnitt 2 |
| E2 | Kickstart ab 2.04 | Vorgabe des Auftraggebers |
| E3 | Kompression wählbar: keine, LZ4, Deflate | Vorgabe; Messung zeigt zwei klar verschiedene Einsatzfälle |
| E4 | Eigener LZ4-Packer statt der LZ4-Quelle | auf dem 68000 zwölfmal so schnell (52,5 statt 4,3 KB/s), einige KB statt 27 KB groß, auf allen Plattformen dieselben Bytes. Preis: 68,3 statt 65,3 % Archivgröße |
| E5 | Deflate mit zlib 1.4, Schalter `Z_SOLO` | läuft unverändert mit vbcc und auf dem 68000; eigener Speicherverwalter möglich |
| E6 | Blockgröße 16/32/64 KB, Standard 32 KB | Größere Blöcke bringen kaum Packrate und keine Geschwindigkeit |
| E7 | CRC32 über Rohdaten jedes Blocks und über jedes Segment, **keine** CRC32 je Datei | Jeder Durchgang kostet auf dem 68000 Zeit; die Datei-Prüfsumme würde nichts zusätzlich erkennen |
| E8 | CRC32 in Assembler | 111,5 statt 39,7 KB/s |
| E9 | Kein Datensatz über Blockgrenzen | jeder heile Block ist für sich auswertbar; „Weitermachen nach Fehlern“ wird einfach |
| E10 | Archiv-ID auch im Blockkopf | sonst könnte die Suche nach einem Schaden in einem mitgesicherten Archiv landen |
| E11 | Vorauswahl LZ4 auf 68000/68010 | Messung |
| E12 | Vorauswahl Deflate Stufe 1 ab 68020 | **vorläufig**, bis zur Messung auf dem echten A1200/030 |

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

### A1200

Der emulierte A1200 (68020/030-Einstellung) ist nicht zeitlich geeicht; seine Werte
(LZ4 77 KB/s, Deflate 1 5–7 KB/s) taugen nicht für Aussagen über einen echten
68030 mit 50 MHz. **Offen, bis auf dem Gerät gemessen wurde.**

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
