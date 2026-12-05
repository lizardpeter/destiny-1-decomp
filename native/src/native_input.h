// Native keyboard and mouse (docs/native-input.md). The keyboard and mouse never pass through the PS4 pad:
// producers write this state, and the game's abstract actions read it through the bindings
// (enhanced/.../input_abstraction.cpp).
//
// Producers: on Windows a raw-input thread of its own (WM_INPUT on a message-only window, keyboard and mouse,
// device counts with no acceleration); elsewhere the window's event loop (SDL relative mouse mode, which reads
// the X server's raw motion). Keys are SDL scancodes (positions, independent of the keyboard layout).
#pragma once
#include <cstdint>

namespace d1::input {

constexpr int kKeys = 512;         // SDL scancodes
constexpr int kMouseButtons = 6;   // 1-5: left, right, middle, back, forward

// ---- producers
void key_event(int scancode, bool down);
void mouse_button_event(int button, bool down);
void mouse_wheel(int notches);  // + up, - down
void mouse_motion(int64_t dx, int64_t dy);
void set_focus(bool focused, bool captured);  // input counts only while the window has focus (mouse: captured)

// Windows: start the raw-input thread. Fails (and the game stops with an error) if Windows refuses
// raw input registration: there is no fallback to cursor input.
bool start_raw_input();

// ---- consumers
// What a frame sees: keys and buttons down now, or pressed at all since the last sample (a tap shorter than
// a frame still counts once). Wheel notches since the last sample.
struct Sample {
    bool key[kKeys];
    bool mouse[kMouseButtons];
    int wheel_up, wheel_down;
    bool captured;
};
void sample(Sample& out);
// Mouse motion since the last call (device counts), and whether the mouse is captured.
bool take_mouse_motion(int64_t& dx, int64_t& dy);
// Drops the mouse motion not yet taken (the menu pointer took over the mouse, or gave it back).
void discard_motion();
// True while the keyboard and mouse were the last devices used (prompts, device choice).
bool keyboard_mouse_last();
void controller_used();

}  // namespace d1::input
