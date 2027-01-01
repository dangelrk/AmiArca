/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ronny Krueger
 *
 * archive_format.h -- numbers from docs/archive-format.md, version 1.
 */
#ifndef ARCHIVE_FORMAT_H
#define ARCHIVE_FORMAT_H

#define AF_VERSION        1
#define AF_NONE           0xFFFFFFFFu

/* segment */
#define AF_SEGHEAD        64
#define AF_SEGFOOT        16
#define AF_SEGMIN         1024L
#define AF_SEGMAX         0x7FFFFFFFL
#define AF_SEGMENTS_MAX   65535u
#define AF_LAST           1u

/* block */
#define AF_BLKHEAD        32
#define AF_BLK_DATA       1
#define AF_BLK_CATALOG    2
#define AF_BLK_END        3
#define AF_ENDSIZE        64
#define AF_STORE          0
#define AF_LZ4            1
#define AF_ARCA           2             /* our own, src/core/arca.c */
#define AF_XPK            3             /* Amiga only, xpkmaster.library */
#define AF_POWERPACKER    4             /* PP20 data, powerpacker.library */
#define AF_PLUGIN         5             /* plugin, include/amiarca_plugin.h */
#define AF_METHODS        32
#define AF_PLUGEXTRA      256           /* a block of method 5 may be this much longer than raw */
#define AF_FEAT_PLUGIN    1u            /* critical: blocks longer than raw, or the catalog needs the plugin */

/* records */
#define AF_RECMARK        0xAA
#define AF_RECHEAD        12
#define AF_REC_INFO       1
#define AF_REC_ENTRY      2
#define AF_REC_DATA       3
#define AF_REC_FILEEND    4
#define AF_REC_CATALOG    16
#define AF_RECMAX         4096          /* except content, with header */
#define AF_ENTRYFIX       28
#define AF_DATAFIX        8
#define AF_FILEENDLEN     12
#define AF_CATFIX         44

#define AF_KIND_FILE      1
#define AF_KIND_DIR       2
#define AF_KIND_LINK      3
#define AF_ENC_AMIGA      0
#define AF_ENC_UTF8       1

#define AF_ST_OK          0
#define AF_ST_CHANGED     1
#define AF_ST_READERR     2
#define AF_ST_UNREADABLE  3

/* extra fields */
#define AF_TLV_LINK       0x0001
#define AF_TLV_COMMENT    0x8001
#define AF_TLV_OWNER      0x8002
#define AF_TLV_MODE       0x8003
#define AF_TLV_PROGRAM    0x8010
#define AF_TLV_SOURCE     0x8011
#define AF_TLV_DATE       0x8012
#define AF_TLV_FILESYSTEM 0x8013        /* DosType of the source */

/* limits */
#define AF_PATHMAX        2048
#define AF_NAMEMAX        255
#define AF_DEPTHMAX       128
#define AF_LINKMAX        1024
#define AF_COMMENTMAX     255

#endif
