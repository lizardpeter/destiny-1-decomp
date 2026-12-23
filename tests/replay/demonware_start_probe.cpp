// The probe for verify_demonware_start.py: engine/platform/demonware_start.cpp and the enhanced override (P0120). Every
// callee is a stand-in that logs what it is given; the transport's settings are logged whole when it is started.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "engine/platform/demonware_start.h"
#include "pc_network.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void fill(void* p, size_t n) {
    for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(p)[i] = uint8_t(next() >> 5);
}
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
using ull = unsigned long long;
ull hash(const void* p, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}
alignas(16) uint8_t g_blocks[8][0x5200];  // what bd_alloc gives
int g_block;
bdInetAddr g_local[8];
void* g_servers[8];
TransportConfig* g_config;
bool g_online, g_answers;
uint32_t g_ip;
ull image(const void* p) { return reinterpret_cast<uint64_t>(p) - kImageBase; }
const char* where(const void* p) {
    static char texts[8][40];
    static int n;
    char* const t = texts[n++ & 7];
    const auto in = [&](const char* name, const void* base, size_t size, size_t unit) {
        const int64_t d = static_cast<const char*>(p) - static_cast<const char*>(base);
        return d >= 0 && size_t(d) < size && (std::snprintf(t, 40, "%s+%llx.%llx", name, ull(d) / unit, ull(d) % unit), true);
    };
    if (!p) return "null";
    if (in("block", g_blocks, sizeof g_blocks, sizeof g_blocks[0]) || in("local", g_local, sizeof g_local, sizeof g_local[0]) ||
        in("servers", g_servers, sizeof g_servers, 8) || in("config", g_config, sizeof *g_config, 1)) return t;
    if (image(p) < 0x3000000) return std::snprintf(t, 40, "image+%llx", image(p)), t;
    return "stack";
}
ABI void s_config(TransportConfig* c) {
    g_config = c;
    fill(c, sizeof *c);
    c->local.data = g_local, c->local.size = uint32_t(next() % 4), c->local.room = c->local.size + uint32_t(next() % 2 ? 0 : 1);
    c->servers.data = g_servers, c->servers.size = uint32_t(next() % 5), c->servers.room = 6;
    if (next() % 5 == 0) c->local = {nullptr, 0, 0};
    put("config");
}
uint8_t g_machine[6];
ABI const uint8_t* s_machine() { return put("machine"), g_machine; }
ABI int32_t s_info(int32_t code, char* info) {
    put("info %d", code);
    if (!g_online) return int32_t(0x80412100 + g_ip % 16);  // (no draw: the PC's version doesn't ask)
    return std::snprintf(info, 0x100, "ip %x", g_ip), 0;
}
ABI int32_t s_pton(int32_t family, const char* text, uint32_t* to) {
    put("pton %d '%s'", family, text);
    if (!g_answers) return int32_t(g_ip % 3) - 2;
    return *to = g_ip, int32_t(1 + g_ip % 2);
}
ABI bool s_logs(uint32_t channel, uint32_t level) { return put("logs %u %u", channel, level), next() % 4 != 0; }
ABI int32_t s_guard(uint8_t* g) { return put("guard %s", where(g)), int32_t(next() % 3); }
ABI void s_guarded(uint8_t* g) { put("guarded %s", where(g)), *g = 1; }
ABI uint32_t s_line_id(const char* f) { return put("line id '%s'", f), uint32_t(next()); }
ABI void s_line(char* to, const char* f, ...) {
    va_list a;
    va_start(a, f), std::vsnprintf(to, 320, f, a), va_end(a);
    put("line '%s'", to);
}
ABI void s_say(uint32_t id, const char* line) { put("say %x '%s'", id, line); }
ABI void s_address(bdInetAddr* a, uint32_t ip) { put("address %x", ip), fill(a, sizeof *a), a->ip = ip; }
ABI void s_address_end(bdInetAddr* a) { put("end %s", where(a)), a->ip = 0xdeadbeef; }
ABI void s_address_copy(bdInetAddr* to, const bdInetAddr* from) { put("copy %s %s %llx", where(to), where(from), hash(from, sizeof *from)), *to = *from; }
ABI void* s_alloc(uint64_t n) {
    void* const p = g_blocks[g_block++ & 7];
    return put("alloc %llx %s", ull(n), where(p)), p;
}
ABI void s_free(void* p) { put("free %s", where(p)); }
ABI void s_name_drop(void** p) { put("drop %s", where(p)); }
ABI void s_limits(uint32_t* l) { put("limits"), fill(l, 32); }
ABI void s_limits_own(uint32_t* l) { put("limits %llx", hash(l, 32)), l[7] = uint32_t(next()); }
ABI bool s_setting(const char* name, char* to) { return put("setting '%s' %d", name, to[0]), next() % 2 != 0; }
ABI void s_check(bool good, const char* a, const char* b, const char* c, uint32_t line, const char* text, ...) { put("check %d '%s' '%s' '%s' %x '%s'", good, a, b, c, line, text); }
ABI uint32_t s_ip(const bdInetAddr* a) { return put("ip of %s", where(a)), a->ip + (next() % 4 ? 0 : uint32_t(next())); }
ABI void* s_stun() { return put("stun"), g_machine; }
ABI void s_stun_local(void* s, const LocalAddress* a) {
    put("stun local %d %x %x %llx", s == g_machine, a->ip, a->kind, hash(a, sizeof *a));
}
struct Calls { void* none; ABI void (*destroy)(void*); };
ABI void s_destroy(void* p) { put("destroy %s", where(p)); }
const Calls g_calls{nullptr, s_destroy};
ABI void s_transport(const Calls** t) { put("transport %s, %s", where(t), where(image_global<void*>(kTransport))), *t = &g_calls; }
ABI void* s_ends() { return put("ends %s", where(image_global<void*>(kTransport))), g_servers; }
ABI bool s_add(void* ends, void* f) { return put("add %d %s", ends == g_servers, where(f)), true; }
ABI uint8_t s_start(void* t, TransportConfig* c) {
    TransportConfig copy = *c;
    put("start %s local %s %u %u, servers %s %u %u", where(t), where(c->local.data), c->local.room, c->local.size, where(c->servers.data), c->servers.room, c->servers.size);
    copy.local.data = nullptr, copy.servers.data = nullptr;
    for (uint32_t i = 0; i < c->local.size; ++i) put("  local %llx", hash(&c->local.data[i], sizeof(bdInetAddr)));
    const uint8_t* const b = reinterpret_cast<const uint8_t*>(&copy);
    for (size_t i = 0; i < sizeof copy; i += 0x20) put("  +%zx %llx", i, hash(b + i, i + 0x20 < sizeof copy ? 0x20 : sizeof copy - i));
    return uint8_t(next());
}

const struct { uint32_t va; void* fn; } kPatches[] = {
    {0x1235f70, (void*)s_config}, {0x68540, (void*)s_machine}, {0x12aaf90, (void*)s_info}, {0x12ab900, (void*)s_pton}, {0xe4d70, (void*)s_logs},
    {0x12aa7d0, (void*)s_guard}, {0x12aa7e0, (void*)s_guarded}, {0xe4a10, (void*)s_line_id}, {0x1008290, (void*)s_line}, {0xe4aa0, (void*)s_say},
    {0x1225b00, (void*)s_address}, {0x1225ab0, (void*)s_address_end}, {0x1225b40, (void*)s_address_copy}, {0x1224590, (void*)s_alloc},
    {0x12245c0, (void*)s_free}, {0x12285a0, (void*)s_name_drop}, {0x9f880, (void*)s_limits}, {0x2e3a80, (void*)s_limits_own},
    {0x23fff0, (void*)s_setting}, {0x1240520, (void*)s_check}, {0x1225cd0, (void*)s_ip}, {0x2dfef0, (void*)s_stun}, {0x2e0300, (void*)s_stun_local},
    {0x12395f0, (void*)s_transport}, {0x1019d10, (void*)s_ends}, {0x1019da0, (void*)s_add}, {0x1236200, (void*)s_start}};

void run(uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 5;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear(), g_block = 0;
    g_online = next() % 4, g_answers = next() % 4, g_ip = uint32_t(next());
    fill(g_machine, sizeof g_machine), fill(g_local, sizeof g_local);
    fill(&image_global<uint8_t>(0x02686b70), 0x48);
    for (const uint64_t guard : {0x02686b90, 0x02686ba0, 0x02686bb0}) image_global<uint8_t>(guard) = uint8_t(next() % 2);
    image_global<void*>(kTransport) = next() % 2 ? nullptr : static_cast<void*>(&g_blocks[7]);
    put("= %x", reinterpret_cast<ABI uint8_t (*)()>(f)());
    put("transport %s globals %llx", where(image_global<void*>(kTransport)), hash(&image_global<uint8_t>(0x02686b70), 0x48));
}
}  // namespace

namespace d1 {
namespace pc {
bool network_on() { return put("network"), g_online && g_answers; }
uint32_t network_address() { return __builtin_bswap32(g_ip); }
}  // namespace pc
namespace engine::platform { ABI uint8_t demonware_start_enhanced(); }
}  // namespace d1

extern "C" {
uint32_t probe_patch(int i, uint64_t* fn) {
    if (i >= int(sizeof kPatches / sizeof *kPatches)) return 0;
    return *fn = reinterpret_cast<uint64_t>(kPatches[i].fn), kPatches[i].va;
}
int probe_case(uint64_t original, int side, uint64_t seed) {
    run(seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(seed, side ? (void*)demonware_start_enhanced : (void*)demonware_start);
    return g_first != g_log;
}
int probe_online() { return g_online && g_answers; }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
