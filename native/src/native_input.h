// Native keyboard and mouse (docs/native-input.md). The keyboard and mouse never pass through the PS4 pad:
// producers write this state, and the game's abstract actions read it through the bindings
// (enhanced/.../input_abstraction.cpp).
//
// Producers: on Windows a raw-input thread of its own (buffered WM_INPUT on a message-only window, keyboard and
// mouse, device counts with no acceleration, at any polling rate); elsewhere the window's event loop (SDL relative mouse mode, which reads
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

// A wheel's movement in Windows units (120 a notch) as whole notches; the rest is kept for the next.
struct WheelSteps {
    int rest = 0;
    int add(int delta);
};
// A device that reports positions (0-65535 across width x height pixels) as motion in whole pixels; fractions
// are kept. False when it hasn't moved a pixel yet.
struct AbsolutePointer {
    bool known = false;
    double lx = 0, ly = 0, fx = 0, fy = 0;
    bool move(int32_t x, int32_t y, int width, int height, int64_t& dx, int64_t& dy);
};

// Windows: start the raw-input thread. Fails (and the game stops with an error) if Windows refuses
// raw input registration: there is no fallback to cursor input.
bool start_raw_input();

// ---- consumers
// What a frame sees: keys and buttons down now, or pressed at all since the last sample (a tap shorter than
// a frame still counts once). Wheel notches since the last sample.
struct Sample {
    bool key[kKeys];
    bool mouse[kMouseButtons];
    uint8_t key_presses[kKeys];  // presses since the last sample (a key let go and pressed again within a frame)
    uint8_t mouse_presses[kMouseButtons];
    int wheel_up, wheel_down;
    bool captured;
};
void sample(Sample& out);
// Everything reported, in order and with its time, for a reader that goes by steps of its own: the player's controls, once for
// every step of the world (P0240). What came by then (now_us's clock) and was not read yet: the keys as in a sample, the mouse's motion.
struct Step {
    Sample keys;
    int64_t dx, dy;
};
int64_t now_us();
void read_until(int64_t us, Step& out);

// A button held by keys, as steps see it. Every press is a press of its own: the button is down in some step and up in the one
// before, if need be a step late (a key let go and pressed again within a step). `begins`: a step begins; further calls for
// the same one (frames between two of the world's steps, which takes what it was given since joined) never take a press back.
struct HeldButton {
    bool on = false, before = false;
    uint8_t owed = 0;
    bool step(bool down, int presses, bool begins = true) {
        if (begins) before = on, on = false;
        owed = uint8_t(owed + presses < 8 ? owed + presses : 8);
        if (on) return true;
        if (!owed) return on = down;
        if (before) return false;
        --owed;
        return on = true;
    }
};
// Motion reports from the mouse so far.
uint64_t mouse_reports();
// The mouse's motion no step has read yet, left where it is. False when there is none or the mouse isn't captured.
bool pending_mouse_motion(int64_t& dx, int64_t& dy);
// All motion reported so far (device counts, wrapping).
void mouse_totals(int32_t& x, int32_t& y);
// Drops the mouse motion not yet read (the menu pointer took over the mouse, or gave it back).
void discard_motion();
// True while the keyboard and mouse were the last devices used (prompts, device choice).
bool keyboard_mouse_last();
void controller_used();

}  // namespace d1::input
