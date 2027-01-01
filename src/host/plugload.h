/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 * plugload.h -- loads plugins on a PC. */
#ifndef PLUGLOAD_H
#define PLUGLOAD_H
#include "plugin.h"

/* complete path of the folder; default: "plugins" next to the program */
void plugload_dir(const char *dir);
const char *plugload_where(void);       /* "" = unknown */
void *plugload(const char *id, const struct aap_plugin **p, const char **why);
void  plugunload(void *handle);
aap_s32 plugrandom(void *buf, aap_u32 n);
#endif
