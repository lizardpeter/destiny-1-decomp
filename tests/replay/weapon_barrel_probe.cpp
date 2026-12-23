// The probe for verify_weapon_barrel.py and verify_weapon_barrel_enhanced.py: the reconstruction, its enhanced
// override, and a recorder for every callee of 006feef0 and 007007c0. Recorders log their calls (floats as bits)
// and return what the case set.
#include <cstdint>
#include <cstring>

#include "omaha/weapons/weapon_barrel.h"

namespace d1::omaha {
D1_GAME_ABI bool weapon_barrel_can_fire_enhanced(WeaponBarrel* barrel, uint8_t* can_stop, uint8_t* over);
D1_GAME_ABI void weapon_barrel_recovery_ticks_enhanced(WeaponBarrel* barrel, int32_t* all, int32_t* first_part);
}

using d1::omaha::WeaponBarrel;

namespace {
uint64_t g_log[64];
uint32_t g_log_n;
struct Case {  // (verify_weapon_barrel.py's Case)
    float rate;
    int32_t ticks_per_second, now, user, no_wait, tick_rate;
} g_case;
alignas(64) uint8_t g_mem[0x3000];
uint8_t* const g_table = g_mem + 0x2000;
uint8_t* g_table_ptr = g_table;

void log(uint64_t a, uint64_t b) { if (g_log_n < 62) g_log[g_log_n++] = a, g_log[g_log_n++] = b; }
uint64_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

#define R D1_GAME_ABI
R float r700480(void* b) { log(1, uint64_t(b)); return g_case.rate; }
R int32_t r591bf0() { log(2, 0); return g_case.ticks_per_second; }
R int32_t r5916f0() { log(3, 0); return g_case.now; }
R uint64_t r7068d0(void* b) { log(4, uint64_t(b)); return 0x1234567800ull; }
R uint32_t r6f8400(uint64_t w) { log(5, w); return 0xabcdef00u | uint32_t(g_case.no_wait); }  // (upper bits garbage)
R int32_t r6f7a70(uint64_t w) { log(6, w); return g_case.user; }
R float r591c60(float s) { log(7, bits(s)); return float(g_case.ticks_per_second) * s; }
R const int32_t* r9067e0() { return &g_case.tick_rate; }  // (not logged: only the enhanced functions ask)
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r700480, (const void*)&r591bf0, (const void*)&r5916f0, (const void*)&r7068d0,
                         (const void*)&r6f8400, (const void*)&r6f7a70, (const void*)&r591c60, (const void*)&r9067e0};
    return uint64_t(fns[i]);
}
void* probe_mem() { return g_mem; }
void* probe_table_ptr() { return &g_table_ptr; }
void probe_case(const Case* c) { g_case = *c, g_log_n = 0; }
uint32_t probe_log(uint64_t* out) { std::memcpy(out, g_log, g_log_n * 8); return g_log_n; }
uint32_t can_fire(int enhanced, void* b, uint8_t* stop, uint8_t* over) {
    auto* barrel = static_cast<WeaponBarrel*>(b);
    return enhanced ? d1::omaha::weapon_barrel_can_fire_enhanced(barrel, stop, over)
                    : d1::omaha::weapon_barrel_can_fire(barrel, stop, over);
}
void recovery(int enhanced, void* b, int32_t* all, int32_t* first) {
    auto* barrel = static_cast<WeaponBarrel*>(b);
    if (enhanced) d1::omaha::weapon_barrel_recovery_ticks_enhanced(barrel, all, first);
    else d1::omaha::weapon_barrel_recovery_ticks(barrel, all, first);
}
}
