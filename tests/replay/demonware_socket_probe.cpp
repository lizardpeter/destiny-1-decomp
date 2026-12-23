// The probe for verify_demonware_socket.py: external_libraries/demonware/platform_socket.cpp and the enhanced overrides
// (P0103). The console's calls and DemonWare's log are stand-ins that log what they are given; for the overrides the PC's
// (pc_socket.h, pc_network.h) are.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "external_libraries/demonware/platform_socket.h"
#include "pc_network.h"
#include "pc_socket.h"

using namespace d1;
using namespace d1::demonware;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
constexpr int32_t kErrors[] = {4, 9, 13, 22, 32, 34, 35, 36, 37, 40, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 64, 65, 66, 0xe6, 0xe7, 0xe8, 0};
int32_t g_errno;
int32_t result(int32_t good) {
    if (below(3)) return good;
    g_errno = kErrors[below(sizeof kErrors / sizeof *kErrors)];
    return below(8) ? -1 : -int32_t(below(1000)) - 1;
}
uint8_t g_data[64], g_in[64];
struct ConsoleAddress {
    uint8_t length, family;
    uint16_t port;
    uint32_t ip;
    uint64_t zero;
};
void put_address(const ConsoleAddress* a, uint32_t size) { put("  %u.%u %04x %08x %llx, %u", a->length, a->family, a->port, a->ip, (unsigned long long)a->zero, size); }
void answer(ConsoleAddress* a) { a->port = uint16_t(next()), a->ip = uint32_t(next()); }

int32_t amount() { return below(6) ? int32_t(below(2000)) : 0; }
ABI int32_t* s_errno() { return put("errno"), &g_errno; }
ABI int32_t s_name(char* to, uint32_t room, const char* format, uint32_t n) { return put("name %u '%s' %u", room, format, n), std::snprintf(to, room, "#%u", n % 1000); }
ABI void s_log(int32_t kind, const char* a, const char* channel, const char* file, const char* function, uint32_t line, const char* text, uint64_t value) {
    // a name's address, or a 32-bit number
    put("log %d '%s' '%s' '%s' '%s' %u '%s' %x", kind, a, channel, file, function, line, text, uint32_t(value));
}
ABI int32_t s_socket(const char* name, int32_t a, int32_t b, int32_t c) { return put("socket '%s' %d %d %d", name, a, b, c), result(int32_t(below(1000))); }
ABI int32_t s_setsockopt(int32_t s, int32_t l, int32_t o, const int32_t* v, uint32_t n) { return put("setsockopt %d %x %x %d %u", s, l, o, *v, n), result(0); }
ABI int32_t s_close(int32_t s) { return put("close %d", s), result(0); }
ABI uint16_t s_htons(uint16_t v) { return __builtin_bswap16(v); }
ABI int32_t s_bind(int32_t s, const ConsoleAddress* a, uint32_t n) { return put("bind %d", s), put_address(a, n), result(0); }
ABI int32_t s_sendto(int32_t s, const void* d, uint64_t n, int32_t f, const ConsoleAddress* a, uint32_t size) {
    return put("sendto %d %d %llu %x", s, d == g_data, (unsigned long long)n, f), put_address(a, size), result(amount());
}
ABI int32_t s_recvfrom(int32_t s, void* d, uint64_t n, int32_t f, ConsoleAddress* a, uint32_t* size) {
    return put("recvfrom %d %d %llu %x", s, d == g_in, (unsigned long long)n, f), put_address(a, *size), answer(a), result(amount());
}
ABI int32_t s_pool(const char* name, int32_t size, int32_t f) { return put("pool '%s' %d %d", name, size, f), result(int32_t(below(100))); }
ABI int32_t s_resolver(const char* name, int32_t pool, int32_t f) { return put("resolver '%s' %d %d", name, pool, f), result(int32_t(below(100))); }
ABI int32_t s_resolver_end(int32_t r) { return put("resolver end %d", r), result(0); }
ABI int32_t s_pool_end(int32_t r) { return put("pool end %d", r), result(int32_t(below(2))); }
ABI int32_t s_find(int32_t r, const char* host, uint32_t* a, int32_t t, int32_t n, int32_t f) {
    return put("find %d '%s' %x, %d %d %d", r, host, *a, t, n, f), *a = uint32_t(next()), result(0);
}
ABI int32_t s_stop(int32_t r, int32_t f) { return put("stop %d %d", r, f), result(0); }
ABI int32_t s_pton(int32_t f, const char* text, uint32_t* a) { return put("pton %d '%s'", f, text), below(2) ? *a = uint32_t(next()), 1 : 0; }
ABI const char* s_ntop(int32_t f, const uint32_t* a, char* to, uint32_t room) { return put("ntop %d %x %u", f, *a, room), below(3) ? std::strcpy(to, "1.2.3.44") : nullptr; }
ABI uint64_t s_strlen(const char* t) { return std::strlen(t); }
ABI int32_t s_listen(int32_t s, int32_t n) { return put("listen %d %d", s, n), result(0); }
ABI int32_t s_connect(int32_t s, const ConsoleAddress* a, uint32_t n) { return put("connect %d", s), put_address(a, n), result(0); }
ABI int32_t s_accept(int32_t s, ConsoleAddress* a, uint32_t* n) { return put("accept %d", s), put_address(a, *n), answer(a), result(int32_t(below(1000))); }
ABI int32_t s_send(int32_t s, const void* d, uint64_t n, int32_t f) { return put("send %d %d %llu %x", s, d == g_data, (unsigned long long)n, f), result(amount()); }
ABI int32_t s_recv(int32_t s, void* d, uint64_t n, int32_t f) { return put("recv %d %d %llu %x", s, d == g_in, (unsigned long long)n, f), result(amount()); }
ABI int32_t s_getsockopt(int32_t s, int32_t l, int32_t o, int32_t* v, uint32_t* n) {
    return put("getsockopt %d %x %x %u", s, l, o, *n), *v = below(2) ? int32_t(below(70)) : 0, result(0);
}
struct Event {
    uint32_t events, reserved;
    uint64_t id, data;
};
ABI int32_t s_epoll(const char* name, int32_t f) { return put("epoll '%s' %d", name, f), result(int32_t(below(100))); }
ABI int32_t s_epoll_add(int32_t e, int32_t op, int32_t s, const Event* v) {
    return put("epoll add %d %d %d: %x %x %llx %llx", e, op, s, v->events, v->reserved, (unsigned long long)v->id, (unsigned long long)v->data), result(0);
}
ABI int32_t s_epoll_wait(int32_t e, Event* v, int32_t n, int32_t t) { return put("epoll wait %d %d %d", e, n, t), v->events = uint32_t(below(32)), result(int32_t(below(3))); }
ABI int32_t s_epoll_end(int32_t e) { return put("epoll end %d", e), result(0); }

pc::SocketError g_error;
bool pc_result() {
    if (below(3)) return true;
    g_error = pc::SocketError(1 + below(uint64_t(pc::SocketError::other)));
    return false;
}
void put_pc(const char* what, int s, pc::SocketAddress a) { put("PC %s %d %08x %04x", what, s, a.ip, a.port); }

alignas(16) Address g_address, g_to;
char g_text[32];
template <class F>
F* as(void* f) { return reinterpret_cast<F*>(f); }

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    g_error = pc::SocketError::none, g_errno = kErrors[below(sizeof kErrors / sizeof *kErrors)];
    for (uint8_t& b : g_data) b = uint8_t(next());
    for (size_t i = 0; i < sizeof(Address); ++i) reinterpret_cast<uint8_t*>(&g_address)[i] = uint8_t(next()), reinterpret_cast<uint8_t*>(&g_to)[i] = uint8_t(next());
    for (char& c : g_text) c = '~';
    for (uint64_t counter : {0x0294e550, 0x0294e554, 0x02959eac}) image_global<uint32_t>(counter) = uint32_t(next());
    for (uint64_t counter : {kStreamBytesSent, kStreamBytesReceived}) image_global<int64_t>(counter) = 0;
    int32_t s = below(8) ? int32_t(below(1024)) : -int32_t(below(3)) - 1;
    const uint8_t a = uint8_t(below(2)), b = uint8_t(below(2));
    uint16_t port = uint16_t(next());
    const uint32_t size = uint32_t(below(3000));
    const char* const host = below(2) ? "stun1.signon.deadorbit.net" : "example.com";
    int32_t other = 0x5a5a;
    int64_t r = 0;
    put("given %d %d %d %04x %u %08x %s", s, a, b, port, size, __builtin_bswap32(g_to.ip), host);
    switch (which) {
    case 0: r = as<ABI int32_t(uint8_t, uint8_t)>(f)(a, b); break;
    case 1: r = as<ABI uint8_t(int32_t*)>(f)(&s); break;
    case 2: r = as<ABI int32_t(int32_t*, uint16_t, Address)>(f)(&s, port, g_to); break;
    case 3: r = as<ABI int32_t(int32_t, uint16_t, const void*, uint32_t, Address)>(f)(s, port, g_data, size, g_to); break;
    case 4: r = as<ABI int32_t(int32_t, Address*, uint16_t*, void*, uint32_t)>(f)(s, &g_address, &port, g_in, size); break;
    case 5: r = as<ABI int32_t(int32_t*)>(f)(&other); break;
    case 6: as<ABI void(int32_t, int32_t)>(f)(s, below(4) ? int32_t(below(9)) : -1); break;
    case 7: r = as<ABI uint8_t(const char*, Address*, uint32_t, int32_t)>(f)(host, &g_address, 4, s); break;
    case 8: as<ABI void(int32_t)>(f)(s); break;
    case 9: case 10: r = as<ABI uint8_t(int32_t, int32_t)>(f)(s, int32_t(size)); break;
    case 11: case 13: as<ABI void(Address*, const char*)>(f)(&g_address, below(2) ? "12.34.56.78" : "::1"); break;
    case 12: as<ABI void(Address*, uint16_t, const char*)>(f)(&g_address, port, below(2) ? "12.34.56.78" : "::1"); break;
    case 14: r = int64_t(as<ABI uint64_t(const Address*, char*, uint32_t)>(f)(&g_address, g_text, 32)); break;
    case 15: r = int64_t(as<ABI uint64_t(const Address*, uint16_t, char*, uint32_t)>(f)(&g_address, port, g_text, 32)); break;
    case 16: r = as<ABI int32_t(uint8_t)>(f)(a); break;
    case 17: r = as<ABI uint8_t(int32_t)>(f)(s); break;
    case 18: case 19: r = as<ABI int32_t(int32_t, uint16_t, Address)>(f)(s, port, g_to); break;
    case 20: r = as<ABI uint8_t(int32_t, int32_t*, Address*, uint16_t*)>(f)(s, &other, &g_address, &port); break;
    case 21: r = as<ABI int32_t(int32_t, const void*, uint32_t)>(f)(s, g_data, size); break;
    case 22: r = as<ABI int32_t(int32_t, void*, uint32_t)>(f)(s, g_in, size); break;
    case 23: r = as<ABI uint8_t(int32_t)>(f)(s); break;
    case 24: r = as<ABI uint8_t(int32_t, int32_t*)>(f)(s, &other); break;
    }
    put("= %lld", (long long)r);
    put("after %d %d %04x %08x %x %x", s, other, port, __builtin_bswap32(g_address.ip), g_address.family, g_address.pad_82);
    put("bytes %lld %lld", (long long)image_global<int64_t>(kStreamBytesSent), (long long)image_global<int64_t>(kStreamBytesReceived));
    put("text %.32s", g_text);
    put("counters %x %x %x", image_global<uint32_t>(0x0294e550), image_global<uint32_t>(0x0294e554), image_global<uint32_t>(0x02959eac));
    uint32_t rest = 1;  // (what names_find copies there is whatever was on its stack)
    if (which != 7)
        for (uint8_t v : g_address.rest) rest = (rest ^ v) * 16777619u;
    put("rest %x", rest);
}
}  // namespace

namespace d1::pc {
int socket_open(SocketKind k) { return put("PC open %s", k == SocketKind::stream ? "stream" : "datagrams"), pc_result() ? int(below(1000)) : -1; }
bool socket_close(int s) { return put("PC close %d", s), pc_result(); }
bool socket_allow_broadcast(int s, bool on) { return put("PC broadcast %d %d", s, on), pc_result(); }
bool socket_set_send_buffer(int s, int n) { return put("PC send buffer %d %d", s, n), pc_result(); }
bool socket_set_receive_buffer(int s, int n) { return put("PC receive buffer %d %d", s, n), pc_result(); }
bool socket_bind(int s, SocketAddress a) { return put_pc("bind", s, a), pc_result(); }
bool socket_listen(int s, int n) { return put("PC listen %d %d", s, n), pc_result(); }
bool socket_connect(int s, SocketAddress a) { return put_pc("connect", s, a), pc_result(); }
int socket_accept(int s, SocketAddress* a) { return put("PC accept %d", s), *a = {0x01020304, 0x1234}, pc_result() ? int(below(1000)) : -1; }
int socket_send(int s, const void* d, int n) { return put("PC send %d %d %d", s, d == g_data, n), pc_result() ? amount() : -1; }
int socket_send_to(int s, const void* d, int n, SocketAddress a) { return put("PC send to %d %d %d", s, d == g_data, n), put_pc("to", s, a), pc_result() ? amount() : -1; }
int socket_receive(int s, void* d, int n) { return put("PC receive %d %d %d", s, d == g_in, n), pc_result() ? amount() : -1; }
int socket_receive_from(int s, void* d, int n, SocketAddress& a) {
    return put("PC receive from %d %d %d", s, d == g_in, n), a = {0x01020304, 0x1234}, pc_result() ? amount() : -1;
}
Connection socket_connection(int s) {
    const auto c = Connection(below(3));
    return put("PC connection %d: %d", s, int(c)), c;
}
SocketError socket_error() { return g_error; }
bool address_read(const char* text, uint32_t& ip) { return put("PC read '%s'", text), text[0] == '1' && (ip = 0x01020304, true); }
int address_write(uint32_t ip, char* to, int room) { return put("PC write %08x %d", ip, room), std::snprintf(to, size_t(room), "written"); }
bool network_find(const char* host, uint32_t& ip) { return put("PC find '%s'", host), host[0] == 's' && (ip = 0x01020304, true); }
}  // namespace d1::pc

namespace d1::demonware {
ABI int32_t socket_create_enhanced(uint8_t, uint8_t);
ABI uint8_t socket_close_enhanced(int32_t*);
ABI int32_t socket_bind_enhanced(int32_t*, uint16_t, Address);
ABI int32_t socket_send_to_enhanced(int32_t, uint16_t, const void*, uint32_t, Address);
ABI int32_t socket_receive_from_enhanced(int32_t, Address*, uint16_t*, void*, uint32_t);
ABI int32_t names_open_enhanced(int32_t*);
ABI void names_close_enhanced(int32_t, int32_t);
ABI uint8_t names_find_enhanced(const char*, Address*, uint32_t, int32_t);
ABI void names_stop_enhanced(int32_t);
ABI uint8_t socket_set_send_buffer_enhanced(int32_t, int32_t);
ABI uint8_t socket_set_receive_buffer_enhanced(int32_t, int32_t);
ABI void address_read_enhanced(Address*, const char*);
ABI void address_read_family_enhanced(Address*, uint16_t, const char*);
ABI void address_read_other_enhanced(Address*, const char*);
ABI uint64_t address_write_enhanced(const Address*, char*, uint32_t);
ABI uint64_t address_write_family_enhanced(const Address*, uint16_t, char*, uint32_t);
ABI int32_t stream_create_enhanced(uint8_t);
ABI uint8_t stream_close_enhanced(int32_t);
ABI int32_t stream_listen_enhanced(int32_t, uint16_t, Address);
ABI int32_t stream_connect_enhanced(int32_t, uint16_t, Address);
ABI uint8_t stream_accept_enhanced(int32_t, int32_t*, Address*, uint16_t*);
ABI int32_t stream_send_enhanced(int32_t, const void*, uint32_t);
ABI int32_t stream_receive_enhanced(int32_t, void*, uint32_t);
ABI uint8_t stream_failed_enhanced(int32_t);
ABI uint8_t stream_writable_enhanced(int32_t, int32_t*);
}  // namespace d1::demonware

#define BOTH(suffix)                                                                                                                              \
    (void*)socket_create##suffix, (void*)socket_close##suffix, (void*)socket_bind##suffix, (void*)socket_send_to##suffix,                         \
        (void*)socket_receive_from##suffix, (void*)names_open##suffix, (void*)names_close##suffix, (void*)names_find##suffix,                     \
        (void*)names_stop##suffix, (void*)socket_set_send_buffer##suffix, (void*)socket_set_receive_buffer##suffix, (void*)address_read##suffix,  \
        (void*)address_read_family##suffix, (void*)address_read_other##suffix, (void*)address_write##suffix, (void*)address_write_family##suffix, \
        (void*)stream_create##suffix, (void*)stream_close##suffix, (void*)stream_listen##suffix, (void*)stream_connect##suffix,                   \
        (void*)stream_accept##suffix, (void*)stream_send##suffix, (void*)stream_receive##suffix, (void*)stream_failed##suffix,                    \
        (void*)stream_writable##suffix
extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_errno, (void*)s_name, (void*)s_log, (void*)s_socket, (void*)s_setsockopt, (void*)s_close, (void*)s_htons, (void*)s_htons,
                              (void*)s_bind, (void*)s_sendto, (void*)s_recvfrom, (void*)s_pool, (void*)s_resolver, (void*)s_resolver_end, (void*)s_pool_end,
                              (void*)s_find, (void*)s_stop, (void*)s_pton, (void*)s_ntop, (void*)s_strlen, (void*)s_listen, (void*)s_connect, (void*)s_accept,
                              (void*)s_send, (void*)s_recv, (void*)s_getsockopt, (void*)s_epoll, (void*)s_epoll_add, (void*)s_epoll_wait, (void*)s_epoll_end};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {BOTH()};
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {BOTH(_enhanced)};
    return run(which, seed, ours[which]), g_log.c_str();
}
int probe_error() { return int(g_error); }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
