// The engine's keyboard and mouse device: what the rest of the engine reads (input_abstraction_update,
// debug cameras). The PS4 build has no producer for it (records/names.tsv); the file path is a proposal
// (docs/source-tree.md).
#include "engine/input/input_globals.h"

namespace d1::engine {

namespace {
// The larger of a left/right modifier pair (Bungie codes 0x69-0x6c).
template <class T, class Get>
T either(int key, Get get) {
    static constexpr int kPairs[4][2] = {{57, 68}, {69, 76}, {70, 74}, {71, 73}};  // shift, ctrl, win, alt
    const T left = get(kPairs[key - kInputKeyEitherShift][0]);
    const T right = get(kPairs[key - kInputKeyEitherShift][1]);
    return left > right ? left : right;
}
}  // namespace

// 000ad300: frames a key has been down (1 on the frame it went down), 0 while input is blocked.
// The key is not range-checked (B0002).
D1_GAME_ABI uint8_t input_key_down_frames(int32_t key) {
    InputGlobals& g = input_globals();
    if (g.blocked) return 0;
    if (unsigned(key - kInputKeyEitherShift) <= 3)
        return either<uint8_t>(key, [&](int k) { return g.keys[k].down_frames; });
    return g.keys[key].down_frames;
}
D1_FAITHFUL(000ad300, input_key_down_frames);

// 000ad3a0: how long a key has been held, 0 while input is blocked. Not range-checked (B0002).
D1_GAME_ABI uint16_t input_key_held_time(int32_t key) {
    InputGlobals& g = input_globals();
    if (g.blocked) return 0;
    if (unsigned(key - kInputKeyEitherShift) <= 3)
        return either<uint16_t>(key, [&](int k) { return g.keys[k].held_time; });
    return g.keys[key].held_time;
}
D1_FAITHFUL(000ad3a0, input_key_held_time);

// 000ad670: the mouse, or nothing when there is none; while input is blocked, a state that never moves.
D1_GAME_ABI InputMouseState* input_mouse_state() {
    InputGlobals& g = input_globals();
    if (!g.mouse_present) return nullptr;
    if (g.blocked) return &input_blocked_mouse();
    return &g.mouse;
}
D1_FAITHFUL(000ad670, input_mouse_state);

// 000ad6a0: frames a mouse button has been down, 0 while input is blocked. Not range-checked (B0002).
D1_GAME_ABI uint8_t input_mouse_button_down_frames(int32_t button) {
    InputGlobals& g = input_globals();
    if (g.blocked) return 0;
    return g.mouse_button_down_frames[button];
}
D1_FAITHFUL(000ad6a0, input_mouse_button_down_frames);

// 000ad6c0: how long a mouse button has been held, 0 while input is blocked. Not range-checked (B0002).
D1_GAME_ABI uint16_t input_mouse_button_held_time(int32_t button) {
    InputGlobals& g = input_globals();
    if (g.blocked) return 0;
    return g.mouse_button_held_time[button];
}
D1_FAITHFUL(000ad6c0, input_mouse_button_held_time);

}  // namespace d1::engine
