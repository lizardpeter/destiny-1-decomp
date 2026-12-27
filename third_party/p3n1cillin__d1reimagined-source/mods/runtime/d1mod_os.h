/* SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 * What the runtime needs from the system: files by UTF-8 path, a clock and two locks. */
#ifndef D1MOD_OS_H
#define D1MOD_OS_H

#include <stddef.h>
#include <stdint.h>

#define D1OS_PATH 1024

enum { D1OS_MISSING, D1OS_FILE, D1OS_DIR, D1OS_LINK };

enum { D1OS_API, D1OS_QUEUE };
void d1os_lock(int which);
void d1os_unlock(int which);

double d1os_clock(void); /* seconds, monotonic */
/* seconds of processor time the calling thread has had; Windows counts it in steps of 15.6 ms */
double d1os_cpu(void);

/* what is at path, without following a link there */
int d1os_kind(const char* path);
/* size and a change stamp of a file, following links; 0 when there is none */
int d1os_stat(const char* path, long long* size, long long* stamp);
/* the whole file, zero-ended, to free(); NULL when unreadable or over max bytes (then *n > max) */
char* d1os_read(const char* path, size_t max, size_t* n);
/* holds path + ".lock" against every other process; below 0 when another kept it for a second */
intptr_t d1os_file_lock(const char* path);
void d1os_file_unlock(intptr_t lock);
/* renames path to path + suffix */
int d1os_keep(const char* path, const char* suffix);
/* writes beside the file, then swaps it in */
int d1os_replace(const char* path, const char* data, size_t n);
/* calls fn with every folder (or link to one) in dir */
void d1os_folders(const char* dir, void (*fn)(void* user, const char* name), void* user);

#endif
