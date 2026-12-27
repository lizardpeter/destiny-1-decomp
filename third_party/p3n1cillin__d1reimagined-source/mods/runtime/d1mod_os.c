/* SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef _WIN32
#define _DEFAULT_SOURCE
#endif
#include "d1mod_os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static SRWLOCK g_locks[2] = {SRWLOCK_INIT, SRWLOCK_INIT};

void d1os_lock(int which) {
    AcquireSRWLockExclusive(&g_locks[which]);
}

void d1os_unlock(int which) {
    ReleaseSRWLockExclusive(&g_locks[which]);
}

double d1os_clock(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

double d1os_cpu(void) {
    FILETIME made, ended, kernel, user;
    if (!GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user)) return d1os_clock();
    return (double)(((unsigned long long)kernel.dwHighDateTime << 32 | kernel.dwLowDateTime) +
                    ((unsigned long long)user.dwHighDateTime << 32 | user.dwLowDateTime)) *
           1e-7;
}

static int wide(const char* s, wchar_t* out) {
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, D1OS_PATH) > 0;
}

int d1os_kind(const char* path) {
    wchar_t w[D1OS_PATH];
    WIN32_FIND_DATAW d;
    DWORD a;
    if (!wide(path, w) || (a = GetFileAttributesW(w)) == INVALID_FILE_ATTRIBUTES) return D1OS_MISSING;
    if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
        /* junctions and symlinks only: cloud-synced files are reparse points too */
        HANDLE h = FindFirstFileW(w, &d);
        if (h == INVALID_HANDLE_VALUE) return D1OS_LINK;
        FindClose(h);
        if (d.dwReserved0 == IO_REPARSE_TAG_SYMLINK || d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT) return D1OS_LINK;
    }
    return a & FILE_ATTRIBUTE_DIRECTORY ? D1OS_DIR : D1OS_FILE;
}

int d1os_stat(const char* path, long long* size, long long* stamp) {
    wchar_t w[D1OS_PATH];
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!wide(path, w) || !GetFileAttributesExW(w, GetFileExInfoStandard, &d)) return 0;
    *size = ((long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    *stamp = ((long long)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
    return 1;
}

static FILE* open_file(const char* path, const wchar_t* mode) {
    wchar_t w[D1OS_PATH];
    return wide(path, w) ? _wfopen(w, mode) : NULL;
}
#define OPEN_READ(p) open_file(p, L"rb")
#define OPEN_WRITE(p) open_file(p, L"wb")

static int swap_in(const char* tmp, const char* path) {
    wchar_t a[D1OS_PATH], b[D1OS_PATH];
    return wide(tmp, a) && wide(path, b) && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static void pause_ms(int ms) {
    Sleep((DWORD)ms);
}

static void discard(const char* path) {
    wchar_t w[D1OS_PATH];
    if (wide(path, w)) DeleteFileW(w);
}

static unsigned long process(void) {
    return GetCurrentProcessId();
}

intptr_t d1os_file_lock(const char* path) {
    char name[D1OS_PATH];
    wchar_t w[D1OS_PATH];
    if (snprintf(name, sizeof name, "%s.lock", path) >= (int)sizeof name || !wide(name, w)) return -1;
    for (int i = 0; i < 100; i++) {
        HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) return (intptr_t)h;
        Sleep(10);
    }
    return -1;
}

void d1os_file_unlock(intptr_t lock) {
    CloseHandle((HANDLE)lock);
}

void d1os_folders(const char* dir, void (*fn)(void*, const char*), void* user) {
    char pattern[D1OS_PATH], name[D1OS_PATH];
    wchar_t w[D1OS_PATH];
    WIN32_FIND_DATAW d;
    snprintf(pattern, sizeof pattern, "%s/*", dir);
    if (!wide(pattern, w)) return;
    HANDLE h = FindFirstFileW(w, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
        if (WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, name, sizeof name, NULL, NULL) > 0) fn(user, name);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

#else
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t g_locks[2] = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER};

void d1os_lock(int which) {
    pthread_mutex_lock(&g_locks[which]);
}

void d1os_unlock(int which) {
    pthread_mutex_unlock(&g_locks[which]);
}

double d1os_clock(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

double d1os_cpu(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

int d1os_kind(const char* path) {
    struct stat s;
    if (lstat(path, &s)) return D1OS_MISSING;
    if (S_ISLNK(s.st_mode)) return D1OS_LINK;
    if (S_ISDIR(s.st_mode)) return D1OS_DIR;
    return S_ISREG(s.st_mode) ? D1OS_FILE : D1OS_MISSING;
}

int d1os_stat(const char* path, long long* size, long long* stamp) {
    struct stat s;
    if (stat(path, &s)) return 0;
    *size = (long long)s.st_size;
#ifdef __APPLE__
    *stamp = (long long)s.st_mtime;
#else
    *stamp = (long long)s.st_mtim.tv_sec * 1000000000 + s.st_mtim.tv_nsec;
#endif
    /* a swapped-in file is a new one even within the clock's grain */
    *stamp = (long long)((unsigned long long)*stamp ^ (unsigned long long)s.st_ino << 20);
    return 1;
}

#define OPEN_READ(p) fopen(p, "rb")
#define OPEN_WRITE(p) fopen(p, "wb")

static int swap_in(const char* tmp, const char* path) {
    return rename(tmp, path) == 0;
}

static void pause_ms(int ms) {
    usleep((useconds_t)ms * 1000);
}

static void discard(const char* path) {
    unlink(path);
}

static unsigned long process(void) {
    return (unsigned long)getpid();
}

intptr_t d1os_file_lock(const char* path) {
    char name[D1OS_PATH];
    if (snprintf(name, sizeof name, "%s.lock", path) >= (int)sizeof name) return -1;
    int fd = open(name, O_RDWR | O_CREAT, 0600);
    if (fd < 0) return -1;
    for (int i = 0; i < 100; i++) {
        if (!flock(fd, LOCK_EX | LOCK_NB)) return fd;
        usleep(10000);
    }
    close(fd);
    return -1;
}

void d1os_file_unlock(intptr_t lock) {
    close((int)lock);
}

void d1os_folders(const char* dir, void (*fn)(void*, const char*), void* user) {
    DIR* d = opendir(dir);
    if (!d) return;
    for (struct dirent* e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        char path[D1OS_PATH];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        int kind = d1os_kind(path);
        if (kind == D1OS_DIR || kind == D1OS_LINK) fn(user, e->d_name);
    }
    closedir(d);
}
#endif

char* d1os_read(const char* path, size_t max, size_t* n) {
    size_t got = 0;
    *n = 0;
    FILE* f = OPEN_READ(path);
    if (!f) return NULL;
    char* data = (char*)malloc(max + 2);
    if (data) got = fread(data, 1, max + 1, f);
    int bad = !data || ferror(f);
    fclose(f);
    *n = got;
    if (bad || got > max) {
        free(data);
        return NULL;
    }
    data[got] = 0;
    return data;
}

int d1os_keep(const char* path, const char* suffix) {
    char to[D1OS_PATH];
    return snprintf(to, sizeof to, "%s%s", path, suffix) < (int)sizeof to && swap_in(path, to);
}

int d1os_replace(const char* path, const char* data, size_t n) {
    char tmp[D1OS_PATH];
    if (snprintf(tmp, sizeof tmp, "%s.%lu.new", path, process()) >= (int)sizeof tmp) return 0;
    FILE* f = OPEN_WRITE(tmp);
    if (!f) return 0;
    int ok = fwrite(data, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    /* a virus scanner or indexer may hold the file for a moment */
    for (int i = 0; ok; i++) {
        if (swap_in(tmp, path)) return 1;
        if (i == 9) break;
        pause_ms(20);
    }
    discard(tmp);
    return 0;
}
