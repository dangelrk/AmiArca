# AmiArca – Entwicklungsplan

Stand: 30.12.2026. Grundlage ist der
[Entwicklungsauftrag](../AmiArca_Claude_Code_Anweisung.md); „§“ verweist auf
dessen Abschnitte. Der Plan legt Reihenfolge und Vorschläge fest.

Das Archivformat wird in zwei Schritten verbindlich: Nach Phase 1 gibt der
Auftraggeber `docs/archive-format.md` zur Umsetzung frei (Entwurfsversion 0,
Archive nicht dauerhaft lesbar). Nach den Austauschtests in Phase 4 und **vor
dem ersten Praxistest mit echten Daten** wird es als Version 1 eingefroren.

## 1. Ausgangslage

Geprüft am 30.12.2026 auf dem Entwicklungs-Mac:

| Punkt | Befund |
|---|---|
| vbcc | vorhanden in `AmiDevIDE/toolchain` (nicht im `PATH`): vbcc 0.9h, m68k-Codegenerator 1.15, vasm 2.0f, vlink 0.18a, NDK 3.2 |
| Minimal-Build | übersetzt und linkt mit `-cpu=68000`, `68020`, `68040` und `68060`, jeweils rund 1,4 KB. **Noch nicht auf einem Amiga oder im Emulator ausgeführt.** |
| Emulatoren | Amiberry, FS-UAE; bestehende Amiberry-Konfiguration ist ein A1200 mit OS 3.2.3 und 68030 |
| 68000-Test | Kickstart 3.2.3 für A500/A600/A2000 (47.115) ist vorhanden, dazu 3.1 (nur A1200) und 1.3. Eine Konfiguration mit 68000 und 1 MB fehlt noch. |
| Kickstart 2.0 | kein ROM gefunden, derzeit nicht testbar |
| Fernsteuerung | `amimcp`/`amiagent` kann Programme starten, Dateien übertragen und Bildschirmfotos machen. Es braucht einen TCP/IP-Stack und taugt daher nicht für den 1-MB-Test. |
| Windows/Linux | weder Cross-Compiler noch Docker auf dem Mac; gebaut wird dort bei Bedarf von Hand |

### Zielgeräte

| Gerät | Rolle |
|---|---|
| A1200, 68030/50 MHz, 128 MB RAM | **Haupteinsatz.** Hier muss es flott sein; Praxistest ab Phase 4 |
| A500, 68000/7 MHz, 1 MB RAM | **Untergrenze.** Muss vernünftig funktionieren; zunächst nur im Emulator prüfbar |
| A500 mit ACA500+, ggf. 68020-Turbokarte | späterer Hardwaretest |
| A500 mit PiStorm | späterer Hardwaretest, schnelle CPU |

## 2. Grundsatzentscheidungen

Vom Auftraggeber am 30.12.2026 entschieden: Nr. 2, 3, 6 und 8. Die übrigen
sind Vorschläge. Alle wandern mit Begründung nach `docs/decisions.md`.

1. **Eigenständiges Repository ohne AmiCloudCore-Submodul.** Der Core zieht
   Netz, JSON und Fließkomma mit und zielt auf 68020. Einzelne Werkzeuge
   (`lhapack.py`, `mkicon.py`) werden bei Bedarf kopiert; Urheber und Lizenz
   sind dieselben.
2. **Kompression ist wählbar:** keine, LZ4 oder Deflate (zlib). Das weicht
   bewusst von §5 ab, der für Version 1 nur ein Verfahren vorsieht.
   Einzelheiten in Abschnitt 4.
3. **Mindestens Kickstart 2.04 (V37), kein 1.3.** GadTools und `ReadArgs()`
   gibt es ab 2.0.
4. **GUI mit Intuition und GadTools.** Beides liegt im ROM. `asl.library` für
   den Dateidialog wird nur benutzt, wenn sie sich öffnen lässt; sonst Pfad
   eintippen. So läuft das Programm auch von einer knappen Bootdiskette.
5. **Ein Prozess, keine Zusatz-Tasks.** Der Kern ruft einen Callback auf, der
   den Fortschritt zeichnet und Abbruch-Gadget und Ctrl-C prüft. Auf 7 MHz
   kann ein Block Sekunden dauern; deshalb auch innerhalb der Kompression in
   kleinen Schritten, soweit das Verfahren es zulässt.
6. **Archiv-Erstellung auch auf dem PC**, gleich in Phase 3.
7. **CRC32, kein SHA-256 in Version 1.** SHA-256 kostet auf dem 68000 viel
   Zeit und schützt ohne Signatur nicht vor Manipulation. Eine
   Algorithmus-Kennung im Format hält den Weg offen.
8. **Keine GitHub Actions und keine anderen kostenpflichtigen Build-Dienste.**
   Gebaut und getestet wird lokal auf dem Mac. Windows und Linux baut der
   Auftraggeber bei Bedarf selbst; dafür gibt es eine Anleitung und ein
   Testkommando.
9. **Zwei Amiga-Programme sind Pflicht:** 68000 (läuft überall, Referenz) und
   68020+ (für den A1200 mit 68030). 68040/68060 nur bei messbarem Vorteil.

## 3. Formatentwurf (Diskussionsgrundlage)

### Schichten

```text
Einträge (Metadaten + Inhalt)       logischer Datenstrom
  -> Blöcke (max. 64 KB roh)        einzeln komprimiert, eigene CRC32
    -> Blockstrom                   fortlaufend, kennt keine Segmente
      -> Segmentdateien             reine Transportgrenzen
```

Alle Zahlen sind Big-Endian mit fester Breite und werden Byte für Byte
geschrieben, nie als C-Struktur. Größen sind 64 Bit breit; der Amiga lehnt
Werte ab, die er nicht verarbeiten kann.

### Segment

- **Kopf:** Kennung, Formatversion, kritische/optionale Flags, Archiv-ID,
  Segmentnummer, Blockgröße des Archivs, Position des Segments im Blockstrom,
  Abstand zum ersten Blockanfang in diesem Segment (oder „keiner“), Kopf-CRC.
- **Nutzdaten:** Ausschnitt des Blockstroms.
- **Fuß:** Nutzdatenlänge, CRC32, Kennzeichen „letztes Segment“. Die Prüfsumme
  steht hinten, damit beim Schreiben kein Zurückspringen nötig ist.

Kopf und Fuß **zählen zur eingestellten Segmentgröße**. Die Archiv-ID ist in
jedem Segment gleich; damit fallen vertauschte, doppelte und fremde Segmente
auf. Weil ein A500 oft keine Uhr hat, wird sie (mindestens 64 Bit) nicht nur aus
dem Datum gebildet, sondern aus mehreren Quellen gemischt. Tests können sie
fest vorgeben.

**Dateinamen:** immer `backup_0001.arca`. 8.3-Namen gibt es nur auf
ausdrücklichen Wunsch (CLI-Option), dann `ARCA0001.ACA`. `.ARC` scheidet aus,
weil es die Endung des alten ARC-Packers ist. Leser erkennen Segmente am Kopf,
nicht am Namen; umbenannte Segmente bleiben also lesbar.

### Block

Kennung, laufende Nummer, Typ, Kompressionsverfahren, Rohlänge, gespeicherte
Länge, Abstand zum ersten Satzanfang in den Rohdaten (Eintragskopf oder
Inhaltsstück, oder „keiner“), CRC32
der **unkomprimierten** Daten, CRC des Blockkopfs. Blöcke sind unabhängig
dekodierbar und fassen mehrere kleine Dateien zusammen. Bringt Kompression
nichts, wird der Block unkomprimiert gespeichert; damit ist sie auch
abschaltbar. Das Verfahren steht in jedem Block, ein Leser braucht also keine
Einstellung vom Benutzer.

### Eintrag

- **Kopf:** Kennung, laufende Nummer, Typ, relativer Pfad als Originalbytes mit
  Kodierungskennung (Amiga-Bytes oder UTF-8), Protection-Bits (32 Bit),
  `DateStamp` (Tage/Minuten/Ticks, Ortszeit), Kommentar, erwartete Größe,
  überspringbare Zusatzfelder.
- **Inhalt:** Stücke mit Eintragsnummer, Position in der Datei und Länge;
  Länge 0 beendet ihn.
- **Abschluss:** tatsächliche Größe, CRC32 der Datei, Status (vollständig,
  während des Lesens geändert, Lesefehler).

Durch die Stücke bleibt das Archiv gültig, wenn eine Datei während des
Backups wächst, schrumpft oder unlesbar wird. Verzeichnisse sind eigene
Einträge; **leere Ordner werden also mitgesichert** und wiederhergestellt.

### Weitermachen nach Schäden

**Ein Fehler im Archiv bricht das Entpacken nicht ab; das ist das normale
Verhalten, keine Option.** Fehlt ein Segment oder ist ein Block defekt, springt
der Leser über die gespeicherten Abstände zum nächsten lesbaren Block und dort
zum nächsten Satzanfang. Eine kaputte Diskette kostet nur die Dateien, die ganz
oder teilweise darauf liegen oder sich einen angeschnittenen Block mit ihnen
teilen.

- **Standard:** Defekte Dateien werden nicht angelegt. Vorhandene Dateien im
  Ziel bleiben unberührt.
- **Option „Defekte behalten“** (GUI und CLI, nicht Standard): Lesbare Teile
  werden an ihrer richtigen Position unter einem eigenen Namen mit Zusatz
  `.defekt` gespeichert, Lücken mit Nullbytes gefüllt. Sie ersetzen nie eine
  vorhandene Datei.
- **Fehlendes Segment:** GUI und interaktive CLI fragen erst nach (anderer
  Pfad, erneut versuchen, überspringen).
- **Am Ende** steht eine Liste der fehlenden und defekten Dateien, auf Wunsch
  auch als Textdatei. Namen, die in der Lücke verloren gingen, kommen aus dem
  Katalog; ist auch der defekt, wird gemeldet, dass die Liste unvollständig
  ist. Der Rückgabewert ist dann 10, nie „Erfolg“.
- **Abgebrochen** wird nur, wenn Weitermachen sinnlos ist: Ziel voll oder nicht
  beschreibbar, zu wenig Speicher, unbekannte Formatversion oder Abbruch durch
  den Benutzer.

### Katalog, Endeblock und `backup.info`

- **Katalog:** komprimierte Blöcke am Ende mit Pfad, Größe und Position jedes
  Eintrags. Eine Position besteht aus der Stelle des Blockkopfs im Blockstrom
  und dem Abstand in den Rohdaten. Er entsteht in einer temporären Datei im
  Ziel, nicht im RAM. Fehlt er, werden die Blöcke der Reihe nach durchgelesen.
- **Endeblock:** feste Größe, unkomprimiert, nie über Segmente geteilt, direkt
  vor dem Fuß des letzten Segments. Er enthält Lage, Länge und CRC des Katalogs
  sowie die Anzahl der Segmente, Einträge und Bytes. Passt er nicht mehr ins
  Segment, beginnt ein neues. Segmente dürfen daher kürzer als die
  Obergrenze sein; maßgeblich ist die Position im Segmentkopf.
- **`backup.info`:** wird erst nach erfolgreicher Verifikation unter einem
  temporären Namen geschrieben und dann umbenannt. Inhalt: Archiv-ID,
  Programmversion, Datum, Anzahl der Einträge, je Segment Nummer, Name, Größe
  und CRC32.

Daraus ergeben sich drei eindeutige Zustände:

| Befund | Bedeutung |
|---|---|
| kein Endeblock | unvollständig |
| Endeblock vorhanden, keine passende `backup.info` | vollständig geschrieben, Prüfung nicht belegt (Hinweis, kein Fehler) |
| `backup.info` mit gleicher Archiv-ID | vollständig und nach dem Schreiben geprüft |

### Schutz vor manipulierten Archiven

- Die Spezifikation enthält eine Tabelle fester Obergrenzen (Pfad, Name,
  Kommentar, Zusatzfelder, Tiefe, Segmentnummer, Blocklängen). Sie werden
  **vor** jeder Speicheranforderung geprüft.
- Abgelehnt werden auf jeder Plattform: `..`, absolute Pfade, `:` in Namen,
  führender `/` und leere Pfadteile (beides heißt unter AmigaDOS
  „übergeordnetes Verzeichnis“), dazu Backslash, Laufwerks- und UNC-Pfade auf
  Windows.
- Softlinks werden erst nach allen Dateien angelegt; kein Eintrag darf
  unterhalb eines Links liegen. Vor dem Schreiben wird auch geprüft, ob im Ziel
  schon ein Link im Pfad steht. Auf dem PC werden Links nur protokolliert.

### Segment-Voreinstellungen

Die Nenngröße einer Diskette ist nicht als Dateigröße verfügbar. Auf eine
leere 880-KB-Diskette (1756 nutzbare Blöcke) passt rechnerisch eine Datei von
höchstens 886.272 Byte (FFS) oder 844.728 Byte (OFS).

| Voreinstellung | Segmentgröße | Grenze des Mediums |
|---|---|---|
| Amiga 880 KB | 840.000 | 844.728 (OFS) |
| PC 720 KB | 720.000 | 730.112 (FAT12) |
| PC 1,44 MB | 1.440.000 | 1.457.664 (FAT12) |

Die Werte werden in Phase 4 auf echten Dateisystemen nachgeprüft. Dazu kommen
größere Stufen und die freie Eingabe.

## 4. Kompression, Blockgröße und Speicher

### Was einstellbar ist

| Einstellung | Werte | Wo |
|---|---|---|
| Kompression | Keine / Schnell (LZ4) / Klein (Deflate) | GUI und CLI |
| Deflate-Stufe | wenige feste Stufen, nach Messung festgelegt | CLI |
| Blockgröße | 16, 32 oder 64 KB; Standard 32 KB | CLI |

**Regel für die Austauschbarkeit:** Einstellbar ist nur das Schreiben. Jede
AmiArca-Version liest alle Verfahren und alle Blockgrößen. Deshalb ist die
Blockgröße im Format auf 64 KB begrenzt: Ein Archiv vom A1200 mit 128 MB muss
sich auf einem A500 mit 1 MB zurückspielen lassen.

**Vorauswahl:** auf 68000/68010 LZ4, ab 68020 Deflate mit schneller Stufe. Sie ist
sichtbar und änderbar. Die Messung in Phase 1 bestätigt oder ändert sie.
Ist zu wenig RAM frei, meldet das Programm das und schlägt die sparsamere
Einstellung vor, statt still umzuschalten.

### Lohnen sich größere Blöcke?

Kurzmessung am 30.12.2026 auf dem Mac, 39,9 MB aus 3188 Amiga-Dateien (SDKs,
Bibliotheken, eigene Programme). Archivgröße in Prozent des Originals:

| Blockgröße | LZ4 | Deflate Stufe 1, 8 KB Fenster | Deflate Stufe 6, 16 KB Fenster |
|---|---|---|---|
| 8 KB | 42,5 | 31,8 | 28,8 |
| 16 KB | 40,0 | 30,5 | 26,7 |
| **32 KB** | **38,0** | **29,8** | **25,4** |
| 64 KB | 36,4 | 29,5 | 24,7 |
| 128 KB | 35,6 | 29,3 | 24,3 |
| 256 KB | 35,2 | 29,3 | 24,1 |

Über 32 KB hinaus bringt die Blockgröße wenig, das Verfahren dagegen viel.
32 KB ist daher der Standard, und mehr als 64 KB lohnt den Speicher nicht.
Die Testdaten enthalten viel Quelltext; eine echte Systempartition wird
schlechter komprimieren. Über die Geschwindigkeit auf dem Amiga sagt diese
Messung nichts, die wird in Phase 1 bestimmt.

### Speicherbudget (Zielwerte bei 32-KB-Blöcken, in Phase 1 zu messen)

| Posten | Backup LZ4 | Backup Deflate | Restore/Prüfen |
|---|---|---|---|
| Rohblock und komprimierter Block | ca. 65 KB | ca. 65 KB | ca. 65 KB |
| Arbeitsspeicher des Verfahrens | ca. 16 KB | 64–128 KB | bis ca. 10 KB |
| Datei-, Pfad- und Verzeichnispuffer | ca. 24 KB | ca. 24 KB | ca. 24 KB |
| Eigener Stack | ca. 16 KB | ca. 16 KB | ca. 16 KB |
| **Summe** | **ca. 120 KB** | **ca. 170–235 KB** | **ca. 115 KB** |

Bei 64-KB-Blöcken kommen je rund 65 KB dazu, außerdem der Programmcode (Ziel:
unter 100 KB) und in Phase 5 die GUI. Voraussetzungen der Werte:

- Deflate: 8 KB Fenster mit `memLevel` 6 (64 KB) oder 16 KB mit `memLevel` 7
  (128 KB). Mit dem üblichen `memLevel` 8 wären es 160 bzw. 192 KB.
- Entpacken: rohes Deflate, jeder Block in einem Aufruf in einen Puffer voller
  Größe; sonst legt zlib zusätzlich ein Fenster an.
- LZ4: Arbeitsspeicher vorab anfordern (`LZ4_compress_fast_extState()`). Die
  einfache Funktion legt 16 KB auf den Stack, zu viel für eine Amiga-Shell.
- Stack: das Programm schaltet mit `StackSwap()` (ab 2.04) auf einen eigenen um.
- CRC32: eigene kleine Fassung mit 1-KB-Tabelle.

Puffer werden einmal beim Start angefordert. Verzeichnisse werden ohne C-Rekursion durchlaufen.

## 5. Aufbau

```text
include/        amiarca.h, archive_format.h, version.h
src/core/       portabler Kern: Serialisierung, Segmente, Blöcke, CRC32,
                Katalog, Pfadprüfung, Ignore-Regeln, Backup-/Restore-Ablauf
src/amiga/      dos.library-Zugriff, CLI, GUI
src/host/       POSIX-/Windows-Dateizugriff, CLI
third_party/    zlib und LZ4 (nur benötigte Dateien, mit Lizenztexten);
                ggf. eigener LZ4-Code im selben Blockformat, siehe Phase 1
tests/          Host-Tests, Golden-Dateien, Emulator-Skripte
tools/          Build-, Emulator- und Paketskripte
```

- Der Kern spricht das Dateisystem nur über eine kleine Tabelle von Funktionen
  an. Die Tests hängen dort eine Attrappe ein, die „Datenträger voll“,
  Lesefehler, Speichermangel und Abbruch an jeder Stelle auslösen kann.
- Der Kern benutzt keine Fließkommazahlen.
- Ein `Makefile` mit `make host`, `make test`, `make amiga`, `make amiga-all`,
  `make emu`, `make dist`. Toolchain-Pfad über `VBCC` oder eine nicht
  versionierte `local.mk`.
- Versionsnummer nur in `include/version.h`, Baudatum vom Makefile, mit
  `SOURCE_DATE_EPOCH` reproduzierbar.

## 6. Verhalten, das der Auftrag offenlässt

| Fall | Vorschlag |
|---|---|
| Ziel liegt in der Quelle | Zielordner wird automatisch ausgeschlossen und das gemeldet; sonst sichert das Backup sich selbst |
| Softlinks | als Link mit Zielpfad speichern, nicht verfolgen |
| Hardlinks | Datei-Links als normale Datei sichern; Verzeichnis-Links überspringen und melden (Gefahr von Endlosschleifen) |
| Datei gesperrt oder unlesbar | melden, weitermachen, Ergebnis „mit Warnungen“ statt „erfolgreich“ |
| Rückgabewerte der CLI | 0 Erfolg, 5 Warnungen, 10 Fehler, 20 Abbruch wegen schwerem Fehler |
| Verzeichnisdatum und -schutz | beim Restore erst nach dem Inhalt setzen, sonst überschreibt ihn das Dateisystem |
| Vor dem Restore | alle Segmente auf Vorhandensein, Kopf, Reihenfolge und Endeblock prüfen und Mängel anzeigen; auf Wunsch trotzdem fortfahren (CLI: fortfahren und melden). Vollständige Prüfung wird angeboten |
| Datei existiert bereits | fragen, überspringen oder überschreiben; CLI ohne Angabe: überspringen |
| Datei beim Restore | unter temporärem Namen schreiben, CRC prüfen, vorhandene Datei beiseite umbenennen, neue umbenennen, alte löschen; bei Fehler zurück. `Rename()` überschreibt nicht. Braucht vorübergehend Platz für beide Fassungen |
| Reihenfolge der Metadaten | nach dem Schließen: Kommentar und Datum, Protection-Bits zuletzt |
| Name zu lang für das Ziel (FFS: 30 Zeichen) | vorher erkennen und nachfragen/umbenennen, nie still abschneiden |
| Namen auf dem PC | unzulässige Zeichen, reservierte Namen (`CON`, `AUX`) und nur in Groß-/Kleinschreibung verschiedene Namen eindeutig ersetzen und protokollieren |
| PC-Namen auf dem Amiga | UTF-8 nach NFC, dann ISO-8859-1; nicht Darstellbares eindeutig ersetzen und protokollieren. `amiarca create` warnt schon beim Erstellen. Datum als Ortszeit, übliche Schutzbits als Vorgabe |
| Ausschlussdatei | siehe unten |
| Programmeinstellungen | `AmiArca.prefs` neben dem Programm, sonst im Arbeitsverzeichnis; nur auf ausdrückliches Speichern |
| Amiga-Metadaten auf dem PC | auf Wunsch als Begleitdatei `amiarca-metadata.tsv`; das Programm behauptet nicht, sie seien wiederhergestellt |
| Bestehendes Backup im Ziel | neues Backup immer in einen neuen Ordner; kein Überschreiben |
| Restore der laufenden Systempartition | Warnung, Anleitung empfiehlt die Bootdiskette |

### Ausschlussdatei `amiarca.cfg`

Reine Textdatei, eine Regel je Zeile, Syntax nach `.gitignore`. Sie ersetzt die
im Auftrag genannte `.amiarcaignore`.

- **Fundort:** `amiarca.cfg` direkt im Wurzelordner der Quelle oder eine
  beliebige Datei per CLI-Parameter bzw. Auswahl in der GUI. Eine ausdrücklich
  angegebene Datei gilt **anstelle** der im Wurzelordner. Regeln aus der
  GUI-Liste kommen dazu. Welche Datei gilt, wird angezeigt.
- **Regeln:** `*`, `?`, `/` am Anfang (nur ab Wurzel), `/` am Ende (nur Ordner),
  `#` für Kommentare, Leerzeilen, `!` nimmt wieder auf. Die letzte passende
  Regel gewinnt. Aus einem ausgeschlossenen Ordner lässt sich wie bei Git nichts
  wieder aufnehmen. Dateien in Unterordnern werden nicht ausgewertet.
- **Groß-/Kleinschreibung** ist egal, wie unter AmigaDOS.
- **Zeichensatz:** ASCII; für Umlaute in Dateinamen ISO-8859-1. Zeilenenden von
  Amiga und Windows werden beide akzeptiert.
- `amiarca.cfg` im Wurzelordner wird selbst nicht gesichert, außer auf Wunsch.

```text
# Beispiel
*.bak
/T/
Cache/
!wichtig.bak
```

## 7. Phasen

Jede Phase endet mit Build, Tests, aktualisierter Dokumentation und Commit.

### Phase 1 – Spezifikation und Machbarkeit
1. Makefile und Minimal-Build; Emulator-Konfiguration 68000, OS 3.2.3, 1 MB;
   den Minimal-Build dort tatsächlich starten.
2. Kompressions-Prototyp: LZ4 und zlib mit Blöcken von 16/32/64 KB, mehreren
   Fenstern und Stufen, Testdaten aus einer echten Systempartition. Gemessen
   werden Größe, Spitzenspeicher und Zeit für Packen und Entpacken, für 7 MHz
   in zyklengenauer Emulation und möglichst auf dem echten A1200/030. Daraus
   entsteht eine Tabelle „MB pro Stunde“ je Gerät und Einstellung. Vergleichswert
   ist unkomprimiertes Schreiben samt CRC32. Was „vernünftig“ auf dem A500
   heißt, legt der Auftraggeber anhand dieser Tabelle fest.
   Die originale LZ4-Quelle greift auf dem 68000 byteweise zu und könnte unnötig
   langsam sein; deshalb wird auch ein kleiner eigener LZ4-Packer (C, ggf.
   Assembler) im selben Blockformat gemessen, dazu der Anteil der CRC32.
3. `archive-format.md` mit Byte-Tabellen und einem von Hand nachvollziehbaren
   Beispielarchiv, dazu `architecture.md` und `decisions.md`.

**Halt:** Prüfung und Freigabe des Formats durch den Auftraggeber. Vorher
entsteht kein Archivcode.

### Phase 2 – Portabler Kern
Serialisierung, Segmente, Blöcke, CRC32, Katalog, Pfadprüfung, Ignore-Regeln.
Host-Tests mit Sanitizern, Golden-Dateien, Fehlerattrappe, Fuzzing des Lesers.
Ein kleiner, unabhängiger Leser in Python prüft, ob die Spezifikation allein
ausreicht. Der Kern wird ab hier bei jedem Build auch mit vbcc für 68000
übersetzt.

Bytegenau verglichen werden Archive ohne Kompression mit fester Archiv-ID und
Zeit. LZ4 und Deflate dürfen je nach Plattform andere, gleichwertige Bytes
erzeugen: Dort prüfen feste Golden-Archive den Leser, und Schreiber werden am
entpackten Inhalt gemessen. Weitere Tests lassen einzelne Segmente weg und
prüfen, dass alle nicht betroffenen Dateien entpackt werden, mit und ohne
„Defekte behalten“.

### Phase 3 – PC-Werkzeuge
`amiarca-extract` mit `list`, `verify`, `extract` (ganz oder ausgewählt),
dazu `amiarca create`. Gebaut und getestet auf macOS. Der Code bleibt für
Windows und Linux übersetzbar, gilt dort aber als **ungetestet**, bis der
Auftraggeber ihn gebaut und `make test` ausgeführt hat; bis dahin ist das
Abnahmekriterium „alle drei Plattformen“ aus §15 offen. Sicherheitstests für Pfadausbruch und manipulierte Felder.

### Phase 4 – Amiga-CLI
Backup, Restore, Verify, Auflisten, Ausschlüsse, `--version`. Austauschtests in beide
Richtungen zwischen Amiga und PC. Messung des Spitzenspeichers bei 1 MB,
Prüfung der 68000-Binärdatei auf fremde Befehle. Austausch auch zwischen den
CPU-Varianten und über alle Verfahren und Blockgrößen.

Erster Start von einer Bootdiskette ohne Workbench. Danach wird das Format als
Version 1 eingefroren.

**Ab hier benutzbar:** erster Praxistest auf dem A1200/030 mit Kopien echter
Daten.

### Phase 5 – GUI
Ein Fenster für 640 × 200 mit 4 Farben und Topaz 8: Quelle, Ziel,
Segmentgröße, Kompression, Ausschlüsse, Backup/Restore/Prüfen, Fortschritt, Abbruch.
Tastaturbedienung und About-Dialog. Vor dem Code ein Layoutentwurf.

Abnahme: Backup, Restore und Prüfen über die GUI auf 68000 mit 1 MB,
Spitzenspeicher gemessen, Darstellung bei 640 × 200 mit 4 Farben geprüft.

### Phase 6 – Kompatibilität und Release
68040/68060-Varianten nur bei messbarem Vorteil, Bootdiskette ohne Workbench,
Hardwaretests auf A1200/030 (Pflicht) sowie A500 mit ACA500+ und A500 mit
PiStorm (sobald möglich), Handbuch samt Bootdisketten-Anleitung, `testing.md`, Kompatibilitätsmatrix mit
strikter Trennung von Emulator- und Hardwaretests, Release-Pakete.

## 8. Entscheidungen und offene Punkte

| Frage | Stand |
|---|---|
| Kickstart-Minimum | 2.04, kein 1.3 (entschieden) |
| Archiv-Erstellung auf dem PC | ja, Phase 3 (entschieden) |
| Nach Fehlern weiter entpacken | ja, Standard; „Defekte behalten“ als Option (entschieden) |
| Ausschlussdatei | `amiarca.cfg` im Wurzelordner oder per Parameter (entschieden) |
| Segmentnamen | `backup_0001.arca`; 8.3 nur als Option (entschieden) |
| Kompression | wählbar (entschieden); Verfahren LZ4 und Deflate, vorbehaltlich Messung |
| GitHub Actions | nein (entschieden) |
| Zumutbare Dauer auf dem A500/7 MHz | offen, nach der Messung in Phase 1 |
| OS-Versionen und RAM der beiden A500 | offen, bis Phase 6 |

## 9. Größte Risiken

| Risiko | Gegenmaßnahme |
|---|---|
| Deflate ist bei 7 MHz zu langsam für ganze Partitionen | LZ4 als Vorauswahl auf dem 68000, Kompression abschaltbar; Messung vor der Formatfreigabe |
| 1 MB reicht mit OS 3.2.3 nicht für alle Puffer | Budget in Phase 1 im Emulator messen, kleinere Fenster und Blöcke |
| Formatfehler fallen erst nach Veröffentlichung auf | Freigabe-Halt, unabhängiger Python-Leser, Golden-Dateien, Version 1 erst nach den Austauschtests einfrieren |
| Zwei Verfahren vergrößern Programm und Testaufwand | Codegröße in Phase 1 messen; gemeinsame Schnittstelle, Tests laufen über alle Kombinationen |
| Ein echter A500 mit 7 MHz und 1 MB fehlt | zyklengenaue Emulation, in der Kompatibilitätsmatrix als solche ausweisen |
| vbcc übersetzt etwas falsch | gleiche Kerntests auf Host und im Emulator |
| Kickstart 2.0 nicht testbar | als „ungetestet“ dokumentieren, bis ein ROM oder Gerät da ist |
