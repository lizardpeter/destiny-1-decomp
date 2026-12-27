// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Project Tiger contributors
// "What I'm playing" in Discord for d1native, under the emulator's rules (its discord_rpc_handler): D1_DISCORD=1 turns it
// on, D1_DISCORD_APP_ID, D1_DISCORD_STATE and D1_DISCORD_STATUS_FILE (the JSON file the servers or the relay write) as
// there. The small picture says "native" unless a fireteam's is shown. One low-priority thread talks to Discord's local
// pipe; nothing here is ever waited for by the game, and no Discord only means another try later.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#undef near
#undef far
#else
#include <poll.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#endif
#include "d1.h"

#define DC_APP_ID "1564403399628423330"
#define DC_BRANDING "https://cdn.jsdelivr.net/gh/p3n1cillin/project-tiger-source@main/branding/"
#define DC_FILE_MAX (64 * 1024)
#define DC_LEN 128

static const char* dc_dir;  // tests: where the pipe or socket is instead of the usual places
static int dc_poll_ms = 5000, dc_retry_ms = 15000;
static atomic_int dc_stop, dc_running;

#ifdef _WIN32  // Windows' own clock and sleep, so that the test needs nothing from win32.c
static long long dc_ms(void) { return (long long)GetTickCount64(); }
static void dc_nap(int ms) { Sleep((DWORD)ms); }
#else
static long long dc_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}
static void dc_nap(int ms) {
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}
#endif

// ---- the pipe (Windows) or socket -------------------------------------------------------------------------------------
#ifdef _WIN32
typedef HANDLE dc_conn;
#define DC_NONE INVALID_HANDLE_VALUE
static dc_conn dc_open(void) {
    for (int i = 0; i < 10; i++) {
        char name[512];
        snprintf(name, sizeof name, "%sdiscord-ipc-%d", dc_dir ? dc_dir : "\\\\.\\pipe\\", i);
        // identification only: whoever serves the pipe may not act as this user
        HANDLE h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (h != INVALID_HANDLE_VALUE) return h;
    }
    return DC_NONE;
}
static void dc_close(dc_conn c) { CloseHandle(c); }
static int dc_write(dc_conn c, const void* p, int n) {
    DWORD done;
    return WriteFile(c, p, (DWORD)n, &done, NULL) && done == (DWORD)n;
}
static int dc_read(dc_conn c, void* p, int n) {
    for (char* at = p; n > 0;) {
        DWORD got;
        if (!ReadFile(c, at, (DWORD)n, &got, NULL) || !got) return 0;
        at += got, n -= (int)got;
    }
    return 1;
}
static int dc_waiting(dc_conn c) {  // 1: a frame's header is there, 0: nothing, -1: gone
    DWORD have = 0;
    if (!PeekNamedPipe(c, NULL, 0, NULL, &have, NULL)) return -1;
    return have >= 8;
}
#else
typedef int dc_conn;
#define DC_NONE (-1)
static dc_conn dc_try(const char* dir, const char* sub, int i) {
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    if ((size_t)snprintf(a.sun_path, sizeof a.sun_path, "%s/%sdiscord-ipc-%d", dir, sub, i) >= sizeof a.sun_path) return DC_NONE;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return DC_NONE;
    struct timeval limit = {2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    if (!connect(fd, (struct sockaddr*)&a, sizeof a)) return fd;
    close(fd);
    return DC_NONE;
}
static dc_conn dc_open(void) {
    static const char* subs[] = {"", "app/com.discordapp.Discord/", "app/com.discordapp.DiscordCanary/", "snap.discord/", "snap.discord-canary/"};
    const char* dirs[] = {getenv("XDG_RUNTIME_DIR"), getenv("TMPDIR"), "/tmp"};
    if (dc_dir) dirs[0] = dc_dir, dirs[1] = dirs[2] = NULL;
    for (int d = 0; d < 3; d++) {
        if (!dirs[d] || !dirs[d][0]) continue;
        for (size_t s = 0; s < sizeof subs / sizeof *subs; s++)
            for (int i = 0; i < 10; i++) {
                dc_conn c = dc_try(dirs[d], subs[s], i);
                if (c != DC_NONE) return c;
            }
    }
    return DC_NONE;
}
static void dc_close(dc_conn c) { close(c); }
static int dc_write(dc_conn c, const void* p, int n) { return send(c, p, (size_t)n, MSG_NOSIGNAL) == n; }
static int dc_read(dc_conn c, void* p, int n) {
    for (char* at = p; n > 0;) {
        ssize_t got = recv(c, at, (size_t)n, 0);
        if (got <= 0) return 0;
        at += got, n -= (int)got;
    }
    return 1;
}
static int dc_waiting(dc_conn c) {
    struct pollfd p = {c, POLLIN, 0};
    if (poll(&p, 1, 0) <= 0) return 0;
    char b;
    return recv(c, &b, 1, MSG_PEEK | MSG_DONTWAIT) == 1 ? 1 : -1;
}
#endif

// A frame: opcode and length (both 32-bit little-endian, as the CPU's), then JSON.
static int dc_send(dc_conn c, uint32_t op, const char* json, int n) {
    static char frame[8 + 4096];
    if (n > (int)sizeof frame - 8) return 0;
    uint32_t head[2] = {op, (uint32_t)n};
    memcpy(frame, head, 8);
    memcpy(frame + 8, json, (size_t)n);
    return dc_write(c, frame, 8 + n);
}
// The next frame's opcode (its pings answered), or -1: the connection is gone or talks nonsense.
static int dc_recv(dc_conn c) {
    static char body[DC_FILE_MAX];
    uint32_t head[2];
    if (!dc_read(c, head, 8) || head[1] > sizeof body || (head[1] && !dc_read(c, body, (int)head[1]))) return -1;
    if (head[0] == 3 && !dc_send(c, 4, body, (int)head[1])) return -1;
    return head[0] == 2 ? -1 : (int)head[0];  // 2: Discord closes
}

// ---- the status file --------------------------------------------------------------------------------------------------
// A JSON string at *p (on its opening quote). Its contents go to out as written (escapes and all, so they can be put into
// our own JSON as they are), cut to 127 bytes without splitting an escape or a UTF-8 character. 0: not a valid string.
static int dc_string(const char** p, char* out) {
    const unsigned char* s = (const unsigned char*)*p;
    int n = 0, full = 0;
    if (*s++ != '"') return 0;
    while (*s != '"') {
        int len = 1;
        if (*s < 0x20) return 0;
        if (*s == '\\') {
            if (s[1] == 'u') {
                for (len = 2; len < 6; len++)
                    if (!s[len] || !strchr("0123456789abcdefABCDEF", s[len])) return 0;
            } else if (s[1] && strchr("\"\\/bfnrt", s[1]))
                len = 2;
            else
                return 0;
        } else if (*s >= 0x80)
            while ((s[len] & 0xC0) == 0x80) len++;
        if (n + len >= DC_LEN) full = 1;
        if (!full && out) memcpy(out + n, s, (size_t)len), n += len;
        s += len;
    }
    if (out) out[n] = 0;
    *p = (const char*)s + 1;
    return 1;
}

typedef struct {
    char details[DC_LEN], state[DC_LEN], large_image[DC_LEN], large_text[DC_LEN], small_image[DC_LEN], small_text[DC_LEN];
    long long start;
} dc_status;

static const char* dc_space(const char* p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

// The file's one object. Unknown keys and values of other types are passed over.
static int dc_parse(const char* p, dc_status* out) {
    memset(out, 0, sizeof *out);
    struct { const char* key; char* to; } want[] = {
        {"details", out->details},         {"state", out->state},
        {"large_image", out->large_image}, {"large_text", out->large_text},
        {"small_image", out->small_image}, {"small_text", out->small_text},
    };
    p = dc_space(p);
    if (*p++ != '{') return 0;
    for (p = dc_space(p); *p != '}';) {
        char key[DC_LEN];
        if (!dc_string(&p, key)) return 0;
        p = dc_space(p);
        if (*p++ != ':') return 0;
        p = dc_space(p);
        if (*p == '"') {
            char* to = NULL;
            for (size_t i = 0; i < sizeof want / sizeof *want; i++)
                if (!strcmp(key, want[i].key)) to = want[i].to;
            if (!dc_string(&p, to)) return 0;
        } else {
            if (!strcmp(key, "start")) {
                double v = strtod(p, NULL);
                out->start = v > 0 && v <= 4102444800.0 ? (long long)v : 0;  // to the year 2100
            }
            for (int depth = 0; depth > 0 || (*p != ',' && *p != '}');) {
                if (!*p) return 0;
                if (*p == '"') {
                    if (!dc_string(&p, NULL)) return 0;
                    continue;
                }
                if (*p == '{' || *p == '[') depth++;
                if (*p == '}' || *p == ']') depth--;
                p++;
            }
        }
        p = dc_space(p);
        if (*p == ',') p = dc_space(p + 1);
        else if (*p != '}') return 0;
    }
    return 1;
}

static int dc_env(const char* name, char* out, size_t cap) {
#ifdef _WIN32  // getenv is in the ANSI code page: read it wide
    wchar_t wname[64], value[1024];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64);
    DWORD n = GetEnvironmentVariableW(wname, value, 1024);
    return n > 0 && n < 1024 && WideCharToMultiByte(CP_UTF8, 0, value, -1, out, (int)cap, NULL, NULL) > 0;
#else
    const char* v = getenv(name);
    return v && *v && (size_t)snprintf(out, cap, "%s", v) < cap;
#endif
}

// The file as it is now. 0: none, too large, or not an object (the last status is kept).
static int dc_load(const char* path, dc_status* out) {
    static char text[DC_FILE_MAX + 2];
#ifdef _WIN32
    wchar_t wpath[1024];
    FILE* f = MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024) ? _wfopen(wpath, L"rb") : NULL;
#else
    FILE* f = fopen(path, "rb");
#endif
    if (!f) return 0;
    size_t n = fread(text, 1, DC_FILE_MAX + 1, f);
    fclose(f);
    if (n > DC_FILE_MAX) return 0;
    text[n] = 0;
    dc_status s;
    if (!dc_parse(text, &s)) return 0;
    *out = s;
    return 1;
}

// ---- what is shown ----------------------------------------------------------------------------------------------------
static void dc_add(char* out, size_t cap, const char* key, const char* value) {
    size_t n = strlen(out);
    if (strlen(value) >= 2)  // Discord refuses shorter ones
        snprintf(out + n, cap - n, "%s\"%s\":\"%s\"", n && out[n - 1] != '{' ? "," : "", key, value);
}

// The activity object: the file's status over the defaults.
static void dc_activity(char* out, size_t cap, const dc_status* s, const char* state_line, int default_app, long long started) {
    int fireteam = strstr(s->small_image, "badge_fireteam") != NULL;
    snprintf(out, cap, "{");
    dc_add(out, cap, "details", *s->details ? s->details : "Project Tiger");
    dc_add(out, cap, "state", *s->state ? s->state : state_line);
    size_t n = strlen(out);
    snprintf(out + n, cap - n, ",\"timestamps\":{\"start\":%lld},\"assets\":{", s->start ? s->start : started);
    dc_add(out, cap, "large_image", *s->large_image ? s->large_image : default_app ? "logo" : DC_BRANDING "mark-512.png");
    dc_add(out, cap, "large_text", *s->large_text ? s->large_text : "Project Tiger");
    dc_add(out, cap, "small_image", fireteam ? s->small_image : DC_BRANDING "status/badge_native.png");
    dc_add(out, cap, "small_text", fireteam ? s->small_text : "Native version");
    n = strlen(out);
    snprintf(out + n, cap - n, "}}");
}

// SET_ACTIVITY; a NULL activity clears it.
static int dc_set(dc_conn c, const char* activity) {
    static unsigned nonce;
    char json[4096];
    int n = snprintf(json, sizeof json, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%d%s%s},\"nonce\":\"%u\"}", (int)getpid(),
                     activity ? ",\"activity\":" : "", activity ? activity : "", ++nonce);
    return n < (int)sizeof json && dc_send(c, 1, json, n);
}

static dc_conn dc_connect(const char* app_id) {
    dc_conn c = dc_open();
    if (c == DC_NONE) return c;
    char hello[96];
    int n = snprintf(hello, sizeof hello, "{\"v\":1,\"client_id\":\"%s\"}", app_id);
    if (dc_send(c, 0, hello, n)) {
        for (long long until = dc_ms() + 5000; dc_ms() < until && !atomic_load(&dc_stop); dc_nap(20)) {
            int w = dc_waiting(c);
            if (w > 0 && dc_recv(c) == 1) return c;  // READY
            if (w) break;
        }
    }
    dc_close(c);
    return DC_NONE;
}

static void* dc_thread(void* unused) {
    (void)unused;
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#else
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
    static char path[3072], state_line[DC_LEN], app_id[32], raw[DC_LEN], now[4096], sent[4096];
    int default_app = 1;
    snprintf(app_id, sizeof app_id, "%s", DC_APP_ID);
    char id[32];
    if (dc_env("D1_DISCORD_APP_ID", id, sizeof id)) {
        size_t n = strlen(id);
        if (n >= 17 && n <= 20 && strspn(id, "0123456789") == n)
            default_app = !strcmp(id, DC_APP_ID), snprintf(app_id, sizeof app_id, "%s", id);
        else
            d1_log("[discord] D1_DISCORD_APP_ID ignored: not 17 to 20 digits");
    }
    if (dc_env("D1_DISCORD_STATE", raw, sizeof raw)) {  // a plain line: make it safe inside our JSON
        size_t n = 0;
        for (const char* r = raw; *r; r++)
            if ((unsigned char)*r >= 0x20 && *r != '"' && *r != '\\') state_line[n++] = *r;
    }
    if (!dc_env("D1_DISCORD_STATUS_FILE", path, sizeof path)) path[0] = 0;
    d1_log("[discord] on (status file %s)", path[0] ? "set" : "none");

    static dc_status status;
    long long started = (long long)time(NULL), next_read = 0, next_try = 0;
    dc_conn c = DC_NONE;
    while (!atomic_load(&dc_stop)) {
        long long t = dc_ms();
        if (t >= next_read) {
            next_read = t + dc_poll_ms;
            if (path[0]) dc_load(path, &status);
            dc_activity(now, sizeof now, &status, state_line, default_app, started);
        }
        if (c == DC_NONE && t >= next_try) {
            next_try = t + dc_retry_ms;
            c = dc_connect(app_id);
            sent[0] = 0;
        }
        if (c != DC_NONE) {
            int ok = 1, w;
            if (strcmp(now, sent)) ok = dc_set(c, now), snprintf(sent, sizeof sent, "%s", now);
            for (int i = 0; ok && i < 8 && (w = dc_waiting(c)); i++) ok = w > 0 && dc_recv(c) >= 0;
            if (!ok) {
                dc_close(c);
                c = DC_NONE;
                next_try = dc_ms() + dc_retry_ms;
            }
        }
        dc_nap(100);
    }
    if (c != DC_NONE) {
        dc_set(c, NULL);
        dc_close(c);
    }
    atomic_store(&dc_running, 0);
    return NULL;
}

void d1_discord_start(void) {
    char on[8];
    if (!dc_env("D1_DISCORD", on, sizeof on) || strcmp(on, "1")) return;
    pthread_t t;
    atomic_store(&dc_stop, 0);
    atomic_store(&dc_running, 1);
    if (pthread_create(&t, NULL, dc_thread, NULL))
        atomic_store(&dc_running, 0);
    else
        pthread_detach(t);
}

// Take the status down. Waits half a second at most; Discord drops it anyway when the process ends.
void d1_discord_stop(void) {
    atomic_store(&dc_stop, 1);
    for (int i = 0; i < 50 && atomic_load(&dc_running); i++) dc_nap(10);
}
