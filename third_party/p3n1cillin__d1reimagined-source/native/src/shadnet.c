// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: a shadNet client, PSN's stand-in on Project Tiger's servers.
//
// Signs the Guardian in to the shadNet server (127.0.0.1:31313, reached through the relay on our
// servers or run by d1-linux.sh on This PC), fetches the web API token that names the player to
// the session web API (Authorization: Bearer <token>), and keeps the connection open for the
// server's notifications: the web API push events (a fireteam invitation, a friend's presence)
// and the friend list. Our own code; the wire format is shadNet's protocol:
//
//   header, 15 bytes, little-endian: u8 type (0 request, 1 reply, 2 notification, 3 server info),
//     u16 command, u32 total length including the header, u64 packet id (echoed on the reply)
//   request:      u32 length + protobuf message
//   reply:        u8 error, u32 length + protobuf message
//   notification: u32 length + protobuf message, except the web API push event (fields follow)
//   the server speaks first: a server-info packet carrying u32 protocol version 1
//
// D1_SHADNET=0 turns it off; D1_SHADNET_SERVER=host:port moves it.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <stdarg.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "d1.h"
#include "d1mods.h"

enum { PT_REQUEST = 0, PT_REPLY = 1, PT_NOTIFY = 2, PT_SERVERINFO = 3 };
enum { CMD_LOGIN = 0, CMD_TERMINATE = 1, CMD_GET_TOKEN = 39, CMD_MOD = 500 };
// ModMessage (mods' chat): the request and its notification; an older server answers Unsupported
enum { N_MOD = 50, E_UNSUPPORTED = 33 };
enum { N_FRIEND_QUERY = 5, N_FRIEND_NEW = 6, N_FRIEND_LOST = 7, N_FRIEND_STATUS = 8,
       N_PUSH = 17, N_SERVICE_UNAVAILABLE = 18, N_CLIENT_REJECTED = 19 };
#define HDR 15
#define MAX_PACKET 0x800000u

static const char* const k_errors[] = {
    "no error", "malformed", "invalid", "invalid input", "too soon", "login error", "already signed in",
    "unknown name", "wrong password", "invalid token",
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_token[256], g_npid[17], g_state[160] = "not started";
static u64 g_user_id;
static int g_signed_in, g_fd = -1;
static u64 g_next_id = 1;
static pthread_mutex_t g_send = PTHREAD_MUTEX_INITIALIZER; // one packet at a time; taken before g_lock

// ---- protobuf, the little we need ------------------------------------------------------------------------------
typedef struct { u8* p; size_t n, cap; } Buf;
static void put(Buf* b, const void* p, size_t n) {
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2 + 64;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, p, n);
    b->n += n;
}
static void put_varint(Buf* b, u64 v) {
    u8 t[10];
    int n = 0;
    do { t[n++] = (u8)((v & 0x7F) | (v > 0x7F ? 0x80 : 0)); v >>= 7; } while (v);
    put(b, t, n);
}
static void pb_str(Buf* b, int field, const char* s) {
    size_t n = strlen(s);
    if (!n) return; // proto3: empty strings are not sent
    put_varint(b, (u64)field << 3 | 2);
    put_varint(b, n);
    put(b, s, n);
}
__attribute__((unused)) static void pb_bool(Buf* b, int field, int v) {
    if (!v) return;
    put_varint(b, (u64)field << 3);
    put_varint(b, 1);
}

typedef struct { const u8* p; const u8* end; } Rd;
// next field: 1 and its number, wire type, varint value or bytes; 0 at the end or on a bad message
static int pb_next(Rd* r, int* field, int* wt, u64* v, const u8** s, size_t* len) {
    if (r->p >= r->end) return 0;
    u64 key = 0, x;
    int sh = 0;
    do {
        if (r->p >= r->end || sh > 63) return 0;
        x = *r->p++;
        key |= (x & 0x7F) << sh;
        sh += 7;
    } while (x & 0x80);
    *field = (int)(key >> 3);
    *wt = (int)(key & 7);
    *v = 0; *s = NULL; *len = 0;
    switch (*wt) {
    case 0:
        sh = 0;
        do {
            if (r->p >= r->end || sh > 63) return 0;
            x = *r->p++;
            *v |= (x & 0x7F) << sh;
            sh += 7;
        } while (x & 0x80);
        return 1;
    case 1: if (r->end - r->p < 8) return 0; memcpy(v, r->p, 8); r->p += 8; return 1;
    case 5: if (r->end - r->p < 4) return 0; memcpy(v, r->p, 4); r->p += 4; return 1;
    case 2: {
        u64 n = 0;
        sh = 0;
        do {
            if (r->p >= r->end || sh > 63) return 0;
            x = *r->p++;
            n |= (x & 0x7F) << sh;
            sh += 7;
        } while (x & 0x80);
        if (n > (u64)(r->end - r->p)) return 0;
        *s = r->p;
        *len = n;
        r->p += n;
        return 1;
    }
    default: return 0;
    }
}
static void copy_str(char* out, size_t cap, const u8* s, size_t n) {
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

// ---- the connection --------------------------------------------------------------------------------------------
static void set_state(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void set_state(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&g_lock);
    vsnprintf(g_state, sizeof g_state, fmt, ap);
    pthread_mutex_unlock(&g_lock);
    va_end(ap);
}

static int send_all(int fd, const void* p, size_t n) {
    const u8* c = p;
    while (n) {
        ssize_t w = send(fd, c, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return 0;
        c += w;
        n -= (size_t)w;
    }
    return 1;
}
static int recv_all(int fd, void* p, size_t n) {
    u8* c = p;
    while (n) {
        ssize_t r = recv(fd, c, n, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return 0;
        c += r;
        n -= (size_t)r;
    }
    return 1;
}

static int write_packet(int fd, u16 cmd, const Buf* proto, int with_length) {
    Buf b = {0};
    u8 h[HDR] = {PT_REQUEST};
    u32 total = HDR + (with_length ? 4 : 0) + (proto ? (u32)proto->n : 0);
    pthread_mutex_lock(&g_lock);
    u64 id = g_next_id++;
    pthread_mutex_unlock(&g_lock);
    memcpy(h + 1, &cmd, 2);
    memcpy(h + 3, &total, 4);
    memcpy(h + 7, &id, 8);
    put(&b, h, HDR);
    if (with_length) {
        u32 n = proto ? (u32)proto->n : 0;
        put(&b, &n, 4);
    }
    if (proto && proto->n) put(&b, proto->p, proto->n);
    int ok = send_all(fd, b.p, b.n);
    free(b.p);
    return ok;
}

static int send_request(int fd, u16 cmd, const Buf* proto, int with_length) {
    pthread_mutex_lock(&g_send);
    int ok = write_packet(fd, cmd, proto, with_length);
    pthread_mutex_unlock(&g_send);
    return ok;
}

int d1_shadnet_mod_send(const char* json, size_t n) {
    Buf b = {(u8*)json, n, n};
    pthread_mutex_lock(&g_send);
    pthread_mutex_lock(&g_lock);
    int fd = g_signed_in ? g_fd : -1;
    pthread_mutex_unlock(&g_lock);
    int ok = fd >= 0 && n <= 4096 && write_packet(fd, CMD_MOD, &b, 1);
    pthread_mutex_unlock(&g_send);
    return ok;
}

// "host:port" -> a connected socket, or -1
static int dial(const char* spec) {
    char host[64] = "127.0.0.1";
    int port = 31313;
    if (spec && *spec) {
        const char* c = strrchr(spec, ':');
        if (c) {
            snprintf(host, sizeof host, "%.*s", (int)(c - spec), spec);
            port = atoi(c + 1);
        } else {
            snprintf(host, sizeof host, "%s", spec);
        }
    }
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((u16)port)};
    if (!strcmp(host, "localhost")) strcpy(host, "127.0.0.1");
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return -1;
    a.sin_port = htons(d1_net_moved_port(a.sin_addr.s_addr, (u16)port)); // where the relay moved it, if it did
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct timeval tv = {5, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr*)&a, sizeof a)) {
        close(fd);
        return -1;
    }
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
    return fd;
}

// a u32-length-prefixed field at *off (advanced past it); NULL past the end
static const u8* field_at(const u8* p, size_t n, size_t* off, u32* len) {
    if (*off + 4 > n) return NULL;
    u32 l;
    memcpy(&l, p + *off, 4);
    if (l > n - *off - 4) return NULL;
    const u8* s = p + *off + 4;
    *off += 4 + l;
    *len = l;
    return s;
}

static void on_push(const u8* p, size_t n) {
    D1Push ev;
    memset(&ev, 0, sizeof ev);
    size_t off = 0;
    u32 l;
    const u8* s;
    if ((s = field_at(p, n, &off, &l))) copy_str(ev.service, sizeof ev.service, s, l);
    if (off + 4 <= n) { memcpy(&ev.label, p + off, 4); off += 4; }
    if ((s = field_at(p, n, &off, &l))) copy_str(ev.type, sizeof ev.type, s, l);
    if ((s = field_at(p, n, &off, &l))) { ev.data = (const char*)s; ev.data_len = l; }
    if ((s = field_at(p, n, &off, &l))) copy_str(ev.from, sizeof ev.from, s, l);
    if ((s = field_at(p, n, &off, &l))) copy_str(ev.to, sizeof ev.to, s, l);
    if (off + 4 <= n) {
        u32 count;
        memcpy(&count, p + off, 4);
        off += 4;
        int complete = count <= D1_PUSH_MAX_EXTD;
        for (u32 i = 0; i < count && i < D1_PUSH_MAX_EXTD; i++) {
            const u8* k = field_at(p, n, &off, &l);
            if (!k) { complete = 0; break; }
            copy_str(ev.extd[i].key, sizeof ev.extd[i].key, k, l);
            const u8* v = field_at(p, n, &off, &l);
            if (!v) { complete = 0; break; }
            copy_str(ev.extd[i].value, sizeof ev.extd[i].value, v, l);
            ev.nextd++;
        }
        if (complete && off + 16 <= n) {
            memcpy(&ev.from_account, p + off, 8);
            memcpy(&ev.to_account, p + off + 8, 8);
        }
    }
    d1_log("[shadnet] push: %s%s%s from %s (%u bytes, %d extra)", ev.service[0] ? ev.service : "",
           ev.service[0] ? " / " : "", ev.type, ev.from[0] ? ev.from : "the server", ev.data_len, ev.nextd);
    d1_webapi_push(&ev);
}

static void on_notification(u16 kind, const u8* p, size_t n) {
    if (kind == N_PUSH) { on_push(p, n); return; }
    if (n < 4) return;
    u32 l;
    memcpy(&l, p, 4);
    if (l > n - 4) return;
    if (kind == N_MOD) { d1_mods_net(p + 4, l); return; }
    Rd r = {p + 4, p + 4 + l};
    int f, wt;
    u64 v;
    const u8* s;
    size_t sl;
    char name[17] = "", msg[160] = "";
    u64 nums[4] = {0};
    while (pb_next(&r, &f, &wt, &v, &s, &sl)) {
        if (wt == 2 && f == 1) copy_str(name, sizeof name, s, sl);
        if (wt == 2 && f == 2) copy_str(msg, sizeof msg, s, sl);
        if (wt == 0 && f >= 1 && f <= 4) nums[f - 1] = v;
    }
    switch (kind) {
    case N_FRIEND_NEW: d1_log("[shadnet] new friend %s (%s)", name, nums[1] ? "online" : "offline"); break;
    case N_FRIEND_LOST: d1_log("[shadnet] friend %s removed", name); break;
    case N_FRIEND_STATUS: d1_log("[shadnet] %s is %s", name, nums[1] ? "online" : "offline"); break;
    case N_FRIEND_QUERY: d1_log("[shadnet] friend request from %s", name); break;
    case N_SERVICE_UNAVAILABLE:
        d1_log("[shadnet] the server refused service %lu (reason %lu)", (unsigned long)nums[0], (unsigned long)nums[1]);
        break;
    case N_CLIENT_REJECTED:
        d1_log("[shadnet] the server is signing us out: %s", msg[0] ? msg : "client not accepted");
        set_state("signed out by the server: %s", msg[0] ? msg : "client not accepted");
        break;
    default: d1_log("[shadnet] notification %u (%zu bytes)", kind, n); break;
    }
}

// one connection's life; 1 when the server refused the sign-in (wait longer before the next try)
static int session(int fd) {
    u8 h[HDR];
    // the server speaks first: its protocol version
    struct timeval tv = {10, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (!recv_all(fd, h, HDR) || h[0] != PT_SERVERINFO) {
        set_state("no greeting from the server");
        return 0;
    }
    u32 total;
    memcpy(&total, h + 3, 4);
    u32 ver = 0;
    if (total < HDR + 4 || total > 64 || !recv_all(fd, &ver, 4)) return 0;
    if (total > HDR + 4) { u8 skip[64]; if (!recv_all(fd, skip, total - HDR - 4)) return 0; }
    if (ver != 1) {
        set_state("server speaks protocol %u (we speak 1)", ver);
        d1_log("[shadnet] the server speaks protocol %u, we speak 1", ver);
        return 1;
    }
    tv.tv_sec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); // no timeout from here: notifications come when they come

    const char* npid = d1_user_name();
    Buf login = {0};
    pb_str(&login, 1, npid);
    pb_str(&login, 2, "d1-local"); // the project's fixed local password; the server keys on the name
    pb_str(&login, 4, "CUSA00219");
    pb_str(&login, 5, "Destiny");
    int ok = send_request(fd, CMD_LOGIN, &login, 1);
    free(login.p);
    if (!ok) return 0;
    set_state("signing in as %s", npid);

    u8* body = NULL;
    int refused = 0;
    for (;;) {
        if (!recv_all(fd, h, HDR)) break;
        u16 cmd;
        memcpy(&cmd, h + 1, 2);
        memcpy(&total, h + 3, 4);
        if (total < HDR || total > MAX_PACKET) { d1_log("[shadnet] bad packet length %u", total); break; }
        size_t n = total - HDR;
        body = realloc(body, n ? n : 1);
        if (n && !recv_all(fd, body, n)) break;
        if (h[0] == PT_NOTIFY) { on_notification(cmd, body, n); continue; }
        if (h[0] == PT_REPLY && cmd == CMD_MOD) { // an error code only
            if (n && body[0] == E_UNSUPPORTED) d1_mods_unavailable();
            continue;
        }
        if (h[0] != PT_REPLY || n < 5) continue;
        u8 err = body[0];
        u32 l;
        memcpy(&l, body + 1, 4);
        if (l > n - 5) l = (u32)(n - 5);
        Rd r = {body + 5, body + 5 + l};
        int f, wt;
        u64 v;
        const u8* s;
        size_t sl;
        if (cmd == CMD_LOGIN) {
            if (err) {
                const char* why = err < sizeof k_errors / sizeof *k_errors ? k_errors[err] : "refused";
                d1_log("[shadnet] sign-in as %s refused: %s (%u)", npid, why, err);
                set_state("sign-in refused: %s", why);
                refused = 1;
                break;
            }
            int friends = 0, online = 0;
            u64 uid = 0;
            while (pb_next(&r, &f, &wt, &v, &s, &sl)) {
                if (f == 2 && wt == 0) uid = v;
                if (f == 3 && wt == 2) {
                    friends++;
                    Rd fr = {s, s + sl};
                    int ff, fw;
                    u64 fv;
                    const u8* fs;
                    size_t fl;
                    while (pb_next(&fr, &ff, &fw, &fv, &fs, &fl))
                        if (ff == 2 && fw == 0 && fv) online++;
                }
            }
            pthread_mutex_lock(&g_lock);
            g_user_id = uid;
            snprintf(g_npid, sizeof g_npid, "%s", npid);
            pthread_mutex_unlock(&g_lock);
            d1_log("[shadnet] signed in as %s (user %lu, %d friends, %d online)", npid, (unsigned long)uid, friends, online);
            set_state("signed in as %s, %d friends (%d online)", npid, friends, online);
            if (!send_request(fd, CMD_GET_TOKEN, NULL, 0)) break;
        } else if (cmd == CMD_GET_TOKEN) {
            if (err) {
                d1_log("[shadnet] no web API token (error %u): web API calls go without one", err);
                continue;
            }
            char tok[sizeof g_token] = "", who[17] = "";
            while (pb_next(&r, &f, &wt, &v, &s, &sl)) {
                if (f == 1 && wt == 2) copy_str(tok, sizeof tok, s, sl);
                if (f == 3 && wt == 2) copy_str(who, sizeof who, s, sl);
            }
            pthread_mutex_lock(&g_lock);
            snprintf(g_token, sizeof g_token, "%s", tok);
            g_signed_in = tok[0] != 0;
            pthread_mutex_unlock(&g_lock);
            d1_log("[shadnet] web API token received%s%s", who[0] ? " for " : "", who);
            d1_mods_net_state(tok[0] != 0);
        }
    }
    free(body);
    d1_mods_net_state(0);
    pthread_mutex_lock(&g_lock);
    g_signed_in = 0;
    g_token[0] = 0;
    pthread_mutex_unlock(&g_lock);
    return refused;
}

static void* client_thread(void* arg) {
    const char* spec = getenv("D1_SHADNET_SERVER");
    int tries = 0, announced = 0;
    for (;;) {
        int fd = dial(spec);
        if (fd < 0) {
            if (!announced) {
                d1_log("[shadnet] no server at %s yet (normal without our servers or This PC's); trying again in the background",
                       spec && *spec ? spec : "127.0.0.1:31313");
                announced = 1;
            }
            set_state("no server at %s", spec && *spec ? spec : "127.0.0.1:31313");
            sleep(tries++ < 12 ? 5 : 30);
            continue;
        }
        pthread_mutex_lock(&g_lock);
        g_fd = fd;
        pthread_mutex_unlock(&g_lock);
        d1_log("[shadnet] connected to %s", spec && *spec ? spec : "127.0.0.1:31313");
        int refused = session(fd);
        pthread_mutex_lock(&g_send);
        pthread_mutex_lock(&g_lock);
        g_fd = -1;
        pthread_mutex_unlock(&g_lock);
        close(fd);
        pthread_mutex_unlock(&g_send);
        d1_log("[shadnet] disconnected%s", refused ? "" : "; reconnecting");
        if (!refused) {
            pthread_mutex_lock(&g_lock);
            if (!strncmp(g_state, "signed in", 9)) snprintf(g_state, sizeof g_state, "disconnected, reconnecting");
            pthread_mutex_unlock(&g_lock);
        }
        tries = 0;
        sleep(refused ? 30 : 3);
    }
    return NULL;
}

void d1_shadnet_start(void) {
    const char* e = getenv("D1_SHADNET");
    if (e && (!strcmp(e, "0") || !strcmp(e, "off"))) {
        set_state("off (D1_SHADNET=0)");
        d1_log("[shadnet] off (D1_SHADNET=0)");
        return;
    }
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_create(&t, &a, client_thread, NULL);
    pthread_attr_destroy(&a);
}

int d1_shadnet_token(char* out, size_t cap) {
    pthread_mutex_lock(&g_lock);
    int ok = g_signed_in && g_token[0];
    if (ok) snprintf(out, cap, "%s", g_token);
    pthread_mutex_unlock(&g_lock);
    return ok;
}

void d1_shadnet_status(char* out, size_t cap) {
    pthread_mutex_lock(&g_lock);
    snprintf(out, cap, "%s", g_state);
    pthread_mutex_unlock(&g_lock);
}
