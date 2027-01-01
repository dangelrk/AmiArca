/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2027 Ronny Krueger
 * Additional permission for plugins of any licence: LICENSE-PLUGINS
 *
 * plugload.c -- loads plugins on a PC: ID.aap is a DLL, .so or .dylib. Only from one folder,
 * always by its complete path: a file next to an archive must never be executed.
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plugload.h"
#include "hostfs.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <limits.h>
#include <strings.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

static char folder[AA_FULLPATH];

void plugload_dir(const char *dir) { if (strlen(dir) < sizeof folder) strcpy(folder, dir); }

const char *plugload_where(void)
{
    char p[AA_FULLPATH] = "";
    if (*folder) return folder;
#ifdef _WIN32
    {
        wchar_t w[AA_FULLPATH];
        DWORD n = GetModuleFileNameW(0, w, AA_FULLPATH);
        if (!n || n >= AA_FULLPATH || !WideCharToMultiByte(CP_UTF8, 0, w, -1, p, sizeof p, 0, 0)) return "";
        for (n = 0; p[n]; n++) if (p[n] == '\\') p[n] = '/';
    }
#else
    {
        char link[PATH_MAX], real[PATH_MAX];
#ifdef __APPLE__
        uint32_t n = sizeof link;
        if (_NSGetExecutablePath(link, &n)) return "";
#else
        ssize_t n = readlink("/proc/self/exe", link, sizeof link - 1);
        if (n <= 0) return "";
        link[n] = 0;
#endif
        if (!realpath(link, real) || strlen(real) >= sizeof p) return "";
        strcpy(p, real);
    }
#endif
    host_dirname(folder, p, sizeof folder - 9);
    strcat(folder, folder[strlen(folder) - 1] == '/' ? "plugins" : "/plugins");
    return folder;
}

typedef const struct aap_plugin *getter(void);

void *plugload(const char *id, const struct aap_plugin **p, const char **why)
{
    static char where[AA_FULLPATH + 120];
    char path[AA_FULLPATH + 16];
    getter *get;
    void *h;
    FILE *f;
    if (!*plugload_where()) { *why = "the folder of the program is unknown"; return 0; }
    sprintf(path, "%s/%s" PLUGIN_EXT, folder, id);
    f = host_fopen(path, "rb");
#ifndef _WIN32
    if (!f) {                           /* rle1.aap, where the case matters */
        DIR *d = opendir(folder);
        struct dirent *e;
        size_t n = strlen(folder) + 1;
        while (d && !f && (e = readdir(d)) != 0)
            if (!strcasecmp(e->d_name, path + n)) { strcpy(path + n, e->d_name); f = host_fopen(path, "rb"); break; }
        if (d) closedir(d);
    }
#endif
    if (!f) {
        sprintf(where, "not found; copy %s" PLUGIN_EXT " for this system to %s, or use --plugin-dir", id, folder);
        *why = where;
        return 0;
    }
    fclose(f);
#ifdef _WIN32
    {
        wchar_t w[AA_FULLPATH + 16];
        UINT mode = SetErrorMode(SEM_FAILCRITICALERRORS);       /* no window about a broken file */
        char *s;
        for (s = path; *s; s++) if (*s == '/') *s = '\\';
        h = MultiByteToWideChar(CP_UTF8, 0, path, -1, w, AA_FULLPATH + 16) ?
            (void *)LoadLibraryExW(w, 0, LOAD_WITH_ALTERED_SEARCH_PATH) : 0;
        SetErrorMode(mode);
        if (!h) { *why = "cannot be loaded; is it made for this system and processor?"; return 0; }
        { FARPROC a = GetProcAddress((HMODULE)h, "aap_get"); memcpy(&get, &a, sizeof get); }
    }
#else
    if (!(h = dlopen(path, RTLD_NOW | RTLD_LOCAL))) { *why = "cannot be loaded; is it made for this system and processor?"; return 0; }
    { void *a = dlsym(h, "aap_get"); memcpy(&get, &a, sizeof get); }
#endif
    if (!get) { plugunload(h); *why = "this file is not a plugin for AmiArca"; return 0; }
    *p = get();
    return h;
}

void plugunload(void *h)
{
#ifdef _WIN32
    FreeLibrary((HMODULE)h);
#else
    dlclose(h);
#endif
}

aap_s32 plugrandom(void *buf, aap_u32 n)
{
#ifdef _WIN32       /* RtlGenRandom */
    static BOOLEAN (WINAPI *gen)(void *, ULONG);
    if (!gen) { HMODULE m = LoadLibraryW(L"advapi32.dll"); FARPROC a = m ? GetProcAddress(m, "SystemFunction036") : 0; memcpy(&gen, &a, sizeof gen); }
    if (gen && gen(buf, n)) return 1;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    size_t k = f ? fread(buf, 1, n, f) : 0;
    if (f) fclose(f);
    if (k == n) return 1;
#endif
    /* better no backup than one with a key that can be guessed */
    fprintf(stderr, "no random numbers from the system\n");
    exit(20);
}
