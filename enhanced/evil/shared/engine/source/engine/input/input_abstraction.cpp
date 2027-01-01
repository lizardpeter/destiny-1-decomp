// Enhanced input_abstraction_update (00926910), P0019: native keyboard and mouse.
//
// The faithful function drives player 0 from Bungie's fixed developer keys (engine key codes, read through the
// engine's keyboard device that nothing fills on the PS4), and only while the pad is idle. Here the keyboard
// and mouse are a device of their own: the bindings (bind_* in d1-native.cfg, read from native input by
// render::bound_input) set player 0's abstract buttons and move axes whenever any bound input is in use, and
// otherwise as the original when there is no pad or it is idle. Every other section is the faithful one
// (include/engine/input/input_abstraction_update.h). Mouse look (P0020) is the engine's own per-frame look, as
// Bungie's keyboard section had it: the counts in radians become this frame's look deltas (axes 2 and 4, in
// units of the player's turn speeds), which player control (0091b500) turns back into the look action. The player's controls
// have theirs for every step of the world (control_steps.h, P0240); the frame's has no look.
#include <cmath>
#include <cstddef>
#include <cstring>

#include "button_pictures.h"
#include "control_steps.h"
#include "engine/input/input_abstraction_update.h"
#include "pc_frontend.h"

namespace d1::engine {

namespace {
using namespace input_abstraction;

// How long each button has been held, for one of the readers.
struct Held {
    int64_t since[kInputAbstractButtons];  // (microseconds)
    uint8_t frames[kInputAbstractButtons];
};

// Player 0's abstract buttons and axes from the bindings. Like the original's keyboard section it sets the
// held time, down frames and analog value of all 21 buttons (not the frames before or the flags).
void update_from_bindings(InputAbstractionPlayer& pl, const render::BoundInput& in, float yaw, float pitch, int64_t now, Held& held) {
    pl.look_per_frame = 1;
    float* a = pl.axes;
    a[2] = 0.0f, a[4] = 0.0f;
    if (yaw != 0.0f || pitch != 0.0f) {  // the look deltas in turn-speed units: player control multiplies by the same speeds (00928590)
        float speeds[2];
        game_function<D1_GAME_ABI void(uint32_t, float*)>(0x00928590)(0, speeds);
        if (speeds[0] > 0.0f) a[2] = yaw / speeds[0];
        if (speeds[1] > 0.0f) a[4] = pitch / speeds[1];
    }
    std::memset(pl.ramp_time, 0, sizeof(pl.ramp_time) + sizeof(pl.ramp_sign));
    a[3] = 0.0f, a[5] = 0.0f;
    a[6] = a[4], a[7] = a[5];
    // +1 forward (the original's W minus S), +1 left (A minus D). Two keys push no further than a stick can, to the edge of
    // its circle: with 1 and 1 the unit ran a third faster aslant than straight on (P0239).
    const float length = std::sqrt(in.forward * in.forward + in.left * in.left);
    const float most = length > 1.0f ? 1.0f / length : 1.0f;
    a[0] = in.forward * most;
    a[1] = in.left * most;

    const uint32_t slots = in.slots;
    // How long each button has been held (milliseconds, as the pad reports it) and for how many frames.
    for (int k = 0; k < kInputAbstractButtons; ++k) {
        InputAbstractButton& b = pl.buttons[k];
        const bool on = slots & (1u << k);
        if (on) {
            if (!held.frames[k]) held.since[k] = now;
            if (held.frames[k] != 0xff) ++held.frames[k];
            const int64_t ms = (now - held.since[k]) / 1000;
            b.held_time = uint16_t(ms < 0xffff ? ms : 0xffff);
        } else {
            held.frames[k] = 0;
            b.held_time = 0;
        }
        b.down_frames = held.frames[k];
        b.analog = on ? 1.0f : 0.0f;
    }
}
}  // namespace

namespace control_steps {
namespace {
bool g_keys;                // the keyboard and mouse are player 0's device
bool g_stepped = true;      // the controls ran since the last frame's input was read
bool g_ticked = true;       // the world took the last step's
int64_t g_until, g_from;    // what the last step, and the last frame, went up to
int64_t g_now;              // when this frame's input was read
Held g_held;

// One step's input, up to `until`, into `pl` (none: the input is nobody's, but what is held goes on being held).
void step(int64_t until, bool begins, bool frame_begins, InputAbstractionPlayer* pl) {
    render::BoundInput in;
    int32_t dx, dy;
    render::step_input(until, begins, in, dx, dy);
    float yaw, pitch;
    render::mouse_look(dx, dy, frame_begins, yaw, pitch);
    static InputAbstractionPlayer nobody;
    update_from_bindings(pl ? *pl : nobody, in, yaw, pitch, until, g_held);
    g_until = until;
}
}  // namespace

void frame(bool keys) {
    if (!g_stepped) step(g_now, true, true, nullptr), g_ticked = true;  // (a menu, a loading screen: the frame before's was nobody's)
    g_keys = keys, g_stepped = false;
    g_from = g_until, g_now = render::input_now();
}

Step::Step(int number, int count, bool ticks) : active_(g_keys) {
    g_stepped = true;
    // The frame's time in as many parts as it has steps; the last one goes up to this moment.
    const int64_t until = number + 1 >= count ? render::input_now() : g_from + (g_now - g_from) * (number + 1) / count;
    InputAbstractionPlayer& pl = input_abstraction_player(0);
    if (active_) before_ = pl;
    step(until, g_ticked, number == 0, active_ ? &pl : nullptr);
    g_ticked = ticks;
    if (active_) given_ = pl;
}

Step::~Step() {
    if (!active_) return;
    auto* const now = reinterpret_cast<uint8_t*>(&input_abstraction_player(0));
    const auto* const given = reinterpret_cast<const uint8_t*>(&given_);
    auto* const before = reinterpret_cast<uint8_t*>(&before_);
    for (size_t i = 0; i < offsetof(InputAbstractionPlayer, axes); ++i)
        if (now[i] != given[i]) before[i] = now[i];
    std::memcpy(now, before, sizeof before_);
}

int64_t until() { return g_until; }
}  // namespace control_steps

D1_GAME_ABI void input_abstraction_update_enhanced() {
    if (game_function<D1_GAME_ABI bool()>(0x00001f70)()) {
        for (int p = 0; p < kInputPlayers; ++p) game_function<D1_GAME_ABI void(int32_t)>(0x00926600)(p);
    }
    game_function<D1_GAME_ABI void()>(0x000ad120)();
    for (int p = 0; p < kInputPlayers; ++p) {
        std::memcpy(input_abstraction_player(p).settings_copy, &input_player_settings(p), 0x90);
        const bool connected = game_function<D1_GAME_ABI uint8_t*(int32_t)>(0x000ad490)(p) != nullptr;
        if (connected) update_from_pad(p);
        if (p == 0) {
            render::BoundInput in;
            render::bound_input(in);
            static Held held;
            const bool mouse = render::mouse_moved(), keys = in.any || mouse || !connected || pad_idle();
            if (keys) update_from_bindings(input_abstraction_player(0), in, 0.0f, 0.0f, render::input_now(), held);
            control_steps::frame(keys);
            button_pictures::frame();  // (P0241)
        } else if (!connected) {
            clear_inactive(p);
        }
    }
    game_function<D1_GAME_ABI void()>(0x000ad140)();
}
D1_ENHANCED(00926910, input_abstraction_update_enhanced);

}  // namespace d1::engine
