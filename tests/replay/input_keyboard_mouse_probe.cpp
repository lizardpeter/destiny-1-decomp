// The reconstruction side of verify_input_keyboard_mouse.py: src/.../engine/input/input_keyboard_mouse.cpp,
// called with the same arguments as the original.
#include <cstdint>

#include "engine/input/input_globals.h"

namespace d1::engine {
D1_GAME_ABI uint8_t input_key_down_frames(int32_t key);
D1_GAME_ABI uint16_t input_key_held_time(int32_t key);
D1_GAME_ABI InputMouseState* input_mouse_state();
D1_GAME_ABI uint8_t input_mouse_button_down_frames(int32_t button);
D1_GAME_ABI uint16_t input_mouse_button_held_time(int32_t button);
}  // namespace d1::engine

extern "C" {
uint32_t recon_key_down_frames(int32_t key) { return d1::engine::input_key_down_frames(key); }
uint32_t recon_key_held_time(int32_t key) { return d1::engine::input_key_held_time(key); }
uint64_t recon_mouse_state() { return reinterpret_cast<uint64_t>(d1::engine::input_mouse_state()); }
uint32_t recon_mouse_button_down_frames(int32_t b) { return d1::engine::input_mouse_button_down_frames(b); }
uint32_t recon_mouse_button_held_time(int32_t b) { return d1::engine::input_mouse_button_held_time(b); }
}
