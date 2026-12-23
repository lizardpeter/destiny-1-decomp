// The probe for verify_melee_recover_action.py: the reconstruction, its enhanced override, and a recorder for every
// callee of 00382d40. Recorders log their calls and return what the case set.
#include <cstdint>
#include <cstring>

#include "omaha/animation/melee_recover_action.h"

namespace d1::omaha {
D1_GAME_ABI bool melee_recover_update_enhanced(void* self, void* context, MeleeRecover* action);
}

namespace {
uint64_t g_log[64];
uint32_t g_log_n;
float g_seconds;
int32_t g_left, g_give_way, g_tick_rate;

void log(uint64_t v) { if (g_log_n < 64) g_log[g_log_n++] = v; }
uint64_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
#define R D1_GAME_ABI
R float r3b5060(void* c) { log(1), log(uint64_t(c)); return g_seconds; }
R void* r57f80(void* c) { log(2), log(uint64_t(c)); return static_cast<char*>(c) + 8; }
R int32_t r67b520(float s, void* u, void* d, uint8_t*) { log(3), log(bits(s)), log(uint64_t(u)), log(uint64_t(d)); return g_left; }
R bool r67df30(void* u) { log(4), log(uint64_t(u)); return g_give_way; }
R void r6294d0(void* p) { log(5), log(uint64_t(p)); }
R void r6274e0(void* p, int32_t n) { log(6), log(uint64_t(p)), log(uint32_t(n)); }
R void r67e2e0(float s, void* u, void* a, void* b) { log(7), log(bits(s)), log(uint64_t(u)), log(uint64_t(a)), log(uint64_t(b)); }
R void r3b5130(float f, void* c) { log(8), log(bits(f)), log(uint64_t(c)); }
R const int32_t* r9067e0() { return &g_tick_rate; }  // (not logged: only the enhanced function asks)
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r3b5060, (const void*)&r57f80, (const void*)&r67b520, (const void*)&r67df30,
                         (const void*)&r6294d0, (const void*)&r6274e0, (const void*)&r67e2e0, (const void*)&r3b5130,
                         (const void*)&r9067e0};
    return uint64_t(fns[i]);
}
void probe_case(float seconds, int32_t left, int32_t give_way, int32_t tick_rate) {
    g_seconds = seconds, g_left = left, g_give_way = give_way, g_tick_rate = tick_rate, g_log_n = 0;
}
uint32_t probe_log(uint64_t* out) { std::memcpy(out, g_log, g_log_n * 8); return g_log_n; }
uint32_t recon(int enhanced, void* context, void* action) {
    auto* a = static_cast<d1::omaha::MeleeRecover*>(action);
    return enhanced ? d1::omaha::melee_recover_update_enhanced(nullptr, context, a) : d1::omaha::melee_recover_update(nullptr, context, a);
}
}
