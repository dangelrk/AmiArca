# Architektur

Entwurf, Stand Phase 1. Ergänzt [PLAN.md](PLAN.md), Abschnitt 5.

## Schichten

```text
CLI Amiga   GUI Amiga   CLI PC
      \        |        /
       Abläufe: Backup, Restore, Prüfen, Auflisten        src/core/job_*.c
       Datensätze, Katalog, Ausschlussregeln, Pfadprüfung src/core/
       Blöcke: Packen, CRC32                              src/core/
       Segmente                                           src/core/
      /                 \
 Dateisystem Amiga    Dateisystem PC                      src/amiga/, src/host/
```

Der Kern ruft kein Betriebssystem direkt auf. Alles läuft über zwei Tabellen
von Funktionen:

- **Dateisystem:** Ordner öffnen/lesen, Datei öffnen/lesen/schreiben/schließen,
  umbenennen, löschen, Ordner anlegen, Metadaten setzen, Link lesen/anlegen.
- **Umgebung:** Speicher anfordern/freigeben, Fortschritt melden, Abbruch
  abfragen, Rückfrage stellen, Datum, Zufallsquelle für die Archiv-ID.

Die Tests hängen dort Attrappen ein, die an jeder Stelle Fehler auslösen.

## Speicher

Ein Ablauf fordert zu Beginn alles an, was er braucht, und danach nichts mehr:
Rohblock, gepackter Block, Arbeitsspeicher des Verfahrens, Pfadpuffer, Stapel
für Ordner (höchstens 64 Ebenen), kleine Dateipuffer. Damit kann Speichermangel
mitten im Backup nicht auftreten. Dateien werden direkt in den Rohblock
gelesen, ohne Umkopieren.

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
Katalog an.

## Bedienung während der Arbeit

Ein Prozess. Der Kern meldet sich nach jedem Lese-, Pack- und Schreibschritt.
LZ4 braucht für einen 64-KB-Block auf 7 MHz etwa 1,2 s; so lange reagiert das
Fenster höchstens verzögert.

## Kompressionsverfahren

Ein Verfahren ist ein Eintrag in einer Tabelle; der übrige Kern kennt nur diese
Schnittstelle:

```c
struct aa_codec {
    unsigned char id;                       /* Nummer im Blockkopf */
    const char   *name;                     /* fuer CLI und GUI */
    long (*pack_work)(long blocksize);      /* Arbeitsspeicher, 0 = keiner */
    long (*unpack_work)(long blocksize);
    /* Ergebnis: gepackte Laenge, 0 = nicht kleiner geworden */
    long (*pack)(const unsigned char *src, long n,
                 unsigned char *dst, long cap, void *work, int level);
    /* Ergebnis: Rohlaenge, -1 = defekte Daten; schreibt nie ueber cap */
    long (*unpack)(const unsigned char *src, long n,
                   unsigned char *dst, long cap, void *work);
};
```

Neues Verfahren: eine Quelldatei, ein Tabelleneintrag, eine Nummer in
`archive-format.md`. Der Speicher wird vom Ablauf angefordert, nie vom
Verfahren selbst. Stufen desselben Verfahrens (LZ4 schnell/gründlich) sind
`level`, keine eigene Nummer. Keine nachladbaren Module: Das Programm bleibt
eine einzelne Datei.

## Assembler

Nur drei Funktionen: LZ4 packen, LZ4 entpacken, CRC32. Jede hat eine C-Fassung
mit identischem Ergebnis, die auf dem PC benutzt wird und in den Tests als
Vergleich dient.
