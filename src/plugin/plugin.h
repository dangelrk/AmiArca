/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 *
 * plugin.h -- plugins as method 5 of the core. Loading files and asking for the password
 * is different on every system and comes from the main program.
 */
#ifndef AA_PLUGIN_H
#define AA_PLUGIN_H
#include <stddef.h>
#include "amiarca.h"
#include "amiarca_plugin.h"

#define PLUGIN_EXT ".aap"
/* size of struct aap_plugin in version 1 of the interface, even if it gets more members */
#define PLUGIN_SIZE1 (offsetof(struct aap_plugin, close) + sizeof(void (*)(void *)))

struct plugin_os {
    /* loads the file ID.aap, never from the drawer of an archive or the current one.
     * 0 = error: *why says what is wrong */
    void *(*load)(const char *id, const struct aap_plugin **p, const char **why);
    void  (*unload)(void *handle);
    int   (*cpu)(void);         /* as in AAP_CPU_...; 0 = function missing: do not check */
    aap_s32 (*random)(void *buf, aap_u32 n);
    /* fresh: a new password, ask twice; again: the last one was wrong.
     * Length, 0 = none, *why may say the reason. buf has room for 256 bytes */
    int   (*secret)(const char *id, int fresh, int again, char *buf, const char **why);
};

void plugin_init(struct aa_env *env, const struct plugin_os *os);
void plugin_codec(int id);              /* for aa_codec_loader(): method 5 */
void plugin_free(void);                 /* end of a job: unload, forget the password */

/* "rle1" -> "RLE1" in out (5 bytes); 0 = cannot be an ID */
int  plugin_id(char *out, const char *s);
/* load it and look at it, valid until the next call; 0: see plugin_problem() */
const struct aap_plugin *plugin_look(const char *id);
/* before aa_backup(): sets codec, level and codec_param in o. level from 1, 0 = the plugin
 * decides. 1 = ok, 0: see plugin_problem() */
int  plugin_use(struct aa_backup_opt *o, const char *id, long level);
/* show() for every file in dir with the name of a plugin; it may call plugin_look() */
int  plugin_find(struct aa_fs *fs, const char *dir, void (*show)(const char *id));
int  plugin_levels(const struct aap_plugin *p);         /* how many */
/* Blocks that could not be packed because of an error of the plugin. They are stored as they are */
int plugin_asks(void);                  /* does the plugin in use want a password? */
aa_u32 plugin_failures(void);
const char *plugin_failure(void);       /* the first of these errors */
/* First line of n bytes, from a file or typed on a PC, as a password: UTF-8 with or without a mark
 * in front becomes ISO-8859-1, anything else is taken as it is. So one file gives the same password
 * everywhere. out: 256 bytes. Length, 0 = not usable, see *why */
int  plugin_password(char *out, const char *s, long n, const char **why);
/* why the last attempt failed; one line */
const char *plugin_problem(void);

#endif
