// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Project Tiger contributors
// d1discord.c against a stand-in Discord (a pipe on Windows, a socket elsewhere) in its own place, so a Discord running on
// this PC is never touched: handshake, activity, update, a restart of Discord, clear at the end.
#include <assert.h>
#include <stdarg.h>
#include <sys/stat.h>
#include "../src/d1discord.c"

void d1_log(const char* fmt, ...) { (void)fmt; }

static char place[256], file[512];

#ifdef _WIN32
static HANDLE serve_open(void) {
    char name[320];
    snprintf(name, sizeof name, "%sdiscord-ipc-0", place);
    HANDLE h = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0, NULL);
    assert(h != INVALID_HANDLE_VALUE);
    return h;
}
static dc_conn serve_accept(HANDLE h) {
    assert(ConnectNamedPipe(h, NULL) || GetLastError() == ERROR_PIPE_CONNECTED);
    return h;
}
static void serve_end(HANDLE listener, dc_conn c) {
    (void)c;
    CloseHandle(listener);
}
#else
static int serve_open(void) {
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    snprintf(a.sun_path, sizeof a.sun_path, "%s/discord-ipc-0", place);
    unlink(a.sun_path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(fd >= 0 && !bind(fd, (struct sockaddr*)&a, sizeof a) && !listen(fd, 1));
    return fd;
}
static dc_conn serve_accept(int listener) {
    int c = accept(listener, NULL, NULL);
    assert(c >= 0);
    return c;
}
static void serve_end(int listener, dc_conn c) { close(c), close(listener); }
#endif

// the next frame from the client: its opcode, the JSON in got
static char got[8192];
static int next(dc_conn c) {
    uint32_t head[2];
    assert(dc_read(c, head, 8) && head[1] < sizeof got);
    assert(!head[1] || dc_read(c, got, (int)head[1]));
    got[head[1]] = 0;
    return (int)head[0];
}
static dc_conn greet(dc_conn c) {
    assert(next(c) == 0 && strstr(got, "\"client_id\":\"" DC_APP_ID "\""));
    assert(dc_send(c, 1, "{\"evt\":\"READY\"}", 15));
    return c;
}
static void write_status(const char* json) {
    FILE* f = fopen(file, "wb");
    assert(f && fputs(json, f) >= 0 && !fclose(f));
}
static void env(const char* name, const char* value) {
#ifdef _WIN32
    assert(SetEnvironmentVariableA(name, value));
#else
    setenv(name, value, 1);
#endif
}

int main(void) {
    // the reader on its own: truncation never splits a character or an escape, nonsense is refused
    dc_status s;
    char big[600] = "{\"details\":\"", *p = big + 12;
    for (int i = 0; i < 80; i++) p += sprintf(p, "\xc3\xa9");
    sprintf(p, "\",\"x\":{\"a\":[1,\"}\"]},\"start\":5}");
    assert(dc_parse(big, &s) && strlen(s.details) == 126 && s.start == 5);
    assert(!dc_parse("{\"details\":\"a\nb\"}", &s) && !dc_parse("{\"details\":\"ab", &s) && !dc_parse("[1]", &s) && !dc_parse("", &s));
    assert(dc_parse("{}", &s) && !*s.details);

#ifdef _WIN32
    snprintf(place, sizeof place, "\\\\.\\pipe\\d1test-%d-", (int)getpid());
    snprintf(file, sizeof file, "discord_test_%d.json", (int)getpid());
#else
    snprintf(place, sizeof place, "/tmp/d1dc-XXXXXX");
    assert(mkdtemp(place));
    snprintf(file, sizeof file, "%s/status.json", place);
#endif
    dc_dir = place;
    dc_poll_ms = 100;
    dc_retry_ms = 200;
    env("D1_DISCORD", "1");
    env("D1_DISCORD_STATUS_FILE", file);
    write_status("{\"details\":\"Dust Palace\",\"state\":\"Strike \\u00b7 Mars\",\"small_image\":\"https://x/badge_host.png\",\"start\":1700000000}");

    __typeof__(serve_open()) listener = serve_open();
    d1_discord_start();
    dc_conn c = greet(serve_accept(listener));
    assert(next(c) == 1 && strstr(got, "\"cmd\":\"SET_ACTIVITY\"") && strstr(got, "\"details\":\"Dust Palace\""));
    assert(strstr(got, "Strike \\u00b7 Mars") && strstr(got, "\"start\":1700000000") && strstr(got, "badge_native.png"));
    assert(dc_send(c, 3, "{}", 2) && next(c) == 4);  // a ping is answered

    write_status("{\"details\":\"Orbit\",\"small_image\":\"https://x/badge_fireteam.png\",\"small_text\":\"Fireteam of 2\"}");
    assert(next(c) == 1 && strstr(got, "\"details\":\"Orbit\"") && strstr(got, "badge_fireteam.png") && strstr(got, "Fireteam of 2"));

    serve_end(listener, c);  // Discord closes, and starts again later
    dc_nap(600);
    listener = serve_open();
    c = greet(serve_accept(listener));
    assert(next(c) == 1 && strstr(got, "\"details\":\"Orbit\""));

    d1_discord_stop();
    assert(next(c) == 1 && strstr(got, "SET_ACTIVITY") && !strstr(got, "\"activity\""));
    serve_end(listener, c);
    remove(file);
#ifndef _WIN32
    char sock[320];
    snprintf(sock, sizeof sock, "%s/discord-ipc-0", place);
    unlink(sock), rmdir(place);
#endif
    puts("discord_test: ok");
    return 0;
}
