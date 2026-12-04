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
}  // namespace
namespace render {
void bound_input(BoundInput& out) { out = g_bound; }
}  // namespace render
uint32_t hooks_injected_buttons() { return g_injected; }
}  // namespace d1

extern "C" {
void probe_bound(uint32_t slots, float forward, float left, int any, uint32_t injected) {
    d1::g_bound = {slots, forward, left, any != 0};
    d1::g_injected = injected;
}
void recon_enhanced() { d1::engine::input_abstraction_update_enhanced(); }
}
