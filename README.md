# AmiArca

*AmiArca is a small, file-based backup program for AmigaOS (68000, 1 MB RAM)
with a documented, platform-independent archive format and an extractor for
Windows, macOS and Linux. The documentation is in German.*

> **Status:** Phase 2 (portabler Archivkern mit Tests). Es gibt noch kein
> benutzbares Programm. `make help` zeigt die Build- und Testziele.

AmiArca sichert eine Amiga-Partition oder ein beliebiges Verzeichnis in ein
komprimiertes Archiv aus Segmentdateien (`.arca`) und stellt es wieder her,
mit Protection-Bits, Dateikommentaren und Datumsangaben. Die Archive lassen
sich auch auf dem PC prüfen und auspacken.

| Dokument | Inhalt |
|---|---|
| [AmiArca_Claude_Code_Anweisung.md](AmiArca_Claude_Code_Anweisung.md) | Entwicklungsauftrag (Anforderungen) |
| [docs/PLAN.md](docs/PLAN.md) | Entwicklungsplan: Architektur, Formatentwurf, Phasen, offene Punkte |
| [docs/archive-format.md](docs/archive-format.md) | Archivformat, Version 1 |
| [docs/architecture.md](docs/architecture.md) | Aufbau des Programms |
| [docs/decisions.md](docs/decisions.md) | Entscheidungen und Messwerte |

## Lizenz

Copyright (C) 2026 Ronny Krueger, lizenziert unter der GNU General Public
License, Version 3 oder (nach Wahl) jeder späteren Version
(`GPL-3.0-or-later`), siehe [LICENSE](LICENSE). Das Programm wird ohne jede
Gewährleistung bereitgestellt.
