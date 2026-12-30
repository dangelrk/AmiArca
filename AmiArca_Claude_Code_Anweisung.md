# AmiArca – Entwicklungsauftrag für Claude Code

## Projektname und Namenskonvention

**AmiArca** ist der festgelegte Projektname. „Ami“ stellt den Amiga-Bezug her; „Arca“ ist lateinisch für Truhe bzw. Kasten und enthält zugleich „Arc“ als Anklang an *Archive*. Der Name ist bewusst kurz und plattformübergreifend verwendbar.

Verwende den Namen konsistent in Dokumentation, Programmoberfläche, About-Dialog und Projektverzeichnis. Für neue Dateien und Artefakte gelten zunächst diese Namenskonventionen: Projektverzeichnis `amiarca/`, Amiga-Programm `AmiArca`, Host-Extraktor `amiarca-extract`, optionale Host-Archiv-Erstellung `amiarca`, Ignore-Datei `.amiarcaignore` und Archivsegment-Endung `.arca` (z. B. `backup_0001.arca`). Bestehende interne Bezeichner dürfen bei einer Umbenennung nicht unnötig oder ohne technischen Grund geändert werden.

## 1. Projektziel

Entwickle **AmiArca**, ein kleines, zuverlässiges, dateibasiertes Backup-Programm für AmigaOS. Der Hauptzweck ist das Sichern und Wiederherstellen einer Amiga-Systempartition oder eines beliebigen Verzeichnisses.

Das Projekt soll bewusst überschaubar bleiben. Es ist **kein allgemeines Backup-Framework** und soll keine unnötigen Funktionen ansammeln.

Das Programm besteht aus:

1. einem portablen Amiga-Programm mit klassischer Intuition-Oberfläche und CLI-Modus;
2. einem plattformübergreifenden Archiv-Extraktor für Windows, macOS und Linux;
3. optional einem Archiv-Erstellungsmodus für Windows/macOS/Linux, sofern er ohne unverhältnismäßigen Zusatzaufwand aus derselben Codebasis möglich ist.

Die Amiga-Version muss auf realer Hardware und in Emulatoren funktionieren.

## 2. Verbindliche Zielplattform

### Amiga

- Betriebssystem: AmigaOS 3.x als reguläres Ziel.
- CPU-Mindestziel: Motorola 68000, ohne FPU.
- RAM-Ziel: 1 MB muss unterstützt werden; 2 MB sind komfortabler.
- Compiler: **vbcc**.
- GUI: klassisches Intuition.
- Kein MUI, kein ReAction und keine vergleichbaren GUI-Frameworks.
- Kein Installer. Programmdatei auf ein Laufwerk kopieren und starten.
- Möglichst eine einzelne ausführbare Datei; externe Libraries nur, wenn technisch wirklich sinnvoll und klar dokumentiert.
- Das Programm soll auch von einer bootfähigen Diskette ohne gestartete Workbench nutzbar sein.
- Mindest-GUI: 640 × 200 Pixel bei 4 Farben. Alle wichtigen Bedienelemente müssen dort erreichbar und lesbar sein.

### Ältere Kickstart-Versionen

- Kickstart 3.x: reguläres Ziel.
- Kickstart 2.0: wünschenswerte Zusatzkompatibilität.
- Kickstart 1.3: Bonus, keine Pflicht.
- Wenn ältere Versionen unterstützt werden, möglichst eine gemeinsame Codebasis verwenden. Keine getrennten Produktvarianten pflegen, wenn kleine Kompatibilitätsabstraktionen ausreichen.
- Keine neueren OS-Funktionen voraussetzen, ohne sie zur Laufzeit bzw. beim Build sauber abzusichern.

### CPU-Varianten

Erzeuge, soweit mit vbcc und dem verwendeten Code sinnvoll machbar, getrennte Amiga-Builds:

- 68000-Basisversion (Pflicht)
- optional 68020/68030
- optional 68040/68060, sofern sinnvoll und korrekt unterstützt

CPU-optimierte Builds dürfen schneller sein, müssen aber **exakt dasselbe Archivformat** lesen und schreiben. CPU-Variante, Compileroptimierungen oder Byte-Reihenfolge dürfen niemals das Archivformat verändern.

Die 68000-Version ist die Referenzimplementierung. Alle Archiv-Kompatibilitätstests müssen gegen sie laufen.

## 3. Grundlegendes Funktionsmodell

### Quelle und Ziel sind frei wählbare Pfade

Quelle und Ziel dürfen nicht auf Partitionen oder Laufwerksnamen festgelegt sein.

- Quelle kann eine komplette Partition sein, z. B. `DH0:`.
- Quelle kann ebenso ein beliebiger Unterordner sein, z. B. `DH1:Work/Projekte/`.
- Backup der Systempartition bedeutet schlicht, deren Root-Verzeichnis als Quelle auszuwählen.
- Backup-Ziel ist ein beliebiger Ordner bzw. ein beliebiges AmigaDOS-Volume.
- Restore-Ziel ist ebenfalls frei wählbar.
- Keine fest codierten Annahmen über `DH0:`, `SYS:` oder andere Volume-Namen.

Es handelt sich ausschließlich um **dateibasierte Backups**. Keine sektorweisen Images, keine Raw-Partition-Backups und keine inkrementellen Backups.

### Backup-Ablauf

Bevorzugter Ablauf:

1. Benutzer wählt Quellordner und temporären Zielordner.
2. Programm scannt die Quelle und wendet Ausschlussregeln an.
3. Dateien und Verzeichnis-Metadaten werden verarbeitet.
4. Archiv wird in Segmentdateien mit konfigurierbarer Maximalgröße geschrieben.
5. Segmente werden abgeschlossen und verifiziert.
6. Erst nach erfolgreicher Verifikation wird das Backup als vollständig markiert.

Der typische Anwendungsfall ist, zunächst auf eine zweite Partition oder ein anderes zuverlässiges lokales Volume zu sichern und erst danach die fertigen Archivsegmente auf Disketten oder andere Medien zu kopieren. Das Programm soll nicht voraussetzen, dass direkt auf Disketten geschrieben wird.

Eine spätere Kopie der fertigen Segmente darf das ursprüngliche Backup nicht gefährden. Niemals das einzige gültige Backup überschreiben, bevor ein neues vollständig geschrieben und verifiziert wurde.

### Restore

- Gesamtes Archiv wiederherstellen.
- Einzelne Dateien oder Verzeichnisse wiederherstellen.
- Restore in ein frei wählbares Zielverzeichnis.
- Vorhandene Dateien nicht ungefragt überschreiben: klare Einstellung bzw. Rückfrage anbieten.
- Fehlende oder falsche Segmente erkennen und verständlich melden.
- Vor dem Restore Archivstruktur und Integrität prüfen, soweit möglich.
- Bei Fehlern keine unvollständige Datei stillschweigend als erfolgreich wiederhergestellt melden.

## 4. Segmentierung / Multi-Volume-Archiv

Ein logisches Backup besteht aus einem oder mehreren Segmenten, beispielsweise:

```text
MyBackup/
  backup.info
  backup_0001.arca
  backup_0002.arca
  backup_0003.arca
```

Die konkreten Dateinamen dürfen im Design verbessert werden, müssen aber einfach und robust sein.

Anforderungen:

- Benutzer kann die maximale Größe jedes Segments frei angeben.
- Sinnvolle Presets für typische Medien, z. B. 720 KB, 880 KB, 1,44 MB sowie größere Größen.
- Beliebige eigene Größen zulassen.
- Segmentgröße ist eine Obergrenze für die Segmentdatei; Dokumentation muss erklären, ob Verwaltungs-Header mitgezählt werden.
- Ein Archivdatensatz oder Dateiinhalt darf über Segmentgrenzen hinweg laufen.
- Segmentgrenzen sind reine Transportgrenzen. Sie dürfen keine Dateigrenzen oder Kompressionsgrenzen erzwingen.
- Das Archiv muss auch dann korrekt rekonstruierbar sein, wenn eine Datei über mehrere Segmente verteilt ist.
- Segmente eindeutig nummerieren und Reihenfolge/Anzahl im Manifest festhalten.
- Fehlende, doppelte, vertauschte oder beschädigte Segmente erkennen.
- Beim Lesen darf ein Segmentwechsel keine manuelle Datenkorrektur erfordern.
- Segmentdateien einzeln kopierbar sein.

Wichtig: Ein Segment ist kein eigenständiges, separat extrahierbares Archiv, sondern Teil eines eindeutig identifizierten logischen Archivs. Der Extraktor muss dem Benutzer fehlende Segmente nennen können.

## 5. Archivformat – zentrale Kompatibilitätsanforderung

Entwirf ein eigenes, dokumentiertes, plattformunabhängiges Archivformat. Vor der Implementierung zuerst eine kurze Spezifikation (`docs/archive-format.md`) erstellen und prüfen lassen.

### Absolute Anforderung

**Das Archivformat muss zwischen allen Amiga- und PC-Versionen in beide Richtungen 100 % kompatibel sein.**

Das bedeutet:

- Amiga 68000 erzeugtes Archiv muss auf Windows, macOS und Linux vollständig lesbar sein.
- Auf Windows/macOS/Linux erzeugtes Archiv muss auf Amiga vollständig lesbar sein, falls der optionale PC-Erstellungsmodus implementiert wird.
- Alle Amiga-CPU-Builds müssen gegenseitig kompatibel sein.
- Kein CPU-spezifisches Archivformat.
- Keine host-native Integer- oder Struktur-Darstellung direkt auf Disk schreiben.
- Keine Abhängigkeit von Compiler-Packing, Alignment oder Endianness.
- Alle Integer-Felder mit expliziter Breite und festgelegter Byte-Reihenfolge serialisieren.
- Formatversion und Flags vorsehen.
- Unbekannte kritische Features sauber ablehnen; unbekannte optionale Metadaten soweit möglich überspringen.
- Das Format dokumentieren, damit später unabhängige Implementierungen möglich sind.

### Inhalt und Metadaten

Archiv muss mindestens speichern:

- Verzeichnisstruktur, einschließlich leerer Verzeichnisse.
- Dateiinhalte.
- Dateinamen und relative Pfade.
- Dateigröße.
- Datum und Uhrzeit der letzten Änderung.
- AmigaDOS Protection Bits.
- AmigaDOS File Comments.
- Kennzeichnung von Datei/Verzeichnis.
- Relevante Metadaten, die auf dem Zielsystem unterstützt werden.

Amiga-spezifische Metadaten müssen auch auf PC-Systemen verlustfrei im Archiv erhalten bleiben, selbst wenn das Host-Dateisystem sie nicht darstellen kann.

### Pfade und Sonderzeichen

- Pfade im Archiv relativ zur gewählten Quelle speichern.
- Quell-Volume-Namen nicht als feste Pfadbestandteile voraussetzen.
- Amiga-Dateinamen und Kommentare möglichst bytegetreu erhalten.
- Für plattformübergreifende Pfade eine klar dokumentierte Kodierung festlegen.
- Originalnamen und Original-Metadaten dürfen bei der Extraktion auf einem PC nicht verloren gehen.
- Bei nicht darstellbaren oder unter dem Zielbetriebssystem unzulässigen Namen sichere, nachvollziehbare Konfliktbehandlung implementieren.
- Niemals Pfad-Traversal zulassen (`../`, absolute Pfade, Laufwerks-/UNC-Ausbruch oder vergleichbare Konstrukte).
- Restore muss gegen bösartige Archivpfade abgesichert sein.

### Komprimierung

- Kompression ist Bestandteil des Archivformats, nicht ein nachträglicher externer Schritt.
- Kleine, begrenzte Kompressionsblöcke verwenden; kein kompletter Archiv- oder Dateiinhalt im RAM.
- Daten verschiedener Dateien dürfen innerhalb eines Kompressionsblocks gemeinsam komprimiert werden, damit ähnliche Inhalte voneinander profitieren können.
- Eine Datei darf über mehrere Datenblöcke und Archivsegmente verteilt sein.
- Kompressionsblöcke müssen unabhängig und begrenzt dekodierbar sein.
- Kompressionsalgorithmus und Parameter im Archiv eindeutig kennzeichnen.
- Für Version 1 zunächst **einen** gut portierbaren Algorithmus implementieren. Bevorzugt einen schlanken Deflate/zlib-kompatiblen Ansatz, sofern Speicherverbrauch und 68000-Leistung mit 1 MB RAM vertretbar sind. Alternativ LZ4, wenn Deflate unter den Zielbedingungen unpraktikabel ist.
- Entscheidung anhand eines kleinen technischen Prototyps treffen und in `docs/decisions.md` begründen.
- Keine große externe Laufzeitabhängigkeit erzwingen. Wenn möglich, benötigte Implementierung statisch einbinden.
- Der PC-Extraktor muss denselben Algorithmus unterstützen.
- Kompression muss abschaltbar sein, falls das sinnvoll und mit geringem Aufwand möglich ist.

### Integrität / Prüfsummen

- Prüfsummen für Datenblöcke und/oder Dateien speichern.
- Zusätzlich Integrität des logischen Archivs bzw. der Segmente prüfen können.
- Algorithmus im Format fest definieren und dokumentieren.
- CRC32 ist als schneller Pflichtschutz für Blöcke/Segmente geeignet; für stärkere Integrität kann zusätzlich SHA-256 verwendet werden, sofern die Implementierung auf 68000 mit vertretbarem RAM-Aufwand möglich ist.
- Keine Prüfsumme nur über komprimierte Daten, wenn damit Fehler nach dem Dekomprimieren nicht ausreichend erkannt werden: Integrität der unkomprimierten Nutzdaten sicherstellen.
- Verifikationsmodus anbieten, der das gesamte Archiv liest und prüft, ohne Dateien wiederherzustellen.
- Prüfsummen müssen auf allen Plattformen identisch berechnet werden.

## 6. Speicherverbrauch und Performance

Der Amiga hat wenig RAM. **1 MB ist eine echte Zielvorgabe, nicht nur eine theoretische Mindestangabe.**

- Kein komplettes Archiv im Speicher halten.
- Keine komplette Datei im Speicher halten.
- Streaming für Dateilesen, Komprimieren, Prüfsummen und Schreiben.
- Kleine, begrenzte und konfigurierbare Puffer.
- Kompressionsblöcke in vernünftiger Größe wählen und dokumentieren.
- Keine unnötigen großen Tabellen oder Cache-Strukturen.
- Speicher nach Verwendung zeitnah freigeben.
- Jede Speicherallokation prüfen und Fehler sauber behandeln.
- Bei Speichermangel kontrolliert abbrechen und temporäre Dateien/Status sauber behandeln.
- Keine unnötigen Hintergrundprozesse oder Tasks.
- Vermeide dynamische Speicheranforderungen, deren Größe aus nicht vertrauenswürdigen Archivfeldern ungeprüft übernommen wird.
- Im Bootdiskettenbetrieb möglichst wenig RAM für OS und Programm verbrauchen.

Performance ist wichtig, aber Robustheit und niedriger Speicherbedarf haben Vorrang.

## 7. Ausschlussregeln

Unterstütze zwei Wege:

1. Ausschlussliste in der GUI.
2. Versteckte Konfigurationsdatei im Quellordner, z. B. `.amiarcaignore`.

Die Syntax soll sich an `.gitignore` orientieren, aber nur die tatsächlich implementierten Regeln dokumentieren.

Mindestens sinnvoll:

- Dateiname oder Muster ausschließen.
- Verzeichnis ausschließen.
- Pfad relativ zur Quelle ausschließen.
- Wildcards `*` und `?`.
- Kommentare und Leerzeilen.
- Regeln nachvollziehbar und deterministisch anwenden.

Nicht mehr Regeln versprechen, als implementiert und getestet sind. Verhalten bei verschachtelten Regeln klar dokumentieren. Die Ignore-Datei selbst standardmäßig nicht sichern, sofern der Benutzer dies nicht ausdrücklich konfiguriert.

## 8. Intuition-GUI

Die GUI muss auf **640 × 200 Pixeln bei 4 Farben** sinnvoll bedienbar sein.

- Klassisches Intuition, kein MUI/ReAction.
- Keine unnötig großen Fenster oder dekorativen Elemente.
- Bedienung mit Maus und Tastatur.
- Quelle auswählen/eingeben.
- Ziel auswählen/eingeben.
- Segmentgröße einstellen.
- Ausschlussregeln konfigurieren.
- Backup starten/abbrechen.
- Restore starten.
- Archiv verifizieren.
- Fortschrittsanzeige und Statusmeldung.
- Anzeige aktueller Datei bzw. Verzeichnis, soweit ohne übermäßigen Aufwand möglich.
- Fehler klar und verständlich anzeigen.
- Lange Pfade und Meldungen sinnvoll behandeln.
- GUI darf die Backup-Engine nicht blockieren, sodass Fortschritt und Abbruch nicht funktionieren. Bei kleinem RAM keine unnötig komplexe Task-Architektur aufbauen.
- GUI muss auch mit 4 Farben und kleiner Bildschirmhöhe lesbar bleiben.

Ein einfacher CLI-Modus ist zusätzlich vorzusehen, damit Backups automatisiert und im Emulator getestet werden können. GUI und CLI sollen denselben Backup-Kern verwenden.

## 9. Portable Amiga-Auslieferung

- Kein Installer.
- Programm muss durch Kopieren auf ein Volume lauffähig sein.
- Ziel ist eine einzelne ausführbare Datei.
- Externe Libraries nur, wenn unvermeidbar; dann klar auflisten und mitliefern bzw. deren Verfügbarkeit prüfen.
- Keine zwingende Konfigurationsinstallation in Systemverzeichnissen.
- Konfiguration optional neben dem Programm oder im Arbeitsverzeichnis speichern.
- Das Programm darf keine Systemdateien verändern.
- Für Bootdiskettenbetrieb eine kurze Anleitung erstellen, welche Dateien und Systemkomponenten erforderlich sind.
- Keine Workbench als Voraussetzung für den Betrieb.

## 10. PC-/Mac-/Linux-Werkzeuge

Baue aus derselben Archivformat-Spezifikation und möglichst derselben portablen Kernbibliothek einen kleinen Extraktor für:

- Windows
- macOS
- Linux

Der Extraktor soll:

- Segmente eines Backups einlesen.
- Vollständige Archive verifizieren.
- Gesamte Archive extrahieren.
- Einzelne Dateien/Verzeichnisse extrahieren.
- Amiga-Metadaten soweit möglich erhalten oder separat dokumentieren.
- Bei nicht unterstützten Metadaten auf Host-Systemen nicht stillschweigend behaupten, sie seien wiederhergestellt.
- Fehlende oder beschädigte Segmente verständlich melden.
- Sichere Pfadbehandlung gegen Path Traversal haben.
- Eine einfache CLI-Oberfläche bieten.

Eine PC-GUI ist nicht erforderlich.

Optional: Auch Archiv-Erstellung unter Windows/macOS/Linux ermöglichen. Das ist nachrangig. Falls implementiert, muss das Ergebnis auf Amiga lesbar sein und dieselben Format- und Integritätsregeln erfüllen.

## 11. Netzwerk

Keine eigene Netzwerkprotokoll-Implementierung als Pflicht.

Wenn ein Netzwerkvolume unter AmigaOS bereits als normales DOS-Volume verfügbar ist, soll AmiArca dort wie auf einem lokalen Zielverzeichnis schreiben und von dort lesen können.

Keine direkte Abhängigkeit von Miami, AmiTCP, Roadshow oder einer bestimmten TCP/IP-Lösung. Netzwerkzugriff ist Aufgabe des bereitgestellten AmigaDOS-Handlers.

## 12. Versionsnummer und Build-Informationen

Im Quellcode müssen zentrale Build-Informationen hinterlegt sein:

- Programmname.
- Versionsnummer.
- Build-Nummer, falls verwendet.
- Kompilierdatum.
- Optional Compiler/Build-Variante.

Die Versionsnummer darf nicht an mehreren Stellen unabhängig gepflegt werden. Eine zentrale Headerdatei oder generierte Build-Headerdatei verwenden.

Die Anwendung soll Versionsnummer und Kompilierdatum über einen About-Dialog und/oder CLI-Option (z. B. `--version`) anzeigen.

Das Kompilierdatum muss beim Build erzeugt werden. Builds sollen reproduzierbar bleiben, wenn ein festgelegter Build-Zeitstempel übergeben wird (z. B. `SOURCE_DATE_EPOCH` auf Host-Seite). Keine unnötigen lokalen Pfade oder Benutzernamen in die Binärdatei einbetten.

## 13. Entwicklungsumgebung und Buildsystem

### Primärer Entwicklungs- und Build-Host: macOS

Der primäre Entwicklungsrechner ist ein Mac.

- **vbcc ist auf macOS bereits als Amiga-Crosscompiler installiert und eingerichtet.**
- Die Amiga-Version soll direkt auf diesem Mac gebaut werden können.
- Vorhandene vbcc-Installation und vorhandene SDK-/NDK-Konfiguration zuerst untersuchen und verwenden.
- Keine unnötige Neuinstallation und keine alternative Cross-Compiler-Toolchain einrichten, solange die vorhandene Umgebung funktioniert.
- Compilerpfad, SDK-/NDK-Pfade und weitere relevante Einstellungen konfigurierbar halten; keine lokalen Pfade fest in den Quellcode einbauen.
- Zuerst einen kleinen Minimal-Build für Motorola 68000 durchführen, um die vorhandene Toolchain zu verifizieren.
- Native Host-Version zunächst auf macOS bauen und testen.
- Zusätzlich Builds für Windows und Linux ermöglichen; diese können auf den jeweiligen Plattformen oder über geeignete Cross-Build-Umgebungen erstellt werden.
- Emulator-Tests möglichst direkt aus der macOS-Entwicklungsumgebung unterstützen.

### Allgemeine Build-Anforderungen

- Amiga-C-Code mit vbcc bauen.
- Keine Compiler- oder SDK-Versionen erfinden: dokumentieren, welche konkreten Versionen tatsächlich verwendet und getestet wurden.
- Buildskripte für 68000 und optionale CPU-Varianten.
- Gemeinsame, plattformneutrale Archiv-Kernbibliothek verwenden, soweit praktikabel.
- Amiga-spezifische Dateisystem- und Intuition-Schicht getrennt halten.
- PC-Extraktor möglichst aus denselben Parser-, Kompressions- und Prüfsummenmodulen bauen.
- Warnungen ernst nehmen; keine Warnungen pauschal unterdrücken.
- Compileroptionen und Abhängigkeiten dokumentieren.

Vorgeschlagene Struktur:

```text
amiarca/
  README.md
  LICENSE
  Makefile
  docs/
    archive-format.md
    architecture.md
    decisions.md
    testing.md
    compatibility.md
  src/
    core/
      archive_reader.c
      archive_writer.c
      segment_reader.c
      segment_writer.c
      compression.c
      checksum.c
      manifest.c
      path_safety.c
      ignore.c
    amiga/
      main_amiga.c
      amiga_fs.c
      intuition_ui.c
      cli_amiga.c
    host/
      main_host.c
      host_fs.c
  include/
    amiarca.h
    archive_format.h
    version.h
  tests/
    fixtures/
    test_archive.c
    test_segments.c
    test_checksums.c
    test_paths.c
    test_cross_platform.sh
  tools/
    build_amiga.sh
    build_host.sh
```

Die Struktur darf aus guten Gründen angepasst werden. Wichtig ist die klare Trennung zwischen portablem Archivkern und plattformspezifischer Oberfläche/Dateisystemzugriff.

## 14. Tests – besonders wichtig

Es reicht nicht, dass ein Archiv auf derselben Plattform erzeugt und wieder gelesen werden kann.

Erstelle automatisierte Tests für:

### Format- und Plattform-Kompatibilität

- Amiga-68000 erzeugtes Archiv auf Host extrahieren.
- Host-erzeugtes Archiv auf Amiga extrahieren, falls Host-Erstellung implementiert ist.
- Archive zwischen 68000- und optionalen CPU-Builds austauschen.
- Golden-Testdateien für fest definierte Archivbytes.
- Identische Prüfsummen und Metadaten auf allen Plattformen.
- Alte Formatversionen bei späteren Änderungen weiterhin testen.

### Segmentierung

- Kleine Segmentgrößen erzwingen, damit viele Segmentwechsel getestet werden.
- Dateiinhalt über Segmentgrenzen verteilen.
- Metadaten/Datensätze über Segmentgrenzen behandeln.
- Fehlendes, vertauschtes, doppeltes und beschädigtes Segment.
- Letztes Segment kleiner als die konfigurierte Maximalgröße.
- Segmentgröße nahe Minimal- und Grenzwerten.

### Dateien und Metadaten

- Leere Dateien.
- Große Dateien.
- Viele kleine Dateien.
- Leere Verzeichnisse.
- Tiefe Verzeichnisstruktur.
- Sonderzeichen und lange Namen.
- Amiga Protection Bits und File Comments.
- Zeitstempel.
- Dateien, die während des Backups verändert oder gelöscht werden: Verhalten definieren und sicher behandeln.

### Fehlerfälle und Sicherheit

- Datenträger voll.
- Schreibfehler.
- Lesefehler.
- Speichermangel.
- Abbruch während Backup/Restore.
- Defekte Prüfsumme.
- Ungültige Archivheader und manipulierte Größenfelder.
- Path Traversal und absolute Archivpfade.
- Überschreiben vorhandener Dateien.
- Keine Erfolgsmeldung bei unvollständigem Backup.

### Ressourcen

- Mit 1 MB RAM auf realer Hardware oder möglichst realitätsnaher Emulation testen.
- 68000-Build ohne 68020-Instruktionen sicherstellen.
- Maximalen Speicherverbrauch messen bzw. protokollieren.
- Bootdiskettenbetrieb ohne gestartete Workbench testen, soweit die Emulator-/Hardwareumgebung dies ermöglicht.
- GUI bei 640 × 200 und 4 Farben prüfen.

## 15. Entwicklungsphasen

Nicht alles auf einmal implementieren. In kleinen, überprüfbaren Phasen arbeiten. Nach jeder Phase bauen und Tests ausführen.

### Phase 1 – Spezifikation und Machbarkeit

- Archivformat v1 spezifizieren.
- Kompressionsverfahren anhand eines kleinen 68000-/RAM-Prototyps auswählen.
- Speicherbudget festlegen.
- vbcc-Build-Minimalprojekt erstellen.
- Entscheidungen in `docs/decisions.md` festhalten.

**Abnahmekriterium:** Formatentwurf ist vollständig genug, dass Amiga und Host unabhängig implementiert werden könnten.

### Phase 2 – Portabler Archivkern

- Serialisierung/Deserialisierung.
- Segmentierung.
- Kompression/Dekompression.
- Prüfsummen.
- Manifest und Metadaten.
- Host-Tests und Golden Fixtures.

**Abnahmekriterium:** Host-Tests bestehen; Archivbytes sind exakt spezifiziert und reproduzierbar.

### Phase 3 – Host-Extraktor

- CLI-Extraktor für Windows/macOS/Linux.
- Verifikation.
- Vollständiges und selektives Entpacken.
- Sicherheits- und Fehlerfalltests.

**Abnahmekriterium:** Ein Testarchiv lässt sich auf allen drei Host-Plattformen verifizieren und extrahieren.

### Phase 4 – Amiga CLI und Dateisystemintegration

- Verzeichnis rekursiv einlesen.
- Backup schreiben.
- Restore durchführen.
- Verifizieren.
- Ausschlussregeln.
- Speicherverbrauch messen.

**Abnahmekriterium:** 68000-Build erstellt und extrahiert Archive im gemeinsamen Format.

### Phase 5 – Intuition-GUI

- Kompakte Bedienoberfläche.
- Fortschritt und Status.
- Abbruch und Fehlerbehandlung.
- 640 × 200 / 4 Farben.

**Abnahmekriterium:** Bedienung auf der Zielauflösung vollständig möglich.

### Phase 6 – Kompatibilität und Release

- CPU-Varianten.
- Kickstart-Kompatibilität prüfen.
- Bootdisketten-Test.
- Dokumentation.
- Release-Builds und Versionsinformationen.

**Abnahmekriterium:** Release-Artefakte, getestete Kompatibilitätsmatrix und nachvollziehbare Build-Anleitung.

## 16. Nicht-Ziele

Folgendes ausdrücklich nicht implementieren:

- Inkrementelle Backups.
- Deduplizierung.
- Sektor-/Blockimages.
- Backup-Zeitplanung oder Daemon.
- Cloud-Dienste.
- Benutzer-/Rechteverwaltung.
- Komplexe Job-Datenbank.
- Automatische Backup-Historie.
- Eigene Netzwerkprotokolle.
- MUI/ReAction-GUI.
- Unnötig umfangreiche Plugin-Architektur.

## 17. Arbeitsweise für Claude Code

1. Zuerst Repository und vorhandenen Code prüfen.
2. Vor größeren Änderungen einen konkreten Plan und die betroffenen Dateien nennen.
3. Zuerst `docs/archive-format.md`, `docs/architecture.md` und `docs/decisions.md` erstellen.
4. Keine nicht getesteten Amiga-APIs oder vbcc-Optionen erfinden. Unsichere Punkte recherchieren bzw. als offen kennzeichnen.
5. Keine großen Codeblöcke implementieren, bevor das Archivformat festgelegt und reviewed ist.
6. Nach jeder Phase kompilieren und Tests ausführen.
7. Bei fehlender Amiga-Hardware Emulator-Tests klar von Hardwaretests unterscheiden.
8. Fehler, Einschränkungen und nicht getestete Plattformen offen dokumentieren.
9. Keine Funktion als fertig deklarieren, wenn sie nur auf einer Plattform getestet wurde.
10. Änderungen am Archivformat nur mit Versionsstrategie und Kompatibilitätstests durchführen.

### Wichtigste Leitlinie

**Ein kleines, robustes, speichersparendes Amiga-Backup-Programm mit einem stabilen, plattformübergreifenden Archivformat.**

Zuverlässigkeit, 68000-Kompatibilität, 1-MB-RAM-Tauglichkeit und vollständige Austauschbarkeit der Archive haben Vorrang vor Funktionsumfang und maximaler Kompressionsrate.
