// The probe for verify_input_abstraction_enhanced.py: the enhanced input_abstraction_update (P0019) with the
// faithful sections, the same callee recorders as the faithful test, and the platform interfaces it reads
// (the bindings' bound input, the weapon keys) set by the test.
#include "input_abstraction_probe.cpp"
#include "pc_frontend.h"

namespace d1 {
namespace engine {
D1_GAME_ABI void input_abstraction_update_enhanced();
}
namespace {
render::BoundInput g_bound;
uint32_t g_injected;
bool g_mouse;
float g_yaw, g_pitch, g_speed[2];
}  // namespace
namespace render {
void bound_input(BoundInput& out) { out = g_bound; }
bool mouse_look(float& yaw, float& pitch) {
    if (!g_mouse) return false;
    yaw = g_yaw, pitch = g_pitch;
    return true;
}
}  // namespace render
// 00928590 (the player's turn speeds)
D1_GAME_ABI void turn_speeds(uint32_t, float* out) { out[0] = g_speed[0], out[1] = g_speed[1]; }
uint32_t hooks_injected_buttons() { return g_injected; }
}  // namespace d1

extern "C" {
void probe_bound(uint32_t slots, float forward, float left, int any, uint32_t injected) {
    d1::g_bound = {slots, forward, left, any != 0};
    d1::g_injected = injected;
}
void probe_mouse(int on, float yaw, float pitch, float s0, float s1) {
    d1::g_mouse = on != 0, d1::g_yaw = yaw, d1::g_pitch = pitch, d1::g_speed[0] = s0, d1::g_speed[1] = s1;
}
uint64_t probe_turn_speeds() { return uint64_t(&d1::turn_speeds); }
void recon_enhanced() { d1::engine::input_abstraction_update_enhanced(); }
}
