/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026-2027 Ronny Krueger
 *
 * amiarca_plugin.h -- everything a plugin for AmiArca needs. How to write one:
 * docs/plugins.md. Examples: plugins/rle1.c and plugins/xor1.c.
 *
 * A plugin turns a block of up to 64 KB into other bytes and back. What it does with
 * them is its own business. The same source makes the plugin for the Amiga (a program
 * file without startup code) and for a PC (DLL, .so, .dylib).
 */
#ifndef AMIARCA_PLUGIN_H
#define AMIARCA_PLUGIN_H

#if defined(AMIGA) || defined(_AMIGA) || defined(__amigaos__) || defined(__amigaos)
#define AAP_AMIGA 1
typedef unsigned long  aap_u32;
typedef signed long    aap_s32;         /* also right for compilers whose int has 16 bits */
#else
typedef unsigned int   aap_u32;
typedef signed int     aap_s32;
#endif
typedef unsigned char  aap_u8;

#define AAP_MAGIC 0x4141504CUL          /* "AAPL" */
#define AAP_API   1                     /* only raised if old plugins no longer work */

/* flags: what the program has to do for this plugin */
#define AAP_ALWAYS  1   /* never store a block unchanged instead. Blocks may grow by expand;
                           if pack() fails, the backup fails. Needed if the data must not be
                           readable without the plugin */
#define AAP_CATALOG 2   /* the list of files goes through the plugin, too. Without this flag,
                           everybody can list the archive */
#define AAP_SECRET  4   /* ask the user for a password and pass it to open(). Only together with
                           AAP_ALWAYS */

#define AAP_EXPANDMAX 240

/* type of a block */
#define AAP_DATA 1              /* contents of files */
#define AAP_LIST 2              /* list of files, only with AAP_CATALOG */

/* cpu: what the plugin needs on an Amiga; checked before anything in it is called */
#define AAP_CPU_68000 0
#define AAP_CPU_68020 20
#define AAP_CPU_68030 30
#define AAP_CPU_68040 40
#define AAP_CPU_68060 60

/* errors, returned by pack() and unpack() and stored by open() */
#define AAP_E_DATA    (-1)      /* damaged, or not from this plugin */
#define AAP_E_MEMORY  (-2)
#define AAP_E_SECRET  (-3)      /* wrong password: the user is asked again */
#define AAP_E_VERSION (-4)      /* data of a newer version of this plugin */

struct aap_block {
    aap_u32 number;             /* different for every block of an archive, with gaps and not always in order
                                   when single files are restored */
    aap_u32 crc;                /* CRC32 of the raw data. It is stored readable in the archive.
                                   pack() may put something else here (0, for example); unpack()
                                   then has to put the right value back */
    /* Where the block belongs. Encryption with authentication should cover number, type and
     * archive; otherwise somebody could move blocks from one archive to another */
    aap_u32 type;               /* AAP_DATA or AAP_LIST */
    aap_u32 archive;            /* random number of the archive; it is in every block, so it is
                                   also known if other parts of the archive are lost */
    aap_u32 reserved[4];        /* 0 */
};

/* What the program offers; valid until close() returns */
struct aap_host {
    aap_u32 api, size;
    void   *(*alloc)(aap_u32 bytes);            /* 0 = not enough; not cleared */
    void    (*free)(void *p, aap_u32 bytes);    /* the same number as with alloc() */
    /* 1 = random numbers good enough for cryptography; 0 = only hardly ever the same twice
     * (always on an Amiga) */
    aap_s32 (*random)(void *buf, aap_u32 bytes);
    /* the compression built into AmiArca: method 1 LZ4 (level 0-1), 2 Arca (level 0-2). n at most
     * 65536. Result: length, 0 = does not fit into cap, unpack() also AAP_E_DATA */
    aap_s32 (*pack)(aap_s32 method, aap_s32 level, const aap_u8 *src, aap_s32 n, aap_u8 *dst, aap_s32 cap);
    aap_s32 (*unpack)(aap_s32 method, const aap_u8 *src, aap_s32 n, aap_u8 *dst, aap_s32 cap);
};

struct aap_open {
    aap_u32 size;               /* of this structure */
    aap_u32 blocksize;          /* no block is longer: 16384, 32768 or 65536 */
    aap_s32 packing;            /* 1 = pack() will be called, 0 = unpack() */
    aap_s32 level;              /* number in levels[], from 0; only with packing */
    aap_u32 version;            /* version of the plugin that packed the data */
    const aap_u8 *secret;       /* with AAP_SECRET: 1 to 255 bytes, ISO-8859-1 on all systems.
                                   Only valid until open() returns: keep what you need */
    aap_s32 secretlen;
};

struct aap_plugin {
    aap_u32 magic, api, size;   /* AAP_MAGIC, AAP_API, sizeof(struct aap_plugin) */
    char    id[4];              /* A-Z and 0-9; the file is called ID.aap */
    aap_u32 flags, expand, cpu;
    aap_u32 version;            /* of the data, 0 to 65535: raise it if older ones cannot read it */
    const char *name;           /* short, ASCII, such as "Run length" */
    const char *info;           /* author, licence, anything; one line */
    const char *const *levels;  /* names, ends with 0; or 0 if there are none */
    aap_s32 deflevel;           /* number in levels[], from 0 */
    /* returns anything but 0, which is handed to the other functions; 0 = error, see *err */
    void   *(*open)(const struct aap_host *host, const struct aap_open *o, aap_s32 *err);
    /* Length of the result, 0 = does not fit into cap. Never write beyond cap */
    aap_s32 (*pack)(void *state, struct aap_block *b, const aap_u8 *src, aap_s32 n, aap_u8 *dst, aap_s32 cap);
    /* cap is exactly the length of the raw data, and the result must be this length */
    aap_s32 (*unpack)(void *state, struct aap_block *b, const aap_u8 *src, aap_s32 n, aap_u8 *dst, aap_s32 cap);
    void    (*close)(void *state);
};

/* The plugin defines this variable under this very name, and has AAP_ENTRY behind it */
#ifdef AAP_AMIGA
extern const struct aap_plugin aap_plugin;      /* found by aapstart.s */
#define AAP_ENTRY
#else
#ifdef _WIN32
#define AAP_EXPORT __declspec(dllexport)
#else
#define AAP_EXPORT __attribute__((visibility("default")))
#endif
#define AAP_ENTRY \
    AAP_EXPORT const struct aap_plugin *aap_get(void); \
    AAP_EXPORT const struct aap_plugin *aap_get(void) { return &aap_plugin; }
#endif

#endif
