/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 * plugload.h -- loads plugins on an Amiga, from PROGDIR:Plugins and LIBS:AmiArca. */
#ifndef PLUGLOAD_H
#define PLUGLOAD_H
#include "plugin.h"

void *plugload(const char *id, const struct aap_plugin **p, const char **why);
void  plugunload(void *handle);
int   plugcpu(void);
/* show() for every file with the name of a plugin, each ID once; returns how many */
int   plugfind(void *ctx, void (*show)(void *ctx, const char *id));
#endif
