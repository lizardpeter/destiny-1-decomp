// Reconstruction side of verify_input_preferences.py.
#include "engine/input/input_abstraction.h"

namespace d1::engine {
D1_GAME_ABI void input_abstraction_initialize();
D1_GAME_ABI void input_abstraction_dispose();
D1_GAME_ABI void input_abstraction_initialize_for_new_map();
D1_GAME_ABI void input_abstraction_dispose_from_old_map();
D1_GAME_ABI void input_abstraction_sticks_to_float(int32_t, const int16_t*, float*);
D1_GAME_ABI void input_abstraction_reset_player(uint32_t);
D1_GAME_ABI void* input_abstraction_copy_preferences(void*, int32_t);
D1_GAME_ABI InputAbstractionPlayer* input_abstraction_player_state(int32_t);
D1_GAME_ABI void input_abstraction_turn_speed(int32_t, float*);
D1_GAME_ABI uint8_t input_abstraction_button_frames(int32_t, uint32_t);
D1_GAME_ABI void input_abstraction_look_rate(const InputAbstractionPlayer*, const float*, uint8_t, float*, float);
}  // namespace d1::engine

extern "C" {
void recon_init() { d1::engine::input_abstraction_initialize(); }
void recon_dispose() { d1::engine::input_abstraction_dispose(); }
void recon_new_map() { d1::engine::input_abstraction_initialize_for_new_map(); }
void recon_old_map() { d1::engine::input_abstraction_dispose_from_old_map(); }
void recon_sticks(int32_t p, const int16_t* sticks, float* out) {
    d1::engine::input_abstraction_sticks_to_float(p, sticks, out);
}
void recon_reset(uint32_t p) { d1::engine::input_abstraction_reset_player(p); }
void* recon_copy(void* dest, int32_t p) { return d1::engine::input_abstraction_copy_preferences(dest, p); }
void* recon_state(int32_t p) { return d1::engine::input_abstraction_player_state(p); }
void recon_speed(int32_t p, float* out) { d1::engine::input_abstraction_turn_speed(p, out); }
uint8_t recon_frames(int32_t p, uint32_t i) { return d1::engine::input_abstraction_button_frames(p, i); }
void recon_look(const d1::engine::InputAbstractionPlayer* s, const float* speed, uint8_t alt, float* out, float dt) {
    d1::engine::input_abstraction_look_rate(s, speed, alt, out, dt);
}
}
