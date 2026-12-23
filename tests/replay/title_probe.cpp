// The probe for verify_title.py: engine/platform/title.cpp and the enhanced overrides (P0119).
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/title.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
using ull = unsigned long long;
constexpr struct { uint64_t va, size; } kState[] = {{0x02653a50, 0x800}, {0x02655260, 0xe0}, {0x018dc830, 0x160}};  // what it writes, and around
ull state() {
    uint64_t h = 14695981039346656037ull;
    for (const auto& s : kState)
        for (uint64_t i = 0; i < s.size; ++i) h = (h ^ image_global<uint8_t>(s.va + i)) * 0x100000001B3ull;
    return h;
}
int g_settings;
char g_texts[5][0x20];
bool g_there[5];
ABI void* s_settings() { return &g_settings; }
template <int I>
ABI const char* s_setting(void* s) { return put("setting %d %d", I, s == &g_settings), g_there[I] ? g_texts[I] : nullptr; }
ABI uint8_t s_age(void* s) { return put("age %d", s == &g_settings), uint8_t(next()); }
ABI void s_copy(char* to, const char* from, uint32_t room) {
    put("copy '%s' %x, %llx", from, room, state());
    std::strncat(to + (to[0] = 0), from, room - 1);
}
ABI void s_hex(const char* from, uint8_t* to, uint64_t room) {
    put("hex '%s' %llx, %llx", from, ull(room), state());
    for (uint64_t i = 0; i < room; i += 1 + next() % 3) to[i] = uint8_t(next());
}
ABI int32_t s_restriction(const uint8_t* r) {
    put("restriction");
    for (int i = 0; i < 0x18; ++i) put("  %x", r[i]);
    return next() % 2 ? 0 : int32_t(next());
}
ABI int32_t s_check() { return put("check"), next() % 4 ? int32_t(uint32_t(next())) : 0; }
ABI void s_report(int32_t error) { put("report %x", error); }
const struct { uint32_t va; void* fn; } kPatches[] = {
    {0x1de430, (void*)s_settings}, {0x1dd9f0, (void*)s_setting<0>}, {0x1dda50, (void*)s_setting<1>}, {0x1ddaf0, (void*)s_setting<2>}, {0x1ddb80, (void*)s_setting<3>},
    {0x1ddc00, (void*)s_setting<4>}, {0x1de330, (void*)s_age}, {0x65030, (void*)s_copy}, {0x8f080, (void*)s_hex}, {0x12ab760, (void*)s_restriction},
    {0x12ab6f0, (void*)s_check}, {0x8e8a0, (void*)s_report}, {0x12aa7c0, (void*)std::memcpy}, {0x12aa980, (void*)std::memset}};
void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    for (const auto& s : kState)
        for (uint64_t i = 0; i < s.size; ++i) image_global<uint8_t>(s.va + i) = uint8_t(next() >> 5);
    for (int i = 0; i < 5; ++i) {
        g_there[i] = next() % 3;
        std::snprintf(g_texts[i], sizeof g_texts[i], "text%d-%llu", i, ull(next() % 0x100000));
        if (next() % 4 == 0) g_texts[i][0] = 0;
    }
    put("state %llx", state());
    if (which == 0) put("= %d", reinterpret_cast<ABI bool (*)()>(f)());
    else reinterpret_cast<ABI void (*)()>(f)();
    put("state %llx", state());
}
}  // namespace

namespace d1::engine::platform {
ABI bool title_setup_enhanced();
ABI void platform_tick_enhanced();
}  // namespace d1::engine::platform

extern "C" {
uint32_t probe_patch(int i, uint64_t* fn) {
    if (i >= int(sizeof kPatches / sizeof *kPatches)) return 0;
    return *fn = reinterpret_cast<uint64_t>(kPatches[i].fn), kPatches[i].va;
}
int probe_case(uint64_t original, int which, int side, uint64_t seed) {
    static void* const ours[] = {(void*)title_setup, (void*)platform_tick, (void*)title_setup_enhanced, (void*)platform_tick_enhanced};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(which, seed, ours[which + 2 * side]);
    return g_first != g_log;
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
