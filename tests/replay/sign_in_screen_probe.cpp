// The probe for verify_sign_in_screen.py: engine/platform/sign_in_screen.cpp and the enhanced override (P0105). Every
// call out is answered by a stand-in that logs it; the screen is compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/sign_in_screen.h"
#include "native_identity.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
alignas(16) uint8_t g_screen_bytes[0x60];
SignInScreen& g_screen = *reinterpret_cast<SignInScreen*>(g_screen_bytes);
uint32_t g_now;
bool g_online;

ABI int64_t s_clock() { return put("clock"), int64_t(0x500000000 + g_now); }
ABI int32_t s_user(int32_t* u) { return put("console: user"), below(6) ? (*u = 77, 0) : -1; }
ABI int32_t s_state(int32_t u, int32_t* s) { return put("console: state %d", u), *s = below(3) ? 2 : int32_t(below(4)), below(6) ? 0 : -1; }
ABI int32_t s_status(uint8_t* s) {
    put("console: status");
    for (int i = 0; i < 136; ++i) s[i] = uint8_t(next());
    s[4] = below(3) ? 0 : uint8_t(next()), s[5] = below(3) ? 0 : uint8_t(next());
    return below(6) ? 0 : -1;
}
ABI void s_message(const uint32_t* m, uint32_t a, uint32_t b, int32_t* answer) {
    put("console: offer %x %x %x %ld", *m, a & 0xff, b & 0xff, long(reinterpret_cast<uint8_t*>(answer) - g_screen_bytes));
}
ABI uint8_t s_open(uint32_t a, uint32_t b) { return put("console: open %x %x", a, b), below(2); }
ABI void s_again() { put("console: ask again"); }
ABI void s_event(uint32_t e) { put("event %x", e); }
ABI void s_failed(uint32_t group, uint32_t reason) { put("failed %x %x", group, reason); }

void run(uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    for (uint8_t& b : g_screen_bytes) b = uint8_t(next());
    g_screen.step = SignInStep(below(11));
    if (below(20) == 0) g_screen.step = SignInStep(-1);
    g_screen.asked_again = uint8_t(below(3));
    g_now = uint32_t(next());
    if (below(3)) g_screen.until = g_now + uint32_t(below(3)) - 1;
    g_online = below(2);
    image_global<uint32_t>(0x026cffa8) = 0x57e0c966;
    image_global<uint8_t>(0x026553a8) = uint8_t(below(2)), image_global<int64_t>(0x026553b0) = int64_t(0x300000000 + g_now);
    put("was %d until %u asked %d late %d", int(g_screen.step), g_screen.until - g_now, g_screen.asked_again, g_screen.until <= g_now);
    reinterpret_cast<ABI void (*)(void*)>(f)(&g_screen);
    uint64_t h = 1;
    for (size_t i = 0; i < sizeof g_screen_bytes; ++i)
        if (i < 0x44 || i >= 0x4c) h = (h ^ g_screen_bytes[i]) * 0x100000001B3ull;
    put("now %d until %u %llx", int(g_screen.step), g_screen.until - g_now, (unsigned long long)h);
}
}  // namespace

namespace d1 {
bool native_player_online() { return put("PC online %d", g_online), g_online; }
namespace engine::platform {
ABI void sign_in_wait_tick_enhanced(SignInScreen*);
}
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_clock, (void*)s_user, (void*)s_state, (void*)s_status, (void*)s_message, (void*)s_open,
                              (void*)s_again, (void*)s_event, (void*)s_failed};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(uint64_t original, uint64_t seed) {
    run(seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(seed, reinterpret_cast<void*>(sign_in_wait_tick));
    return g_first != g_log;
}
const char* probe_enhanced(uint64_t seed) { return run(seed, reinterpret_cast<void*>(sign_in_wait_tick_enhanced)), g_log.c_str(); }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
