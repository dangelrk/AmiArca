/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Ronny Krueger
 *
 * amiarca.h -- Schnittstelle des portablen Archivkerns. Der Kern ruft kein
 * Betriebssystem auf; Dateien, Speicher und Rueckfragen laufen ueber aa_fs
 * und aa_env (siehe docs/architecture.md).
 */
#ifndef AMIARCA_H
#define AMIARCA_H

#include "archive_format.h"

typedef unsigned char      aa_u8;
typedef unsigned short     aa_u16;
typedef unsigned int       aa_u32;      /* 32 Bit auf vbcc/m68k und allen Hosts */
typedef unsigned long long aa_u64;

#define AA_FULLPATH (AF_PATHMAX + 512)

enum {
    AA_OK = 0,
    AA_EOF = 1,             /* kein Fehler: nichts mehr da */
    AA_E_MEMORY = -1,
    AA_E_READ = -2,
    AA_E_WRITE = -3,
    AA_E_FULL = -4,         /* Ziel voll */
    AA_E_ABORT = -5,
    AA_E_NOTFOUND = -6,
    AA_E_EXISTS = -7,
    AA_E_VERSION = -8,      /* unbekannte Formatversion */
    AA_E_NOARCHIVE = -9,
    AA_E_AMBIGUOUS = -10,   /* mehrere Archive im Ordner */
    AA_E_PARAM = -11,
    AA_E_PATH = -12,        /* Pfad zu lang oder unzulaessig */
    AA_E_LIMIT = -13,       /* Grenze des Formats erreicht */
    AA_E_UNSUPPORTED = -14
};

struct aa_date { aa_u32 days, mins, ticks; };

/* zusaetzlich zu AF_KIND_*: nur vom Dateisystem gemeldet */
#define AA_KIND_DIRLINK 100     /* Hardlink auf Ordner: wird uebersprungen */
#define AA_KIND_OTHER   101     /* Geraete usw. */

struct aa_info {
    aa_u64 size;
    aa_u32 prot;
    struct aa_date date;
    aa_u16 uid, gid;
    aa_u8  kind, enc, has_owner, comment_len;
    char   comment[AF_COMMENTMAX + 1];
};

/* was set_info setzen soll */
#define AA_SET_COMMENT 1        /* samt Besitzer */
#define AA_SET_DATE    2
#define AA_SET_PROT    4

/* Alle Funktionen liefern AA_OK oder einen Fehler < 0, wenn nichts anderes
 * dabeisteht. Pfade sind fertige Pfade des Systems, gebaut mit join(). */
struct aa_fs {
    void *ctx;
    /* rel: Archivpfad mit '/', Kodierung enc; "" = base selbst */
    int  (*join)(void *ctx, char *out, long cap, const char *base, const char *rel, int enc);
    int  (*dir_open)(void *ctx, const char *path, void **h);
    int  (*dir_next)(void *ctx, void *h, char *name, struct aa_info *info); /* 1, 0 = Ende, <0 */
    void (*dir_close)(void *ctx, void *h);
    int  (*open)(void *ctx, const char *path, int create, void **h);
    long (*read)(void *ctx, void *h, void *buf, long n);         /* Bytes, 0 = Ende, <0 */
    long (*write)(void *ctx, void *h, const void *buf, long n);  /* n oder <0 */
    int  (*seek)(void *ctx, void *h, aa_u64 pos);
    int  (*close)(void *ctx, void *h);          /* meldet auch spaete Schreibfehler */
    int  (*info)(void *ctx, const char *path, struct aa_info *info); /* folgt keinen Links */
    int  (*mkdir)(void *ctx, const char *path);
    int  (*rename)(void *ctx, const char *from, const char *to);    /* ersetzt nicht */
    int  (*remove)(void *ctx, const char *path);
    int  (*set_info)(void *ctx, const char *path, const struct aa_info *info, int what);
    int  (*readlink)(void *ctx, const char *path, char *buf, long cap);  /* Laenge oder <0 */
    int  (*makelink)(void *ctx, const char *path, const char *target);
    int  (*same)(void *ctx, const char *a, const char *b);      /* 1 = dasselbe Objekt */
};

/* Meldungen, die den Ablauf nicht beenden */
enum {
    AA_N_UNREADABLE = 1,    /* Backup: Datei/Ordner nicht lesbar */
    AA_N_READERR,           /* Backup: Lesefehler, Datei unvollstaendig */
    AA_N_CHANGED,           /* Backup: Datei waehrend des Lesens geaendert */
    AA_N_BADNAME,           /* Name nicht zulaessig oder zu lang */
    AA_N_SKIPPED_LINK,      /* Verzeichnis-Hardlink uebersprungen */
    AA_N_SKIPPED_TARGET,    /* Zielordner liegt in der Quelle */
    AA_N_SKIPPED_OTHER,
    AA_N_SEGMENT_MISSING,   /* num = Segment */
    AA_N_SEGMENT_CRC,       /* num = Segment */
    AA_N_SEGMENT_DUPLICATE,
    AA_N_SEGMENT_READ,      /* Lesefehler, num = Segment */
    AA_N_FOREIGN,           /* fremdes Archiv im Ordner */
    AA_N_BLOCK,             /* defekter Block, num = Nummer oder AF_NONE */
    AA_N_METHOD,            /* Verfahren num ist hier nicht verfuegbar */
    AA_N_DAMAGED,           /* Datei defekt, nicht wiederhergestellt */
    AA_N_KEPT,              /* Datei defekt, Rest behalten */
    AA_N_LOST,              /* Datei/Ordner fehlt ganz */
    AA_N_INCOMPLETE_SRC,    /* war schon beim Backup unvollstaendig */
    AA_N_NOCATALOG,         /* Katalog fehlt: Liste der Verluste unvollstaendig */
    AA_N_NOEND,             /* kein Endeblock: Archiv unvollstaendig */
    AA_N_EXISTS,            /* vorhandene Datei uebersprungen */
    AA_N_CREATE,            /* Datei/Ordner konnte nicht angelegt werden */
    AA_N_META,              /* Metadaten nicht (alle) gesetzt oder verloren */
    AA_N_LINK_SKIPPED,      /* Softlink nicht angelegt */
    AA_N_REJECTED           /* gefaehrlicher oder ungueltiger Eintrag */
};

enum { AA_ASK_OVERWRITE = 1, AA_ASK_SEGMENT };
enum { AA_NO = 0, AA_YES = 1 };

struct aa_progress {
    const char *path;       /* aktueller Archivpfad */
    aa_u64 bytes;           /* bearbeitete Rohdaten */
    aa_u32 entries, segment;
};

struct aa_env {
    void *ctx;
    void *(*alloc)(void *ctx, long n);
    void (*free)(void *ctx, void *p, long n);
    int  (*poll)(void *ctx, const struct aa_progress *p);       /* != 0: Abbruch */
    void (*note)(void *ctx, int code, const char *path, aa_u32 num);
    /* AA_ASK_OVERWRITE: path vorhanden. AA_ASK_SEGMENT: Segment num fehlt;
     * bei AA_YES steht in buf der Ordner, in dem es jetzt liegt. */
    int  (*ask)(void *ctx, int what, const char *path, aa_u32 num, char *buf, long cap);
    void (*now)(void *ctx, struct aa_date *d);
    aa_u64 (*random)(void *ctx);
};

/* ---- Pruefsumme, Packer ------------------------------------------------ */
aa_u32 aa_crc32(aa_u32 crc, const void *p, long n);     /* Start mit crc = 0 */

/* Ein Kompressionsverfahren. Eingebaute stehen in codec.c; externe (XPK auf
 * dem Amiga) meldet das Hauptprogramm mit aa_codec_register() an. */
struct aa_codec {
    aa_u8       id;             /* Nummer im Blockkopf */
    aa_u8       external;       /* gespeicherte Daten beginnen mit eigener CRC32,
                                   die vor unpack() geprueft wird */
    const char *name;
    int         levels;
    long        slack;          /* soviel darf unpack() hinter cap beschreiben */
    long (*pack_work)(long blocksize, int level);
    long (*unpack_work)(long blocksize);
    /* gepackte Laenge, 0 = passt nicht in cap. param: Zusatzangabe des
     * Verfahrens, bei XPK das Modul ("NUKE"), sonst 0 */
    long (*pack)(const aa_u8 *src, long n, aa_u8 *dst, long cap, void *work,
                 int level, const char *param);
    /* Rohlaenge, -1 = defekt; schreibt nie ueber cap + slack hinaus */
    long (*unpack)(const aa_u8 *src, long n, aa_u8 *dst, long cap, void *work);
};
const struct aa_codec *aa_codec_find(int id);           /* 0 = nicht verfuegbar */
const struct aa_codec *aa_codec_at(int index);          /* 0 = Ende */
int  aa_codec_register(const struct aa_codec *c);       /* c muss bestehen bleiben */
void aa_codec_unregister(int id);

/* ---- Pfade und Ausschlussregeln ---------------------------------------- */
int aa_path_ok(const char *p, long len);
int aa_fold(int c, int enc);                            /* Gross-/Kleinschreibung */
int aa_path_equal(const char *a, const char *b, int enc);
/* 1, wenn p gleich sel ist oder darunter liegt */
int aa_path_under(const char *p, const char *sel, int enc);

struct aa_rule { struct aa_rule *next; aa_u8 negate, dironly, anchored; long size; char pat[1]; };
struct aa_ignore { struct aa_rule *first, *last; };
void aa_ignore_init(struct aa_ignore *ig);
int  aa_ignore_line(struct aa_ignore *ig, struct aa_env *env, const char *line, long len);
int  aa_ignore_load(struct aa_ignore *ig, struct aa_env *env, struct aa_fs *fs, const char *path);
int  aa_ignore_match(const struct aa_ignore *ig, const char *path, int isdir, int enc);
void aa_ignore_free(struct aa_ignore *ig, struct aa_env *env);

/* ---- Ablaeufe ----------------------------------------------------------- */
struct aa_backup_opt {
    const char *src, *dst;      /* Ordner; dst muss vorhanden sein */
    aa_u32 segsize, blocksize;
    int codec, level;
    const char *codec_param;
    int name83;                 /* ARCA0001.ACA statt backup_0001.arca */
    int save_config;            /* amiarca.cfg im Wurzelordner mitsichern */
    int no_verify;
    const struct aa_ignore *ignore;
};

struct aa_result {
    aa_u32 files, dirs, links;
    aa_u64 bytes;               /* Dateiinhalte */
    aa_u64 packed;              /* Laenge des Blockstroms */
    aa_u32 segments;
    aa_u32 warnings;            /* Backup: nicht (vollstaendig) gesicherte Eintraege */
    aa_u32 damaged, lost;       /* Lesen: defekte und fehlende Eintraege */
    aa_u32 failed;              /* nicht anlegbar, abgelehnt */
    aa_u32 skipped;             /* vorhanden, uebersprungen */
    aa_u32 defects;             /* defekte Bloecke und Segmente */
    aa_u8  has_end;             /* Endeblock vorhanden */
    aa_u8  verified;            /* backup.info geschrieben bzw. passend */
    aa_u64 id;
};
#define AA_CLEAN(r) (!(r)->damaged && !(r)->lost && !(r)->failed && !(r)->defects && (r)->has_end)

int aa_backup(struct aa_fs *fs, struct aa_env *env, const struct aa_backup_opt *o,
              struct aa_result *res);

enum { AA_OVER_ASK = 0, AA_OVER_SKIP, AA_OVER_REPLACE };
struct aa_extract_opt {
    const char *src;            /* Ordner mit den Segmenten */
    aa_u64 id;                  /* 0 = das einzige Archiv dort */
    const char *dst;            /* 0 = nur pruefen */
    int overwrite, keep_damaged;
    int write_info;             /* nur beim Pruefen: backup.info anlegen */
    const char *const *select;  /* Archivpfade, 0 = alles */
    int nselect;
};
int aa_extract(struct aa_fs *fs, struct aa_env *env, const struct aa_extract_opt *o,
               struct aa_result *res);

struct aa_listed {
    const char *path;
    struct aa_info info;        /* ohne Kommentar */
    aa_u32 status;
};
int aa_list(struct aa_fs *fs, struct aa_env *env, const char *src, aa_u64 id,
            void (*show)(void *ctx, const struct aa_listed *e), void *ctx, struct aa_result *res);

#endif
