// The probe for verify_input_abstraction_enhanced.py: the enhanced input_abstraction_update (P0019) with the
// faithful sections, the same callee recorders as the faithful test, and the platform interfaces it reads
// (the bindings' bound input, the weapon keys) set by the test.
#include <utility>

#include "input_abstraction_probe.cpp"
#include "pc_frontend.h"
#include "../../enhanced/evil/shared/engine/source/engine/input/control_steps.h"

namespace d1 {
namespace engine {
D1_GAME_ABI void input_abstraction_update_enhanced();
}
namespace {
render::BoundInput g_bound;
bool g_mouse;
float g_yaw, g_pitch, g_speed[2];
}  // namespace
namespace button_pictures { void frame() {} }
namespace render {
void bound_input(BoundInput& out) { out = g_bound; }
bool mouse_moved() { return g_mouse; }
// The steps: what each is asked for, and what it gets (the buttons, moves and look set by the test).
int64_t g_now, g_until;
int g_reads, g_begins;
int64_t input_now() { return g_now; }
void step_input(int64_t until, bool begins, BoundInput& out, int32_t& dx, int32_t& dy) {
    ++g_reads, g_until = until, g_begins = begins, out = g_bound, dx = dy = g_mouse;
}
void mouse_look(int32_t dx, int32_t, bool, float& yaw, float& pitch) { yaw = dx ? g_yaw : 0.0f, pitch = dx ? g_pitch : 0.0f; }
}  // namespace render
// 00928590 (the player's turn speeds)
D1_GAME_ABI void turn_speeds(uint32_t, float* out) { out[0] = g_speed[0], out[1] = g_speed[1]; }
}  // namespace d1

extern "C" {
void probe_bound(uint32_t slots, float forward, float left, int any) {
    d1::g_bound = {slots, forward, left, any != 0};
}
void probe_mouse(int on, float yaw, float pitch, float s0, float s1) {
    d1::g_mouse = on != 0, d1::g_yaw = yaw, d1::g_pitch = pitch, d1::g_speed[0] = s0, d1::g_speed[1] = s1;
}
uint64_t probe_turn_speeds() { return uint64_t(&d1::turn_speeds); }
void probe_now(int64_t now) { d1::render::g_now = now; }
int probe_reads() { return std::exchange(d1::render::g_reads, 0); }
int64_t probe_until() { return d1::render::g_until; }
int probe_begins() { return d1::render::g_begins; }
// One step of the controls; `during` sees player 0's state in it, and may change it.
void probe_step(int number, int count, int ticks, void (*during)()) {
    d1::engine::control_steps::Step step(number, count, ticks != 0);
    during();
}
void recon_enhanced() { d1::engine::input_abstraction_update_enhanced(); }
}
