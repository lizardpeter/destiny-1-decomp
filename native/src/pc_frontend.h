#pragma once
#include <cstdint>

#include "pc_controller.h"

namespace d1::render {
// Native PC window and input services. No firmware types or GPU
// command builders cross this interface.

// The keyboard and mouse through the bindings (bind_* in d1-native.cfg), for one game input frame:
// the abstract buttons held (bit k for abstract button k, 0-20, as input_abstraction_update numbers
// them), the move axes (+1 forward, +1 left), and whether any bound input is in use. Read once per
// frame by the enhanced input_abstraction_update, for everything but the player's controls.
struct BoundInput {
    uint32_t slots;
    float forward, left;
    bool any;
};
void bound_input(BoundInput& out);
// The same for the player's controls, which go by the world's steps and not by frames (P0240): what came by `until` (now_us) and
// no step had yet, and the mouse's motion of that time (counts; none while a menu has the pointer). `begins`: the last call's step
// is over (input::HeldButton).
void step_input(int64_t until, bool begins, BoundInput& out, int32_t& dx, int32_t& dy);
int64_t input_now();  // the clock of `until`
// Which way the move keys and the arrow keys (the bindings of the d-pad's buttons) point in that input frame, each -1 to
// 1: for pages the console changes with the left stick. False when none is held.
bool direction_keys(float& right, float& up);

bool window_active();
// The window's game controller (SDL's game-controller mapping) for the PC controller device
// (native_controller.cpp): false, out untouched, when none is plugged in or there is no window. Only a
// real controller: the keyboard and mouse never become controller input (bound_input).
bool read_controller(controller::State& out);
// Its rumble (large and small motors) and light, 0..1, kept until changed.
void controller_feedback(float large, float small, float r, float g, float b);
// Mouse look for one step of the controls (hooks.cpp): raw counts (no OS acceleration) in radians (sensitivity on Destiny 2's
// scale: 0.0066 degrees per count at 1), +yaw turning left and +pitch as the game's look delta (mouse_invert flips it). In a
// frame's first step, none if the counts are stale (no frame took them for a second, e.g. a loading screen), and D1_MOUSE_TEST=dx,dy
// (headless) gives those counts while in the world.
void mouse_look(int32_t dx, int32_t dy, bool frame_begins, float& yaw, float& pitch);
bool mouse_moved();  // there is motion no step has had yet
// The look that motion would give, without taking it (the next step has it too): the camera's late look (P0083). False when
// there is none.
bool pending_mouse_look(float& yaw, float& pitch);
bool pending_mouse_motion(int32_t& dx, int32_t& dy);
// How the camera takes the motion of the last moment (late_latch in d1-native.cfg): not at all, as it is made (P0083), or
// also right before the frame goes to the GPU (P0147).
enum class LateLatch { Off, Camera, Gpu };
LateLatch late_latch();
// The usual time from a camera to its frame going to the GPU, seconds.
float latch_wait();
// The look one count of the mouse gives (radians), and all the counts there have been (wrapping).
void mouse_turn(float& yaw, float& pitch);
void mouse_totals(int32_t& x, int32_t& y);
// The exponent on the zoom slowdown for mouse look (mouse_zoom_scale; 1 = the game's own slowdown).
float mouse_zoom_exponent();
float mouse_ads_sensitivity();  // multiplies mouse look while zoomed (ads_sensitivity)
bool motion_blur();             // the motion_blur setting
float field_of_view();          // the fov setting in degrees as it is now (the settings panel changes it)
// The menu cursor as a mouse pointer (P0022), called by the enhanced menu cursor update each frame a menu
// cursor is on screen. While it keeps being called the mouse is released from look capture (the OS pointer
// hidden over the window, the game drawing its own cursor) and the mouse buttons select (left) and go back
// (right). cursor_x/y: the game cursor's position as a fraction of the screen, where the pointer starts when
// a menu opens. True, with the pointer's position as a fraction of the window in x/y, when the mouse moved
// since the last call.
bool menu_pointer(float cursor_x, float cursor_y, float& x, float& y);
// Frame pacing for the enhanced main loop (hooks.cpp): microseconds from one frame's start to the next's, 0
// for as fast as the renderer and display allow (the fps setting: 0 = unlimited, else 1 / fps).
int64_t frame_period_us();
// The weapon keys of this step: a weapon asked for by index (weapon_1..3: 0-2, the last one pressed), and
// steps to the next (+) or previous (-) weapon (next_weapon, prev_weapon; one per press or wheel notch).
struct WeaponRequest {
    int index = -1;
    int step = 0;
};
WeaponRequest weapon_keys();          // from the window's bindings, as step_input last read them
WeaponRequest take_weapon_request();  // those, or a test's (hooks.cpp); once per control program run
// Button prompts: true while the keyboard and mouse are the last input used (and prompts are
// not switched off), so the UI shows key names; prompt_label writes the name of the key bound
// to the action behind a DualShock 4 glyph character (U+E000..), e.g. u"E", returning its
// length, or 0 when nothing is bound.
bool keyboard_prompts();
int prompt_label(uint32_t glyph, char16_t* out, int max);
void run_window_loop();        // main thread; returns when the window is closed


} // namespace d1::render
