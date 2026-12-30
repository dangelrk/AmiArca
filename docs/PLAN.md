# AmiArca – Entwicklungsplan

Stand: 30.12.2026. Grundlage ist der
[Entwicklungsauftrag](../AmiArca_Claude_Code_Anweisung.md); „§“ verweist auf
dessen Abschnitte. Der Plan legt Reihenfolge und Vorschläge fest. Verbindlich
wird das Archivformat erst mit der geprüften Spezifikation
`docs/archive-format.md` am Ende von Phase 1.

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
| Windows/Linux | weder Cross-Compiler noch Docker auf dem Mac |

## 2. Vorgeschlagene Grundsatzentscheidungen

Sie wandern mit Begründung nach `docs/decisions.md`. Die mit **(?)**
markierten braucht der Auftraggeber zu bestätigen (Abschnitt 8).

1. **Eigenständiges Repository ohne AmiCloudCore-Submodul.** Der Core zieht
   Netz, JSON und Fließkomma mit und zielt auf 68020. Einzelne Werkzeuge
   (`lhapack.py`, `mkicon.py`) werden bei Bedarf kopiert; Urheber und Lizenz
   sind dieselben.
2. **zlib (Deflate) als Kompression (?)**, mit verkleinertem Fenster und
   statisch eingebunden. Der Prototyp in Phase 1 entscheidet, LZ4 ist der
   Ersatz. Die zlib-Lizenz verträgt sich mit der GPL.
3. **Mindestens Kickstart 2.04 (V37) (?)**. GadTools, `ReadArgs()` und
   Kommentare/Datum per `dos.library` gibt es ab 2.0. Kickstart 1.3 bräuchte
   eigene Gadgets und einen eigenen Parser und entfällt für Version 1.
4. **GUI mit Intuition und GadTools.** Beides liegt im ROM. `asl.library` für
   den Dateidialog wird nur benutzt, wenn sie sich öffnen lässt; sonst Pfad
   eintippen. So läuft das Programm auch von einer knappen Bootdiskette.
5. **Ein Prozess, keine Zusatz-Tasks.** Der Kern ruft nach jedem Block einen
   Callback auf; dieser zeichnet den Fortschritt und prüft Abbruch-Gadget
   und Ctrl-C.
6. **Archiv-Erstellung auch auf dem PC (?)**. Die Tests brauchen den
   portablen Schreiber ohnehin; das Kommando darum ist wenig Zusatzarbeit.
7. **CRC32, kein SHA-256 in Version 1.** SHA-256 kostet auf dem 68000 viel
   Zeit und schützt ohne Signatur nicht vor Manipulation. Eine
   Algorithmus-Kennung im Format hält den Weg offen.

## 3. Formatentwurf (Diskussionsgrundlage)

### Schichten

```text
Einträge (Metadaten + Inhalt)       logischer Datenstrom
  -> Blöcke (max. 32 KB roh)        einzeln komprimiert, eigene CRC32
    -> Blockstrom                   fortlaufend, kennt keine Segmente
      -> Segmentdateien             reine Transportgrenzen
```

Alle Zahlen sind Big-Endian mit fester Breite und werden Byte für Byte
geschrieben, nie als C-Struktur. Größen sind 64 Bit breit; der Amiga lehnt
Werte ab, die er nicht verarbeiten kann.

### Segment

- **Kopf:** Kennung, Formatversion, kritische/optionale Flags, Archiv-ID,
  Segmentnummer, Kopf-CRC.
- **Nutzdaten:** Ausschnitt des Blockstroms.
- **Fuß:** Nutzdatenlänge, CRC32, Kennzeichen „letztes Segment“. Die Prüfsumme
  steht hinten, damit beim Schreiben kein Zurückspringen nötig ist.

Kopf und Fuß **zählen zur eingestellten Segmentgröße**. Die Archiv-ID ist in
jedem Segment gleich; damit fallen vertauschte, doppelte und fremde Segmente
auf.

### Block

Typ, Kompressionsverfahren, Rohlänge, gespeicherte Länge, CRC32 der
**unkomprimierten** Daten, CRC des Blockkopfs. Blöcke sind unabhängig
dekodierbar und fassen mehrere kleine Dateien zusammen. Bringt Kompression
nichts, wird der Block unkomprimiert gespeichert; damit ist sie auch
abschaltbar.

### Eintrag

- **Kopf:** Typ, relativer Pfad als Originalbytes mit Kodierungskennung
  (Amiga-Bytes oder UTF-8), Protection-Bits (32 Bit), `DateStamp`
  (Tage/Minuten/Ticks, Ortszeit), Kommentar, erwartete Größe, überspringbare
  Zusatzfelder.
- **Inhalt:** Stücke mit Längenangabe, Länge 0 beendet ihn.
- **Abschluss:** tatsächliche Größe, CRC32 der Datei, Status (vollständig,
  während des Lesens geändert, Lesefehler).

Durch die Stücke bleibt das Archiv gültig, wenn eine Datei während des
Backups wächst, schrumpft oder unlesbar wird.

### Katalog und Abschluss

- Am Ende steht ein komprimierter **Katalog** mit Pfad, Größe und Position
  jedes Eintrags. Auflisten und Einzel-Restore müssen so nicht das ganze
  Archiv entpacken. Er entsteht in einer temporären Datei im Ziel, nicht im
  RAM. Fehlt oder leidet er, geht alles auch über das Durchlesen der Blöcke.
- Ein **Endeblock** hält Anzahl der Segmente, Einträge und Bytes fest.
- `backup.info` wird erst nach erfolgreicher Verifikation unter einem
  temporären Namen geschrieben und dann umbenannt. **Sie ist das Zeichen für
  „vollständig und geprüft“.** Zum Lesen ist sie nicht nötig, denn ihr Verlust
  darf ein intaktes Backup nicht entwerten.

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

## 4. Speicherbudget (Zielwerte, in Phase 1 zu messen)

| Posten | Backup | Restore/Verify |
|---|---|---|
| Rohblock | 32 KB | 32 KB |
| Komprimierter Block | ca. 33 KB | ca. 33 KB |
| zlib-Arbeitsspeicher | 64–128 KB | ca. 10 KB |
| Datei-, Pfad- und Verzeichnispuffer | ca. 24 KB | ca. 24 KB |
| **Summe Puffer** | **ca. 155–220 KB** | **ca. 100 KB** |

Dazu kommen Programmcode (Ziel: unter 100 KB) und Stack. Der zlib-Wert folgt
aus deren dokumentierter Formel für 8 bis 16 KB Fenster. Puffer werden einmal
beim Start angefordert; bei Mangel wird die nächstkleinere Fenstergröße
versucht. Verzeichnisse werden ohne C-Rekursion durchlaufen.

## 5. Aufbau

```text
include/        amiarca.h, archive_format.h, version.h
src/core/       portabler Kern: Serialisierung, Segmente, Blöcke, CRC32,
                Katalog, Pfadprüfung, Ignore-Regeln, Backup-/Restore-Ablauf
src/amiga/      dos.library-Zugriff, CLI, GUI
src/host/       POSIX-/Windows-Dateizugriff, CLI
third_party/    zlib (unverändert, nur benötigte Dateien)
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
| Datei beim Restore | unter temporärem Namen schreiben, CRC prüfen, dann umbenennen |
| Name zu lang für das Ziel (FFS: 30 Zeichen) | vorher erkennen und nachfragen/umbenennen, nie still abschneiden |
| Namen auf dem PC | unzulässige Zeichen, reservierte Namen (`CON`, `AUX`) und nur in Groß-/Kleinschreibung verschiedene Namen eindeutig ersetzen und protokollieren |
| Amiga-Metadaten auf dem PC | auf Wunsch als Begleitdatei `amiarca-metadata.tsv`; das Programm behauptet nicht, sie seien wiederhergestellt |
| Bestehendes Backup im Ziel | neues Backup immer in einen neuen Ordner; kein Überschreiben |
| Restore der laufenden Systempartition | Warnung, Anleitung empfiehlt die Bootdiskette |

## 7. Phasen

Jede Phase endet mit Build, Tests, aktualisierter Dokumentation und Commit.

### Phase 1 – Spezifikation und Machbarkeit
1. Makefile und Minimal-Build; Emulator-Konfiguration 68000, OS 3.2.3, 1 MB;
   den Minimal-Build dort tatsächlich starten.
2. Kompressions-Prototyp: zlib gegen LZ4, Blöcke 16/32/64 KB, mehrere Fenster
   und Stufen, Testdaten aus echten Amiga-Dateien. Gemessen werden Größe,
   Spitzenspeicher und Zeit bei 7 MHz (zyklengenaue Emulation).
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

### Phase 3 – PC-Werkzeuge
`amiarca-extract` mit `list`, `verify`, `extract` (ganz oder ausgewählt),
dazu `amiarca create`. Builds für macOS, Linux und Windows, die letzten beiden
über GitHub Actions. Sicherheitstests für Pfadausbruch und manipulierte Felder.

### Phase 4 – Amiga-CLI
Backup, Restore, Verify, Auflisten, Ausschlüsse. Austauschtests in beide
Richtungen zwischen Amiga und PC. Messung des Spitzenspeichers bei 1 MB,
Prüfung der 68000-Binärdatei auf fremde Befehle.

**Ab hier benutzbar:** erster sinnvoller Praxistest mit Kopien echter Daten.

### Phase 5 – GUI
Ein Fenster für 640 × 200 mit 4 Farben und Topaz 8: Quelle, Ziel,
Segmentgröße, Ausschlüsse, Backup/Restore/Prüfen, Fortschritt, Abbruch.
Tastaturbedienung und About-Dialog. Vor dem Code ein Layoutentwurf.

### Phase 6 – Kompatibilität und Release
CPU-Varianten (nur ausliefern, wenn messbar schneller), Bootdiskette ohne
Workbench, Test auf echter Hardware, Handbuch, Kompatibilitätsmatrix mit
strikter Trennung von Emulator- und Hardwaretests, Release-Pakete.

## 8. Offene Entscheidungen

| Nr. | Frage | Empfehlung |
|---|---|---|
| 1 | Kickstart 1.3 für Version 1 weglassen, Minimum 2.04? | ja |
| 2 | Archiv-Erstellung auf dem PC gleich in Phase 3? | ja |
| 3 | zlib als mitgelieferter Fremdcode, falls der Prototyp passt? | ja |
| 4 | GitHub Actions für Windows- und Linux-Builds im privaten Repository? | ja |
| 5 | Welche echte Hardware steht für Phase 6 bereit (68000, RAM, OS)? | – |

## 9. Größte Risiken

| Risiko | Gegenmaßnahme |
|---|---|
| Deflate ist bei 7 MHz zu langsam für ganze Partitionen | Messung vor der Formatfreigabe; schnelle Stufe, unkomprimierter Modus oder LZ4 |
| 1 MB reicht mit OS 3.2.3 nicht für alle Puffer | Budget in Phase 1 im Emulator messen, kleinere Fenster und Blöcke |
| Formatfehler fallen erst nach Veröffentlichung auf | Freigabe-Halt, unabhängiger Python-Leser, Golden-Dateien, Version 1 erst nach Phase 4 einfrieren |
| vbcc übersetzt etwas falsch | gleiche Kerntests auf Host und im Emulator |
| Kickstart 2.0 nicht testbar | als „ungetestet“ dokumentieren, bis ein ROM oder Gerät da ist |
