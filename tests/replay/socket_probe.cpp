// The probe for verify_socket.py: engine/platform/socket.cpp and the enhanced overrides (P0103). The console's calls are
// answered by stand-ins that log what they are given; for the overrides the PC's (pc_socket.h) are.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/socket.h"
#include "pc_socket.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
void put_bytes(const char* what, const void* p, size_t n) {
    std::string s = what;
    char b[4];
    for (size_t i = 0; i < n; ++i) std::snprintf(b, sizeof b, " %02x", static_cast<const uint8_t*>(p)[i]), s += b;
    put("%s", s.c_str());
}
void put_address(const char* what, const void* p) {
    uint8_t b[16];
    std::memcpy(b, p, 16);
    if (b[0] == 0x1c) std::memset(b + 4, 0, 4);  // the original leaves its flow label as it finds it
    put_bytes(what, b, 16);
}

constexpr int32_t kErrors[] = {4, 9, 13, 22, 32, 34, 35, 36, 37, 49, 50, 51, 52, 53, 54, 55, 57, 58, 59, 60, 61, 62, 64, 65, 66, 0, -1};
int32_t g_errno;
int32_t result(int32_t good) {
    if (below(3)) return good;
    g_errno = kErrors[below(sizeof kErrors / sizeof *kErrors)];
    return below(8) ? -1 : -int32_t(below(1000)) - 1;
}
uint8_t g_data[64], g_in[64];
struct Time {
    int64_t s, us;
};
const char g_name[] = "an endpoint";
const char* named(const char* n) { return n == g_name ? "name" : n == nullptr ? "null" : n == &image_global<const char>(0x012ad038) ? "none" : "other"; }

int32_t amount() { return below(6) ? int32_t(below(2000)) : 0; }
ABI int32_t* s_errno() { return put("errno"), &g_errno; }
ABI int32_t s_socket(int32_t a, int32_t b, int32_t c) { return put("socket %d %d %d", a, b, c), result(int32_t(below(1000))); }
ABI int64_t s_send(int32_t s, const void* d, int64_t n, int32_t f) { return put("send %d %d %lld %x", s, d == g_data, (long long)n, f), result(amount()); }
struct Message {
    void* name;
    uint32_t name_size, pad_0c;
    struct Part {
        const void* data;
        int64_t size;
    }* parts;
    int32_t count, pad_1c;
    void* control;
    uint32_t control_size;
    int32_t flags;
};
ABI int32_t s_sendmsg(int32_t s, const Message* m, int32_t f) {
    put("sendmsg %d %p %u, %d parts, %p %u %d, %x", s, m->name, m->name_size, m->count, m->control, m->control_size, m->flags, f);
    for (int i = 0; i < m->count; ++i) put(" %ld %lld", long(static_cast<const uint8_t*>(m->parts[i].data) - g_data), (long long)m->parts[i].size);
    return result(amount());
}
ABI int64_t s_recv(int32_t s, void* d, int64_t n, int32_t f) { return put("recv %d %d %lld %x", s, d == g_in, (long long)n, f), result(amount()); }
ABI int32_t s_shutdown(int32_t s, int32_t how) { return put("shutdown %d %d", s, how), result(0); }
ABI int32_t s_close(int32_t s) { return put("close %d", s), result(0); }
ABI int32_t s_select(int32_t n, uint64_t* r, uint64_t* w, uint64_t* x, const Time* t) {
    put("select %d, %lld %lld", n, (long long)t->s, (long long)t->us);
    int32_t ready = 0;
    for (uint64_t* set : {r, w, x}) {
        if (!set) {
            put(" -");
            continue;
        }
        put_bytes(" ", set, 128);
        for (int i = 0; i < 16; ++i) {
            if (below(2)) set[i] = 0;
            ready += __builtin_popcountll(set[i]);
        }
    }
    const int32_t e = result(ready);
    return e;
}
ABI int64_t s_recvfrom(int32_t s, void* d, int64_t n, int32_t f, void* a, uint32_t* size) {
    put("recvfrom %d %d %lld %x %u", s, d == g_in, (long long)n, f, *size);
    std::memset(a, int(below(256)), 16);
    return result(amount());
}
ABI int32_t s_accept(int32_t s, void* a, uint32_t* size) { return put("accept %d %u", s, *size), std::memset(a, int(below(256)), 16), result(int32_t(below(1000))); }
ABI int32_t s_listen(int32_t s, int32_t n) { return put("listen %d %d", s, n), result(0); }
ABI int32_t s_connect(int32_t s, const void* a, uint32_t n) { return put("connect %d %u", s, n), put_address(" ", a), result(0); }
ABI int32_t s_bind(int32_t s, const void* a, uint32_t n) { return put("bind %d %u", s, n), put_address(" ", a), result(0); }
ABI int32_t s_getsockopt(int32_t s, int32_t l, int32_t o, int32_t* v, uint32_t* n) { return put("getsockopt %d %x %x %d %u", s, l, o, *v, *n), *v = 61, result(0); }
ABI int32_t s_setsockopt(int32_t s, int32_t l, int32_t o, const void* v, uint32_t n) { return put("setsockopt %d %x %x", s, l, o), put_bytes(" ", v, n), result(0); }
ABI int64_t s_sendto(int32_t s, const void* d, int64_t n, int32_t f, const void* a, uint32_t size) {
    return put("sendto %d %d %lld %x %u", s, d == g_data, (long long)n, f, size), put_address(" ", a), result(amount());
}
ABI int32_t s_getsockname(int32_t s, void* a, uint32_t* n) { return put("getsockname %d %u", s, *n), std::memset(a, int(below(256)), 16), result(0); }
ABI int32_t s_info(int32_t s, uint8_t* to, int32_t n, int32_t f) {
    put("info %d %d %d", s, n, f);
    for (int i = 0; i < 0x98; ++i) to[i] = uint8_t(next());
    return result(0);
}
// the engine's own, around them
ABI uint8_t s_open(Endpoint* e) {
    const bool good = below(4);
    put("open %d", good), e->socket = good ? int32_t(below(1000)) : -1;
    return good;
}
ABI uint8_t s_option(Endpoint*, uint32_t o, int32_t v) { return put("option %u %d", o, v), below(2); }
ABI uint8_t s_blocking(Endpoint*, uint8_t on) {
    const bool good = below(4) != 0;
    return put("blocking %d: %d", on, good), good;
}

pc::SocketError g_error;
bool pc_result() {
    if (below(3)) return true;
    g_error = pc::SocketError(1 + below(uint64_t(pc::SocketError::other)));
    return false;
}
void put_pc(const char* what, int s, pc::SocketAddress a) { put("PC %s %d %x:%u", what, s, a.ip, a.port); }

alignas(16) Endpoint g_endpoint;
alignas(16) NetworkAddress g_address;
alignas(16) SocketAddress g_socket_address;
alignas(16) EndpointWait g_waits[5];
alignas(16) SocketStatistics g_statistics;
template <class F>
F* as(void* f) { return reinterpret_cast<F*>(f); }

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    g_error = pc::SocketError::none, g_errno = kErrors[below(sizeof kErrors / sizeof *kErrors)];
    if (which == 1) g_error = pc::SocketError(below(uint64_t(pc::SocketError::other) + 1));
    for (uint8_t& b : g_data) b = uint8_t(next());
    const int32_t s = int32_t(below(1024)), size = int32_t(below(3000)) - (below(20) == 0 ? 3000 : 0), flags = below(2) ? 0 : int32_t(below(256));
    g_endpoint = {below(6) ? int32_t(below(1024)) : -1, uint32_t(below(6)), int64_t(next()), uint32_t(next()), uint16_t(next()), uint16_t(next()), below(2) ? g_name : nullptr};
    for (uint16_t& w : g_address.words) w = uint16_t(next());
    g_address.port = uint16_t(next());
    constexpr int16_t kTypes[] = {4, 4, 4, -3, 0x10, 0, 3, -2, -1};
    g_address.type = kTypes[below(9)];
    for (uint8_t& b : g_socket_address.bytes) b = uint8_t(next());
    int64_t r = 0;
    uint8_t told = 0x77;
    switch (which) {
    case 0: as<ABI void(SocketAddress*)>(f)(&g_socket_address); break;
    case 1: r = as<ABI int32_t()>(f)(); break;
    case 2: {
        const int32_t kind = int32_t(below(4)) - 1;
        put("asked %d", kind);
        r = as<ABI int32_t(int32_t, int32_t)>(f)(kind, int32_t(next()));
        break;
    }
    case 3: r = as<ABI int32_t(int32_t, const void*, int32_t, int32_t)>(f)(s, g_data, size, flags); break;
    case 4: {
        const void* data[5];
        int32_t sizes[5];
        for (int i = 0; i < 5; ++i) data[i] = g_data + below(64), sizes[i] = int32_t(below(100)) - (below(9) == 0);
        r = as<ABI int32_t(int32_t, const void* const*, const int32_t*, int32_t, int32_t)>(f)(s, data, sizes, int32_t(below(7)) - 1, flags);
        break;
    }
    case 5: r = as<ABI int64_t(int32_t, void*, int32_t, int32_t)>(f)(s, g_in, size, flags); break;
    case 6: case 7: case 14: case 15: r = as<ABI int32_t(int32_t)>(f)(s); break;
    case 8: r = as<ABI int64_t(int32_t, void*, int32_t, int32_t, SocketAddress*)>(f)(s, g_in, size, flags, &g_socket_address); break;
    case 9: case 13: r = as<ABI int32_t(int32_t, SocketAddress*)>(f)(s, &g_socket_address); break;
    case 10: r = as<ABI int32_t(int32_t, int32_t)>(f)(s, size); break;
    case 11: case 12: r = as<ABI int32_t(int32_t, const SocketAddress*)>(f)(s, &g_socket_address); break;
    case 16: r = as<ABI uint8_t(int32_t, SocketStatistics*)>(f)(s, &g_statistics); break;
    case 17: r = as<ABI int64_t(int32_t, const void*, int32_t, int32_t, const SocketAddress*)>(f)(s, g_data, size, flags, &g_socket_address); break;
    case 18: r = as<ABI int64_t(const Endpoint*, const void*, int64_t, const NetworkAddress*)>(f)(&g_endpoint, g_data, size, &g_address); break;
    case 19: {
        const uint32_t o = uint32_t(below(9)) - (below(9) == 0 ? 20 : 0);
        const int64_t value = int64_t(below(2) ? next() : below(2));
        put("asked %u %d", o, int32_t(value));
        r = as<ABI uint8_t(const Endpoint*, uint32_t, int64_t)>(f)(&g_endpoint, o, value);
        break;
    }
    case 20: case 21: r = as<ABI uint8_t(Endpoint*, const NetworkAddress*)>(f)(&g_endpoint, &g_address); break;
    case 22: {
        for (EndpointWait& w : g_waits) w = {below(3) ? int32_t(below(1024)) : -1, 0, below(2) ? g_name : nullptr, 1, 0};
        const int64_t count = int64_t(below(7)) - 1, ms = int64_t(below(5000)) - (below(9) ? 0 : 5000);
        std::string asked;
        for (int64_t i = 0; i < count; ++i)
            if (g_waits[i].socket != -1) asked += " " + std::to_string(g_waits[i].socket);
        put("asked %lld ms:%s", (long long)ms, asked.c_str());
        r = as<ABI int64_t(const EndpointWait*, int64_t, int64_t)>(f)(g_waits, count, ms);
        break;
    }
    case 23: r = as<ABI uint8_t(const Endpoint*)>(f)(&g_endpoint); break;
    case 24: r = as<ABI uint8_t(Endpoint*, uint8_t*)>(f)(&g_endpoint, &told); break;
    }
    put("= %lld", (long long)r);
    put("told %x name %s", told, named(g_endpoint.name));
    put("endpoint %d flags %x", g_endpoint.socket, g_endpoint.flags);
    put("address %x %u %d", g_address.ip, g_address.port, g_address.type);
    put_bytes("rest", &g_endpoint, sizeof g_endpoint);
    put_bytes("socket address", &g_socket_address, 16);
    put_bytes("statistics", &g_statistics, which == 16 ? sizeof g_statistics : 0);
}
}  // namespace

namespace d1::pc {
int socket_open(SocketKind k) { return put("PC open %s", k == SocketKind::stream ? "stream" : "datagrams"), pc_result() ? int(below(1000)) : -1; }
bool socket_close(int s) { return put("PC close %d", s), pc_result(); }
bool socket_set_blocking(int s, bool on) { return put("PC blocking %d %d", s, on), pc_result(); }
bool socket_allow_broadcast(int s, bool on) { return put("PC broadcast %d %d", s, on), pc_result(); }
bool socket_set_no_delay(int s, bool on) { return put("PC no delay %d %d", s, on), pc_result(); }
bool socket_set_send_buffer(int s, int n) { return put("PC send buffer %d %d", s, n), pc_result(); }
bool socket_set_receive_buffer(int s, int n) { return put("PC receive buffer %d %d", s, n), pc_result(); }
bool socket_bind(int s, SocketAddress a) { return put_pc("bind", s, a), pc_result(); }
bool socket_listen(int s, int n) { return put("PC listen %d %d", s, n), pc_result(); }
bool socket_connect(int s, SocketAddress a) { return put_pc("connect", s, a), pc_result(); }
int socket_accept(int s, SocketAddress* a) { return put("PC accept %d", s), *a = {0x01020304, 5060}, pc_result() ? int(below(1000)) : -1; }
bool socket_bound_to(int s, SocketAddress& a) { return put("PC bound to %d", s), a = {0x01020304, 5060}, pc_result(); }
bool socket_stop_receiving(int s) { return put("PC stop receiving %d", s), pc_result(); }
int socket_send(int s, const void* d, int n) { return put("PC send %d %d %d", s, d == g_data, n), pc_result() ? amount() : -1; }
int socket_send_to(int s, const void* d, int n, SocketAddress a) { return put("PC send to %d %d %d", s, d == g_data, n), put_pc("to", s, a), pc_result() ? amount() : -1; }
int socket_send_parts(int s, const SocketPart* p, int n) {
    put("PC send parts %d, %d", s, n);
    for (int i = 0; i < n; ++i) put(" %ld %d", long(static_cast<const uint8_t*>(p[i].data) - g_data), p[i].size);
    return pc_result() ? amount() : -1;
}
int socket_receive(int s, void* d, int n) { return put("PC receive %d %d %d", s, d == g_in, n), pc_result() ? amount() : -1; }
int socket_receive_from(int s, void* d, int n, SocketAddress& a) {
    return put("PC receive from %d %d %d", s, d == g_in, n), a = {0x01020304, 5060}, pc_result() ? amount() : -1;
}
int socket_wait(const int* s, int n, int ms) {
    put("PC wait %d, %d ms", n, ms);
    for (int i = 0; i < n; ++i) put(" %d", s[i]);
    return pc_result() ? int(below(uint64_t(n) + 1)) : -1;
}
bool socket_has_data(int s) { return put("PC has data %d", s), below(2); }
Connection socket_connection(int s) {
    const auto c = Connection(below(3));
    return put("PC connection %d: %d", s, int(c)), c;
}
SocketError socket_error() { return g_error; }
}  // namespace d1::pc

namespace d1::engine::platform {
ABI void socket_address_init_enhanced(SocketAddress*);
ABI int32_t socket_failure_enhanced();
ABI int32_t socket_open_enhanced(int32_t, int32_t);
ABI int32_t socket_send_enhanced(int32_t, const void*, int32_t, int32_t);
ABI int32_t socket_send_parts_enhanced(int32_t, const void* const*, const int32_t*, int32_t, int32_t);
ABI int64_t socket_receive_enhanced(int32_t, void*, int32_t, int32_t);
ABI int32_t socket_stop_receiving_enhanced(int32_t);
ABI int32_t socket_close_enhanced(int32_t);
ABI int64_t socket_receive_from_enhanced(int32_t, void*, int32_t, int32_t, SocketAddress*);
ABI int32_t socket_accept_enhanced(int32_t, SocketAddress*);
ABI int32_t socket_listen_enhanced(int32_t, int32_t);
ABI int32_t socket_bind_enhanced(int32_t, const SocketAddress*);
ABI int64_t socket_send_to_enhanced(int32_t, const void*, int32_t, int32_t, const SocketAddress*);
ABI int32_t socket_bound_to_enhanced(int32_t, SocketAddress*);
ABI int32_t socket_set_blocking_enhanced(int32_t);
ABI int32_t socket_set_not_blocking_enhanced(int32_t);
ABI uint8_t socket_statistics_enhanced(int32_t, SocketStatistics*);
ABI int64_t endpoint_send_to_enhanced(const Endpoint*, const void*, int64_t, const NetworkAddress*);
ABI uint8_t endpoint_set_option_enhanced(const Endpoint*, uint32_t, int64_t);
ABI uint8_t endpoint_bind_enhanced(Endpoint*, const NetworkAddress*);
ABI uint8_t endpoint_connect_enhanced(Endpoint*, const NetworkAddress*);
ABI int64_t endpoints_wait_enhanced(const EndpointWait*, int64_t, int64_t);
ABI uint8_t endpoint_has_data_enhanced(const Endpoint*);
ABI uint8_t endpoint_check_connection_enhanced(Endpoint*, uint8_t*);
}  // namespace d1::engine::platform

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_errno, (void*)s_socket, (void*)s_send, (void*)s_sendmsg, (void*)s_recv, (void*)s_shutdown, (void*)s_close,
                              (void*)s_select, (void*)s_recvfrom, (void*)s_accept, (void*)s_listen, (void*)s_connect, (void*)s_bind, (void*)s_getsockopt,
                              (void*)s_setsockopt, (void*)s_sendto, (void*)s_getsockname, (void*)s_info, (void*)s_open, (void*)s_option, (void*)s_blocking};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)socket_address_init, (void*)socket_failure, (void*)socket_open, (void*)socket_send, (void*)socket_send_parts,
                                 (void*)socket_receive, (void*)socket_stop_receiving, (void*)socket_close, (void*)socket_receive_from, (void*)socket_accept,
                                 (void*)socket_listen, (void*)socket_connect, (void*)socket_bind, (void*)socket_bound_to, (void*)socket_set_blocking,
                                 (void*)socket_set_not_blocking, (void*)socket_statistics, (void*)socket_send_to, (void*)endpoint_send_to,
                                 (void*)endpoint_set_option, (void*)endpoint_bind, (void*)endpoint_connect, (void*)endpoints_wait, (void*)endpoint_has_data,
                                 (void*)endpoint_check_connection};
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)socket_address_init_enhanced, (void*)socket_failure_enhanced, (void*)socket_open_enhanced, (void*)socket_send_enhanced,
                                 (void*)socket_send_parts_enhanced, (void*)socket_receive_enhanced, (void*)socket_stop_receiving_enhanced,
                                 (void*)socket_close_enhanced, (void*)socket_receive_from_enhanced, (void*)socket_accept_enhanced, (void*)socket_listen_enhanced,
                                 nullptr, (void*)socket_bind_enhanced, (void*)socket_bound_to_enhanced, (void*)socket_set_blocking_enhanced,
                                 (void*)socket_set_not_blocking_enhanced, (void*)socket_statistics_enhanced, (void*)socket_send_to_enhanced,
                                 (void*)endpoint_send_to_enhanced, (void*)endpoint_set_option_enhanced, (void*)endpoint_bind_enhanced,
                                 (void*)endpoint_connect_enhanced, (void*)endpoints_wait_enhanced, (void*)endpoint_has_data_enhanced,
                                 (void*)endpoint_check_connection_enhanced};
    return run(which, seed, ours[which]), g_log.c_str();
}
int probe_error() { return int(g_error); }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
