# AmiArca-Archivformat

**Formatversion 1**, festgelegt am 30.12.2026. Änderungen, die ein Leser dieser
Version nicht versteht, brauchen eine neue Versionsnummer (Abschnitt 12).

## 1. Grundregeln

- Alle Zahlen sind vorzeichenlos und **Big-Endian**: `u8`, `u16`, `u32`, `u64`.
  Es gibt keine Füllbytes außer den genannten.
- Reservierte Felder schreibt man als 0; Leser ignorieren sie.
- **CRC32** ist die von ZIP, gzip und PNG: Polynom `0xEDB88320` (gespiegelt),
  Startwert und Schluss-XOR `0xFFFFFFFF`. Prüfwert für `"123456789"`:
  `0xCBF43926`.
- „Position“ meint immer ein Byte im **Blockstrom**, ab 0.
- Zahlen in den Tabellen sind dezimal, sofern nicht `0x` davorsteht.

## 2. Aufbau

```text
Datensätze (Ordner, Datei, Inhalt ...)
  -> Blöcke: 1..Blockgröße Byte roh, einzeln gepackt
    -> Blockstrom: Datenblöcke, Katalogblöcke, Endeblock hintereinander
      -> Segmente: Kopf + Stück des Blockstroms + Fuß
```

1. Ein **Block** darf über Segmentgrenzen laufen, der Endeblock nicht.
2. Ein **Datensatz** läuft nie über eine Blockgrenze. Passt er nicht mehr, wird
   der Block vorzeitig abgeschlossen; große Dateien werden auf viele
   Inhaltssätze verteilt. Jeder Block beginnt also mit einem Datensatz, und
   jeder unbeschädigte Block lässt sich ohne seine Nachbarn auswerten.

## 3. Segment

Datei aus Kopf (64 Byte), Nutzdaten und Fuß (16 Byte). Die gesamte Datei
einschließlich Kopf und Fuß ist nie größer als die eingestellte Segmentgröße.

### Kopf

| Ab | Typ | Feld |
|---|---|---|
| 0 | 8 Byte | Kennung `AmiArca` und `0x1A` |
| 8 | u16 | Formatversion = 1 |
| 10 | u16 | Kopflänge = 64 |
| 12 | u32 | kritische Merkmale; unbekanntes Bit: Archiv ablehnen |
| 16 | u32 | optionale Merkmale; unbekanntes Bit: ignorieren |
| 20 | u64 | Archiv-ID, in allen Segmenten gleich, nicht 0 |
| 28 | u32 | Segmentnummer, ab 1 |
| 32 | u64 | Position des ersten Nutzdatenbytes |
| 40 | u32 | Abstand vom Beginn der Nutzdaten zum ersten Blockkopf, der in diesem Segment beginnt. `0xFFFFFFFF` oder ein Wert ab der Nutzdatenlänge = keiner |
| 44 | u32 | Blockgröße: 16384, 32768 oder 65536 |
| 48 | u32 | eingestellte Segmentgröße |
| 52 | u32 | benutzte Verfahren: Bit n = Verfahren n kann vorkommen |
| 56 | u32 | reserviert |
| 60 | u32 | CRC32 über Byte 0–59 |

### Fuß (die letzten 16 Byte der Datei)

| Ab | Typ | Feld |
|---|---|---|
| 0 | 4 Byte | Kennung `AAsf` |
| 4 | u32 | Länge der Nutzdaten |
| 8 | u32 | Bit 0: letztes Segment; übrige Bits 0 |
| 12 | u32 | CRC32 über die ganze Datei ohne diese letzten 4 Byte |

Dateigröße = 64 + Nutzdaten + 16. Segmente dürfen kürzer sein als die
eingestellte Größe. Maßgeblich für die Lage ist allein die Position im Kopf;
bei lückenlosen Segmenten gilt: Position + Nutzdatenlänge = Position des
nächsten.

**Dateinamen** haben für das Lesen keine Bedeutung. Üblich sind
`backup_0001.arca` und auf Wunsch `ARCA0001.ACA`; ab 10000 wächst die Nummer
auf fünf Stellen (nicht bei 8.3-Namen, dort ist bei 9999 Schluss).

## 4. Block

Kopf (32 Byte), dann die gespeicherten Daten.

| Ab | Typ | Feld |
|---|---|---|
| 0 | 4 Byte | Kennung `AAbk` |
| 4 | u8 | Art: 1 Daten, 2 Katalog, 3 Ende; unbekannt ab 128: überspringen, sonst ablehnen |
| 5 | u8 | Verfahren: 0 keines, 1 LZ4, 3 XPK; 2 vorgemerkt (Deflate), übrige bis 31 frei |
| 6 | u16 | Merkmale = 0; sonst ablehnen |
| 8 | u32 | laufende Nummer über alle Blöcke, ab 0 |
| 12 | u32 | Rohlänge, 1 bis Blockgröße |
| 16 | u32 | gespeicherte Länge, 1 bis Rohlänge |
| 20 | u32 | untere 32 Bit der Archiv-ID |
| 24 | u32 | CRC32 der **Rohdaten** |
| 28 | u32 | CRC32 über Byte 0–27 |

Die Archiv-ID im Blockkopf verhindert, dass die Suche nach einem Schaden in den
Blöcken eines *mitgesicherten* AmiArca-Archivs landet.

- **Verfahren 0:** gespeicherte Länge = Rohlänge.
- **Verfahren 1:** ein einzelner Block im LZ4-Blockformat, ohne LZ4-Rahmen und
  ohne Bezug auf frühere Blöcke.
- **Verfahren 3 (nur Amiga):** `u32` CRC32 über alle folgenden gespeicherten Bytes,
  dann ein vollständiger XPK-Datenstrom (`XPKF`), wie ihn `xpkmaster.library` für
  diesen einen Block liefert. Er nennt das benutzte XPK-Modul selbst (zum Beispiel
  `NUKE`, `SQSH` oder `PWPK` für PowerPacker). Die CRC32 **muss** vor dem Entpacken
  stimmen, weil XPK-Module defekte Daten nicht zuverlässig abfangen. Zum Entpacken
  sind `xpkmaster.library` und dasselbe Modul nötig.
- Wird ein Block durch Packen nicht kleiner, **muss** Verfahren 0 benutzt
  werden. In einem Archiv dürfen alle Verfahren gemischt vorkommen.
- Beim Entpacken muss genau die Rohlänge herauskommen und die CRC32 stimmen.
- **Jeder Leser muss die Verfahren 0 und 1 und alle Blockgrößen beherrschen.**

**Weitere Verfahren** können später eine Nummer bekommen, ohne dass sich das
übrige Format ändert. Ein Leser, der eines nicht kennt, sagt das schon beim
Öffnen (Segmentkopf, Feld „benutzte Verfahren“), behandelt die betroffenen Blöcke
wie defekte und entpackt alles andere. Für jedes neue Verfahren gilt: Blöcke
bleiben unabhängig voneinander, die Rohlänge bleibt höchstens 64 KB, und der
Speicherbedarf beim Entpacken wird hier angegeben.

## 5. Datensätze in Datenblöcken

Jeder Satz hat einen Kopf von 12 Byte:

| Ab | Typ | Feld |
|---|---|---|
| 0 | u8 | `0xAA` |
| 1 | u8 | Satzart; unbekannt ab 128: überspringen, sonst ablehnen |
| 2 | u16 | reserviert |
| 4 | u32 | Eintragsnummer: 0 für Archivangaben, sonst ab 1 fortlaufend |
| 8 | u32 | Länge des Satzinhalts ohne diesen Kopf |

### Satzart 1: Archivangaben

Erster Satz des Archivs, genau einmal. Inhalt: Zusatzfelder (siehe unten), alle
freiwillig: Programmname und -version, Quellpfad (nur zur Information) und Datum.

### Satzart 2: Eintrag

| Ab | Typ | Feld |
|---|---|---|
| 0 | u8 | 1 Datei, 2 Ordner, 3 Softlink |
| 1 | u8 | Kodierung des Pfads: 0 Amiga-Bytes, 1 UTF-8 (NFC) |
| 2 | u16 | Länge des Pfads |
| 4 | u32 | Protection-Bits wie `fib_Protection` |
| 8 | u32 | Datum: Tage seit 1.1.1978 |
| 12 | u32 | Minuten seit Mitternacht |
| 16 | u32 | Ticks (1/50 s) in der Minute |
| 20 | u64 | erwartete Größe; Ordner und Links 0 |
| 28 | Bytes | Pfad, danach Zusatzfelder bis zum Satzende |

Das Datum ist Ortszeit ohne Zeitzone, wie auf dem Amiga üblich. „Amiga-Bytes“
sind die unveränderten Bytes des Dateisystems; angezeigt werden sie als
ISO-8859-1.

Einträge stehen in Tiefensuche: zuerst der Ordner, dann alles darin, ohne
fremde Einträge dazwischen. Der Quellordner selbst wird nicht gespeichert. Leere
Ordner sind gewöhnliche Ordner ohne Inhalt. Nach einem Ordner oder Softlink
folgt kein Inhalts- oder Abschlusssatz.

### Satzart 3: Inhalt

| Ab | Typ | Feld |
|---|---|---|
| 0 | u64 | Stelle in der Datei |
| 8 | Bytes | 1 oder mehr Datenbytes |

Die Sätze einer Datei folgen lückenlos und aufsteigend aufeinander. Fehlt
durch Beschädigung einer, zeigt die Stelle des nächsten die Lücke.

### Satzart 4: Abschluss einer Datei

Auch bei leeren Dateien vorhanden.

| Ab | Typ | Feld |
|---|---|---|
| 0 | u64 | tatsächlich gespeicherte Größe |
| 8 | u32 | Zustand: 0 in Ordnung, 1 während des Lesens geändert, 2 Lesefehler (unvollständig), 3 nicht lesbar (kein Inhalt) |

Eine Datei ist nur dann vollständig, wenn Eintrag, alle Inhaltssätze ohne Lücke
und der Abschluss mit passender Größe vorliegen. Eine eigene Datei-Prüfsumme gibt
es nicht, weil jedes Byte schon durch die CRC32 der Rohdaten geschützt ist.

### Zusatzfelder

`u16` Kennung, `u16` Länge, Daten. Ist Bit 15 der Kennung gesetzt und das Feld
unbekannt, wird es übersprungen, sonst wird der Eintrag als nicht lesbar
gemeldet.

| Kennung | Inhalt |
|---|---|
| 0x0001 | Zielpfad eines Softlinks (Pflicht bei Art 3) |
| 0x8001 | Kommentar, Amiga-Bytes ohne Nullbyte |
| 0x8002 | Besitzer: u16 UID, u16 GID |
| 0x8010 | Programmname und -version, ASCII |
| 0x8011 | Quellpfad, Amiga-Bytes oder UTF-8 |
| 0x8012 | Beginn des Backups: drei u32 wie im Eintrag |

## 6. Katalogblöcke

Folgen auf die Datenblöcke. Sie enthalten je Eintrag einen Satz der Art 16 in
derselben Reihenfolge und mit derselben Eintragsnummer.

| Ab | Typ | Feld |
|---|---|---|
| 0 | u64 | Position des Kopfs des Blocks, in dem der Eintrag beginnt |
| 8 | u32 | Abstand des Eintragssatzes in den Rohdaten |
| 12 | u32 | Zustand wie im Abschluss; Ordner und Links 0 |
| 16 | u64 | gespeicherte Größe |
| 24 | u32 | Protection-Bits |
| 28 | 3 × u32 | Datum |
| 40 | u8 | Art |
| 41 | u8 | Kodierung |
| 42 | u16 | Länge des Pfads |
| 44 | Bytes | Pfad |

Der Katalog dient dem Auflisten, dem Einzel-Restore und dem Benennen verlorener
Dateien. Bei Widersprüchen gelten die Datenblöcke.

## 7. Endeblock

Letzter Block, Art 3, Verfahren 0, Rohlänge 64. Er liegt vollständig in einem
Segment, direkt vor dessen Fuß. Reicht der Platz nicht (96 Byte), wird das
Segment kürzer abgeschlossen und ein neues begonnen.

| Ab | Typ | Feld |
|---|---|---|
| 0 | u64 | Position des ersten Katalogblocks |
| 8 | u64 | Länge aller Katalogblöcke mit Köpfen |
| 16 | u32 | Anzahl Katalogblöcke |
| 20 | u32 | Anzahl Datenblöcke |
| 24 | u32 | Anzahl Einträge |
| 28 | u32 | Anzahl Segmente |
| 32 | u64 | Gesamtlänge des Blockstroms einschließlich Endeblock |
| 40 | u64 | Summe der gespeicherten Dateigrößen |
| 48 | u32 | Anzahl Einträge mit Zustand ungleich 0 |
| 52 | 3 × u32 | Ende des Backups (Datum) |

Der Leser findet ihn über den Fuß: Kennzeichen „letztes Segment“, dann 96 Byte
vor dem Fuß.

## 8. `backup.info`

ASCII-Textdatei neben den Segmenten, Zeilenende `0x0A`. Sie entsteht erst nach
erfolgreicher Prüfung des fertigen Archivs. Zum Lesen des Archivs ist sie nicht
nötig.

```text
AmiArca-Info 1
id=0123456789ABCDEF
program=AmiArca 0.1
date=2026-12-30 18:00:00
entries=1915
errors=0
segments=2
segment=1 840000 1A2B3C4D backup_0001.arca
segment=2 311204 5E6F7081 backup_0002.arca
crc=90ABCDEF
```

Je Segment: Nummer, Dateigröße, CRC32 aus dem Fuß, Name. `crc` ist die CRC32
aller vorangehenden Bytes der Datei. Unbekannte Zeilen werden ignoriert.

| Befund | Bedeutung |
|---|---|
| kein Endeblock | unvollständig, Vorhandenes ist trotzdem entpackbar |
| Endeblock, keine passende `backup.info` | vollständig geschrieben, Prüfung nicht belegt |
| `backup.info` mit gleicher ID | vollständig und nach dem Schreiben geprüft |

## 9. Grenzwerte

Leser prüfen sie, **bevor** sie Speicher anfordern oder einer Länge folgen.

| Größe | Höchstwert |
|---|---|
| Rohlänge eines Blocks | Blockgröße des Archivs, nie über 65536 |
| Satz außer Inhalt, mit Kopf | 4096 |
| Pfad | 1024 Byte |
| Pfadteil | 255 Byte (Amiga: 107) |
| Tiefe | 64 Ebenen |
| Kommentar | 255 Byte (Amiga: 79) |
| Zielpfad eines Links | 1024 Byte |
| Segmentgröße | 1024 bis 2147483647 |
| Segmente | 65535 |
| Einträge | 4294967294 |

Was auf dem Zielsystem nicht darstellbar ist (Namenslänge, Dateigröße), meldet
das Programm; es kürzt nie stillschweigend.

## 10. Pfade und Sicherheit

Pfade sind relativ, Trenner ist `/`, ohne `/` am Ende. Ein Leser **muss**
Einträge ablehnen, deren Pfad

- leer ist, mit `/` beginnt oder endet oder `//` enthält,
- einen Teil `.` oder `..` hat,
- ein Nullbyte, `:` oder ein Steuerzeichen (0–31, 127) enthält,
- unterhalb eines Softlinks oder einer Datei desselben Archivs liegt.

Unter AmigaDOS bedeuten `/` am Anfang und `//` „übergeordneter Ordner“, `:`
trennt Laufwerke ab. Auf Windows werden zusätzlich `\` und die dort unzulässigen
Zeichen und Namen ersetzt, unter Unix nichts weiter. Softlinks legt der Leser
zuletzt an, auf dem PC gar nicht. Vor dem Schreiben prüft er, dass auch im Ziel
kein Link auf dem Weg liegt.

Prüfsummen schützen vor Defekten, nicht vor absichtlicher Veränderung.

## 11. Lesen beschädigter Archive

1. Segmente am Kopf erkennen, nach Archiv-ID und Nummer ordnen. Fremde und
   doppelte melden.
2. Den Blockstrom der Reihe nach lesen. Stimmt die CRC32 eines Blockkopfs,
   ist auch seine Länge vertrauenswürdig: Bei defekten **Daten** geht es
   direkt hinter dem Block weiter.
3. Bei defektem **Blockkopf** oder fehlendem Segment: ab der nächsten bekannten
   Stelle Byte für Byte nach der Kennung `AAbk` suchen. Ein Treffer gilt nur mit
   richtiger Kopf-CRC32 und Archiv-ID. Der Abstand im Segmentkopf nennt
   den ersten Blockanfang eines Segments direkt.
4. Im nächsten heilen Block beginnt sofort ein Satz. Inhaltssätze einer Datei,
   deren Eintrag verloren ging, werden über Eintragsnummer und Katalog
   zugeordnet, sonst verworfen und gezählt.
5. Lücken in den Eintragsnummern zeigen, wie viele Einträge fehlen; ihre Namen
   stehen im Katalog.

Ein defekter Block kostet somit nur die Dateien, die ganz oder teilweise in
ihm liegen; ein fehlendes Segment die, deren Blöcke es berührt.

## 12. Versionen

- Ein Leser lehnt unbekannte Formatversionen und unbekannte kritische Merkmale
  mit klarer Meldung ab.
- Erweiterungen, die alte Leser gefahrlos übergehen können, bekommen Kennungen
  im optionalen Bereich und keine neue Version.
- Jede Änderung mit neuer Version braucht neue Golden-Archive; die alten
  bleiben in den Tests.

## 13. Beispiel

Ein leerer Ordner `Leer` und die Datei `Hallo` (13 Byte, Kommentar `Gruß`),
unkomprimiert, Blockgröße 65536, Datum 30.12.2026 18:00. Erzeugt mit
`python3 tools/arca_spec.py example`.

```text
0000  41 6D 69 41 72 63 61 1A 00 01 00 40 00 00 00 00  AmiArca....@....
0010  00 00 00 00 01 23 45 67 89 AB CD EF 00 00 00 01  .....#Eg........
0020  00 00 00 00 00 00 00 00 00 00 00 00 00 01 00 00  ................
0030  00 0C D1 40 00 00 00 01 00 00 00 00 04 EE 0C D0  ...@............
0040  41 41 62 6B 01 00 00 00 00 00 00 00 00 00 00 A6  AAbk............
0050  00 00 00 A6 89 AB CD EF B3 C8 BF E9 ED 85 B4 84  ................
0060  AA 01 00 00 00 00 00 00 00 00 00 00 AA 02 00 00  ................
0070  00 00 00 01 00 00 00 20 02 00 00 04 00 00 00 00  ....... ........
0080  00 00 45 E7 00 00 04 38 00 00 00 00 00 00 00 00  ..E....8........
0090  00 00 00 00 4C 65 65 72 AA 02 00 00 00 00 00 02  ....Leer........
00A0  00 00 00 29 01 00 00 05 00 00 00 00 00 00 45 E7  ...)..........E.
00B0  00 00 04 38 00 00 00 00 00 00 00 00 00 00 00 0D  ...8............
00C0  48 61 6C 6C 6F 80 01 00 04 47 72 75 DF AA 03 00  Hallo....Gru....
00D0  00 00 00 00 02 00 00 00 15 00 00 00 00 00 00 00  ................
00E0  00 48 61 6C 6C 6F 20 41 6D 69 67 61 21 0A AA 04  .Hallo Amiga!...
00F0  00 00 00 00 00 02 00 00 00 0C 00 00 00 00 00 00  ................
0100  00 0D 00 00 00 00 41 41 62 6B 02 00 00 00 00 00  ......AAbk......
0110  00 01 00 00 00 79 00 00 00 79 89 AB CD EF E3 E9  .....y...y......
0120  DF 37 81 07 28 55 AA 10 00 00 00 00 00 01 00 00  .7..(U..........
0130  00 30 00 00 00 00 00 00 00 00 00 00 00 0C 00 00  .0..............
0140  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
0150  45 E7 00 00 04 38 00 00 00 00 02 00 00 04 4C 65  E....8........Le
0160  65 72 AA 10 00 00 00 00 00 02 00 00 00 31 00 00  er...........1..
0170  00 00 00 00 00 00 00 00 00 38 00 00 00 00 00 00  .........8......
0180  00 00 00 00 00 0D 00 00 00 00 00 00 45 E7 00 00  ............E...
0190  04 38 00 00 00 00 01 00 00 05 48 61 6C 6C 6F 41  .8........HalloA
01A0  41 62 6B 03 00 00 00 00 00 00 02 00 00 00 40 00  Abk...........@.
01B0  00 00 40 89 AB CD EF 28 D5 C9 93 10 D8 20 6D 00  ..@....(..... m.
01C0  00 00 00 00 00 00 C6 00 00 00 00 00 00 00 99 00  ................
01D0  00 00 01 00 00 00 01 00 00 00 02 00 00 00 01 00  ................
01E0  00 00 00 00 00 01 BF 00 00 00 00 00 00 00 0D 00  ................
01F0  00 00 00 00 00 45 E7 00 00 04 38 00 00 00 00 41  .....E....8....A
0200  41 73 66 00 00 01 BF 00 00 00 01 AB D1 1A 09     Asf............
```

| Ab | Inhalt |
|---|---|
| 0000 | Segmentkopf: ID `0123456789ABCDEF`, Segment 1, Position 0, erster Block bei 0 |
| 0040 | Blockkopf: Daten, Verfahren 0, Block 0, 166 Byte |
| 0060 | Satz 1 (Archivangaben, leer), dann Eintrag 1 `Leer` und Eintrag 2 `Hallo` |
| 00CD | Satz 3: Inhalt ab Stelle 0; danach Satz 4: Größe 13, Zustand 0 |
| 0106 | Blockkopf: Katalog, Block 1, 121 Byte, zwei Katalogsätze |
| 019F | Endeblock |
| 01FF | Segmentfuß: 447 Byte Nutzdaten, letztes Segment |

`tools/arca_spec.py` ist eine ausführbare Fassung dieser Spezifikation.
`python3 tools/arca_spec.py selftest` prüft Rundläufe mit allen Blockgrößen und
vielen Segmentgrößen sowie fehlende, vertauschte und beschädigte Segmente. LZ4
liest es auch aus Blöcken des offiziellen Packers (getrennt geprüft).
