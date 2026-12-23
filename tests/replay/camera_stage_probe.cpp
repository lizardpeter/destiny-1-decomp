// The probe for verify_camera_stage.py: the reconstruction, its enhanced override, and a recorder for every callee
// of 004cca40. Recorders log their calls and return what the case set.
#include <cstdint>
#include <cstring>

#include "omaha/camera/camera_stage.h"

namespace d1::omaha {
D1_GAME_ABI void cameras_update_enhanced(float frame_seconds);
}

namespace {
uint64_t g_log[64];
uint32_t g_log_n;
float g_tick;
int32_t g_active;
uint8_t* g_state;
uint32_t g_after;  // the state the observers leave

void log(uint64_t v) { if (g_log_n < 64) g_log[g_log_n++] = v; }
uint64_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
#define R D1_GAME_ABI
R float r591b80() { return g_tick; }  // (not logged: the enhanced function asks only when a frame has no length)
R void r8e3290(float s) { log(1), log(bits(s)), log(g_state[0]); }
R void r8efab0(float s) { log(2), log(bits(s)); std::memcpy(g_state, &g_after, 3); }
R void* r3ccc70() { log(3); return g_state + 0x100; }
R uint32_t r3cd750(void* e, const uint32_t* n) { log(4), log(uint64_t(e)), log(*n); return 0xabcd00u | uint32_t(g_active); }
R void r3cd7b0(void* e, const uint32_t* n) { log(5), log(uint64_t(e)), log(*n), log(g_state[1]); }
R void r3cd580(float f, void* e, const uint32_t* n, void* w) { log(6), log(bits(f)), log(uint64_t(e)), log(*n), log(uint64_t(w)); }
R void r3cd400(float f, void* e, const uint32_t* n, void* w) { log(7), log(bits(f)), log(uint64_t(e)), log(*n), log(uint64_t(w)); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r591b80, (const void*)&r8e3290, (const void*)&r8efab0, (const void*)&r3ccc70,
                         (const void*)&r3cd750, (const void*)&r3cd7b0, (const void*)&r3cd580, (const void*)&r3cd400};
    return uint64_t(fns[i]);
}
void probe_case(float tick, int32_t active, uint8_t* state, uint32_t after) {
    g_tick = tick, g_active = active, g_state = state, g_after = after, g_log_n = 0;
}
uint32_t probe_log(uint64_t* out) { std::memcpy(out, g_log, g_log_n * 8); return g_log_n; }
void recon(int enhanced, float seconds) {
    if (enhanced) d1::omaha::cameras_update_enhanced(seconds);
    else d1::omaha::cameras_update(seconds);
}
}
