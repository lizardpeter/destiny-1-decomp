// SPDX-License-Identifier: GPL-2.0-or-later
// d1native on Windows: dlopen over LoadLibrary. Linux library names ("libSDL3.so.0") are mapped to
// DLL names in win32.c, so the callers stay as they are.
#pragma once
#define RTLD_NOW 2
#define RTLD_LAZY 1
#define RTLD_GLOBAL 0x100
void* dlopen(const char* name, int flags);
void* dlsym(void* h, const char* sym);
int dlclose(void* h);
char* dlerror(void);
