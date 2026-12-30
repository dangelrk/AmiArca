# Architektur

Stand Phase 2 (Kern fertig, Programme noch nicht). Ergänzt [PLAN.md](PLAN.md), Abschnitt 5.

## Schichten

```text
CLI Amiga   GUI Amiga   CLI PC
      \        |        /
 Abläufe      backup.c   extract.c (Prüfen, Entpacken, Auflisten)
 Datensätze   record.c   path.c (Pfadprüfung, Ausschlussregeln)
 Blöcke       reader.c   codec.c, lz4.c, crc32.c
 Segmente     segw.c     reader.c
      /                 \
 Dateisystem Amiga    Dateisystem PC       src/amiga/, src/host/
```

Der Kern ruft kein Betriebssystem direkt auf. Alles läuft über zwei Tabellen
von Funktionen:

- **Dateisystem:** Ordner öffnen/lesen, Datei öffnen/lesen/schreiben/schließen,
  umbenennen, löschen, Ordner anlegen, Metadaten setzen, Link lesen/anlegen.
- **Umgebung:** Speicher anfordern/freigeben, Fortschritt melden, Abbruch
  abfragen, Rückfrage stellen, Datum, Zufallsquelle für die Archiv-ID.

Öffentliche Schnittstelle: `include/amiarca.h`; Zahlen des Formats:
`include/archive_format.h`. Die Tests (`tests/memfs.h`) hängen dort Attrappen ein, die an jeder Stelle Fehler auslösen.

## Speicher

Ein Backup fordert zu Beginn alles an, was es braucht, und danach nichts mehr:
Rohblock, gepackter Block, Arbeitsspeicher des Verfahrens, Pfadpuffer, Stapel
für Ordner (höchstens 64 Ebenen), kleine Dateipuffer. Damit kann Speichermangel
mitten im Backup nicht auftreten. Dateien werden direkt in den Rohblock
gelesen, ohne Umkopieren.

Beim Lesen kommen je Segment rund 100 Byte dazu und ein Bit je Eintrag. Reicht
der Speicher mittendrin nicht, bricht der Ablauf mit Fehler ab. Gemessen in den Tests:
höchstens 291 KB (64-KB-Blöcke, LZ4 gründlich); schnell sind es rund 128 KB weniger.

Der Kern benutzt wenig Stack, keine Rekursion und keine Fließkommazahlen. Das
Amiga-Programm schaltet beim Start mit `StackSwap()` auf einen eigenen Stack.

## Schreiben

1. Quelle in Tiefensuche durchlaufen, Regeln anwenden, Sätze in den Rohblock
   legen. Voller Rohblock: CRC32, packen, an die Segmente geben.
2. Je Eintrag einen Katalogsatz in eine temporäre Datei im Ziel schreiben.
3. Katalog als Blöcke anhängen, Endeblock, letztes Segment schließen.
4. Alles von vorn lesen und prüfen.
5. `backup.info` unter temporärem Namen schreiben, umbenennen.

Beim Schreiben wird nie zurückgesprungen.

## Lesen

Der Leser liefert Block für Block entweder geprüfte Rohdaten oder „Schaden von
Position a bis b“. Darüber liegende Schichten entscheiden, welche Dateien das
betrifft. Prüfen, Entpacken und Auflisten benutzen denselben Weg.

Ordner-Metadaten werden gesetzt, wenn die Tiefensuche den Ordner verlässt;
dafür genügt der Ordnerstapel. Softlinks legt ein zweiter Durchgang über den
Katalog an. Liegt jedes Segment auf einer eigenen Diskette, sind Links nach dem
Wechsel nicht mehr erreichbar und werden als fehlend gemeldet; Abhilfe ist, die
Segmente vorher in einen Ordner zu kopieren.

Zwischendateien bekommen einen freien Namen (`amiarca.t00` bis `t99`) neben dem
Ziel und werden erst nach vollständiger Prüfung umbenannt. Vorhandene Dateien dieses
Namens rührt der Kern nicht an.

Geht nur der Datensatz eines Ordners verloren, wird der Ordner samt Datum und
Schutzbits aus dem Katalog hergestellt; Kommentar und Besitzer fehlen dann.

## Bedienung während der Arbeit

Ein Prozess. Der Kern meldet sich nach jedem Lese-, Pack- und Schreibschritt.
LZ4 braucht für einen 64-KB-Block auf 7 MHz etwa 1,2 s; so lange reagiert das
Fenster höchstens verzögert.

## Kompressionsverfahren

Ein Verfahren ist ein Eintrag in einer Tabelle; der übrige Kern kennt nur diese
Schnittstelle:

```c
long pack  (quelle, laenge, ziel, platz, arbeitsspeicher, stufe, param);
long unpack(quelle, laenge, ziel, platz, arbeitsspeicher);
```

dazu Nummer, Name, Zahl der Stufen und Speicherbedarf (`struct aa_codec` in
`include/amiarca.h`).

Neues Verfahren: eine Quelldatei, ein Tabelleneintrag, eine Nummer in
`archive-format.md`. Der Speicher wird vom Ablauf angefordert, nie vom
Verfahren selbst. Stufen desselben Verfahrens (LZ4 schnell/gründlich) sind
`level`, keine eigene Nummer. Das Programm
bleibt eine einzelne Datei.

**Externe Packer (XPK, PowerPacker):** Das Amiga-Programm öffnet beim Start
`xpkmaster.library`, falls vorhanden, und meldet sie mit `aa_codec_register()` als
Verfahren 3 an. PowerPacker läuft als XPK-Modul `PWPK` mit, eine eigene Anbindung ist
unnötig. Dieses Modul gehört nicht zum normalen XPK-Paket, sondern ist einzeln zu
installieren (Aminet: `util/pack/xpkPWPK10`). Fehlt XPK, ist das Programm voll
benutzbar; Blöcke mit Verfahren 3 gelten dann als nicht lesbar. Folgen, die GUI
und CLI bei der Auswahl nennen:

- Solche Archive sind auf PC und Mac **nicht** entpackbar.
- Auf der Bootdiskette müssen `xpkmaster.library` und das Modul mit drauf sein.
- Speicherbedarf und Tempo hängen vom Modul ab; auf 1 MB kann es eng werden.

LZ4 bleibt deshalb die Vorauswahl.

## Assembler

Nur drei Funktionen: LZ4 packen, LZ4 entpacken, CRC32. Jede hat eine C-Fassung
mit identischem Ergebnis, die auf dem PC benutzt wird und in den Tests als
Vergleich dient.
