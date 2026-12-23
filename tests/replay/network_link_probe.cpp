// The probe for verify_network_link.py: engine/platform/network_link.cpp and the enhanced overrides (P0107), with stand-ins
// for the console's answers, the engine's log and crash report, and the PC's (pc_network.h).
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/network_link.h"
#include "pc_network.h"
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
ABI int32_t s_info(int32_t which, void* to) {
    put("info %d", which);
    std::memset(to, 0, 256);
    const uint32_t number = which == 3 ? uint32_t(below(1500)) : uint32_t(below(3));
    if (which == 14) std::strcpy(static_cast<char*>(to), below(4) ? "10.1.2.3" : "");
    else std::memcpy(to, &number, 4);
    return below(4) ? 0 : int32_t(next()) | 1;
}
ABI int32_t s_mac(uint8_t* to, int32_t f) {
    put("mac %d", f);
    for (int i = 0; i < 6; ++i) to[i] = uint8_t(next());
    return 0;
}
ABI const char* s_strchr(const char* t, int32_t c) { return std::strchr(t, c); }
ABI void s_copy(char* to, const char* from, int64_t room) { put("copy %lld", (long long)room), std::snprintf(to, size_t(room), "%s", from); }
ABI int32_t s_sscanf(const char* t, const char* f, uint16_t* to) { return put("sscanf '%s' '%s'", t, f), std::sscanf(t, "%hu", to); }
ABI int32_t s_pton(int32_t f, const char* t, uint32_t* to) { return put("pton %d '%s' %x", f, t, *to), pc::address_read(t, *to) ? *to = __builtin_bswap32(*to), 1 : -int32_t(below(2)); }
ABI int32_t s_acquire(uint8_t*) { return put("acquire"), below(2); }
ABI void s_release(uint8_t* g) { put("release"), *g = 1; }
ABI uint32_t s_field(const char* name) { return put("field '%s'", name), uint32_t(next()); }
ABI void s_report(uint32_t n, const char* v, uint32_t f) { put("report %x '%s' %u", n, v, f); }
ABI const char* s_session() { return "a session"; }
ABI uint32_t s_log_name(const char* t) { return put("log name '%s'", t), uint32_t(next()); }
ABI void s_print(char* to, const char* t, uint32_t a, uint32_t b) { std::snprintf(to, 320, "%s %u %u", t, a, b); }
ABI void s_log(uint32_t n, const char* t) { put("log %x '%s'", n, t); }
ABI int32_t s_init() { return put("net init"), 0; }
ABI int32_t s_term() { return put("net term"), 0; }

template <class F>
F* as(void* f) { return reinterpret_cast<F*>(f); }
constexpr uint64_t kGuards[] = {0x02801610, 0x02801620, 0x02686970, 0x0291f620}, kNumbers[] = {0x0280160c, 0x02801618, 0x02686968};
const char* const kTexts[] = {"1.2.3.4:5", "12.34.56.78:3074", "255.255.255.255:65535", "1.2.3.4", "1.2.3:4", "a.b.c.d:7", ":80", "1.2.3.4:", "1.2.3.4:x", "",
                              "9.8.7.6:0 and more", "1.1.1.1:12:13"};

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    for (uint64_t g : kGuards) image_global<uint64_t>(g) = below(2);
    for (uint64_t n : kNumbers) image_global<uint32_t>(n) = uint32_t(next());
    NetworkAddress a;
    for (uint16_t& w : a.words) w = uint16_t(next());
    a.port = uint16_t(next()), a.type = int16_t(next());
    uint8_t one[8] = {0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}, two = 0x55;
    uint64_t number = next();
    uint32_t strength = 0x5555;
    uint32_t r = 0;
    const uint32_t bytes = uint32_t(below(1500));
    std::string text = kTexts[seed % 12];
    if (seed % 97 == 0) text = std::string(200 + seed % 100, '1') + ":1";
    if (which == 1) put("text %s", text.c_str());
    switch (which) {
    case 0: as<ABI void(uint8_t*, uint64_t*)>(f)(one, &number); break;
    case 1: r = as<ABI uint8_t(const char*, NetworkAddress*)>(f)(text.c_str(), &a); break;
    case 2: as<ABI void(uint8_t*, uint8_t*)>(f)(one, &two); break;
    case 3: r = as<ABI uint32_t(uint32_t*)>(f)(&strength); break;
    case 4: r = as<ABI uint8_t(uint32_t)>(f)(bytes); break;
    default: as<ABI void()>(f)(); break;
    }
    put("= %u", r);
    put("bytes %02x%02x%02x%02x%02x%02x%02x %x, number %llx, strength %x", one[0], one[1], one[2], one[3], one[4], one[5], one[6], two, (unsigned long long)number, strength);
    put("address %x:%u %d, %x %x", a.ip, a.port, a.type, a.words[2], a.words[7]);
    for (uint64_t g : kGuards) put("guard %llx", (unsigned long long)image_global<uint64_t>(g));
    for (uint64_t n : kNumbers) put("number %x", image_global<uint32_t>(n));
}
bool g_on = true;
}  // namespace

namespace d1::pc {
bool network_on() { return g_on; }
uint32_t network_address() { return 0x01020304; }
void network_machine(uint8_t (&id)[6]) { std::memcpy(id, "\x02\xd1\x11\x22\x33\x45", 6); }
bool address_read(const char* t, uint32_t& ip) {
    uint32_t a, b, c, d;
    char end;
    return std::sscanf(t, "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &end) == 4 && (ip = a << 24 | b << 16 | c << 8 | d, true);
}
int address_write(uint32_t ip, char* to, int room) { return std::snprintf(to, size_t(room), "PC %x", ip); }
}  // namespace d1::pc

namespace d1::engine::platform {
ABI void network_machine_number_enhanced(uint8_t*, uint64_t*);
ABI uint8_t network_address_read_enhanced(const char*, NetworkAddress*);
ABI void network_link_state_enhanced(uint8_t*, uint8_t*);
ABI uint32_t network_signal_enhanced(uint32_t*);
ABI uint8_t network_takes_packets_of_enhanced(uint32_t);
ABI void report_session_enhanced();
ABI void sound_network_open_enhanced();
ABI void sound_network_close_enhanced();
}  // namespace d1::engine::platform

#define BOTH(x) (void*)network_machine_number##x, (void*)network_address_read##x, (void*)network_link_state##x, (void*)network_signal##x, \
                (void*)network_takes_packets_of##x, (void*)report_session##x, (void*)sound_network_open##x, (void*)sound_network_close##x
extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_info, (void*)s_mac, (void*)s_strchr, (void*)s_copy, (void*)s_sscanf, (void*)s_pton, (void*)s_acquire, (void*)s_release,
                              (void*)s_field, (void*)s_report, (void*)s_session, (void*)s_log_name, (void*)s_print, (void*)s_log, (void*)s_init, (void*)s_term};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {BOTH()};
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed, int on) {
    static void* const ours[] = {BOTH(_enhanced)};
    return g_on = on, run(which, seed, ours[which]), g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
