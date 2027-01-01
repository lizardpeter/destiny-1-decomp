// The probe for verify_player_control_player_enhanced.py: the enhanced player_control_update_player (P0020) with
// the faithful sections and the faithful test's callee recorders, and the mouse zoom exponent set by the test.
#include "player_control_player_probe.cpp"
#include "pc_frontend.h"
#include "../../enhanced/evil/shared/engine/source/omaha/player_control/late_look.h"

namespace d1 {
namespace omaha {
D1_GAME_ABI void player_control_update_player_enhanced(float dt, float f2, int32_t slot, uint32_t player,
                                                       engine::InputAbstractionPlayer* state, uint8_t* control,
                                                       float* action);
}
namespace {
float g_exponent = 1.0f, g_ads = 1.0f;
}
namespace render {
float mouse_zoom_exponent() { return g_exponent; }
float mouse_ads_sensitivity() { return g_ads; }
float field_of_view() { return 72.0f; }
int64_t input_now() { return 1; }
bool pending_mouse_look(float&, float&) { return false; }
void mouse_totals(int32_t& x, int32_t& y) { x = y = 0; }
void mouse_turn(float& yaw, float& pitch) { yaw = pitch = 0; }
LateLatch late_latch() { return LateLatch::Off; }
float latch_wait() { return 0.02f; }
}  // namespace render
}  // namespace d1

namespace d1::engine::control_steps { int64_t until() { return 0; } }
extern "C" {
void probe_exponent(float e) { d1::g_exponent = e; }
void probe_own_rates(int on) { g_own_rates = on != 0; }
void probe_shown(float yaw, float pitch, float scale) {
    d1::omaha::late_look::set_shown({{yaw, pitch}, {scale, scale}});
}
void probe_ads(float a) { d1::g_ads = a; }
// The original with its aim friction made neutral (scales 0: the rates are kept as they are).
void probe_no_friction() { std::memset(g_tuning + 0x1c0, 0, 8); }
// What the zoom recorders return for this case: 00bd3a50's yaw and pitch factors, 00bd3740's magnification.
void probe_zoom_values(float* out) { out[0] = rf(22, 0, 0, 0.2f, 1.0f), out[1] = rf(23, 0, 0, 0.2f, 1.0f), out[2] = rf(24, 0, 0, 0.5f, 3.0f); }
void recon_enhanced(float dt, float f2, int32_t slot, uint32_t player, void* state, uint8_t* control, float* action) {
    d1::omaha::player_control_update_player_enhanced(dt, f2, slot, player,
                                                     static_cast<d1::engine::InputAbstractionPlayer*>(state), control, action);
}
}
