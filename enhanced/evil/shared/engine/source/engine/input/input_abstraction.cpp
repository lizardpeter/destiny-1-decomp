// Enhanced input_abstraction_update (00926910), P0019: native keyboard and mouse.
//
// The faithful function drives player 0 from Bungie's fixed developer keys (engine key codes, read through the
// engine's keyboard device that nothing fills on the PS4), and only while the pad is idle. Here the keyboard
// and mouse are a device of their own: the bindings (bind_* in d1-native.cfg, read from native input by
// render::bound_input) set player 0's abstract buttons and move axes whenever any bound input is in use, and
// otherwise as the original when there is no pad or it is idle. Every other section is the faithful one
// (include/engine/input/input_abstraction_update.h). Mouse look (P0020) is the engine's own per-frame look, as
// Bungie's keyboard section had it: the counts in radians become this frame's look deltas (axes 2 and 4, in
// units of the player's turn speeds), which player control (0091b500) turns back into the look action.
#include <chrono>
#include <cmath>
#include <cstring>

#include "engine/input/input_abstraction_update.h"
#include "pc_frontend.h"

namespace d1::engine {

namespace {
using namespace input_abstraction;

// Player 0's abstract buttons and axes from the bindings. Like the original's keyboard section it sets the
// held time, down frames and analog value of all 21 buttons (not the frames before or the flags).
void update_from_bindings(const render::BoundInput& in, bool mouse, float yaw, float pitch) {
    InputAbstractionPlayer& pl = input_abstraction_player(0);
    pl.look_per_frame = 1;
    float* a = pl.axes;
    a[2] = 0.0f, a[4] = 0.0f;
    if (mouse) {  // the look deltas in turn-speed units: player control multiplies by the same speeds (00928590)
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
    using clock = std::chrono::steady_clock;
    static clock::time_point since[kInputAbstractButtons];
    static uint8_t frames[kInputAbstractButtons];
    const auto now = clock::now();
    for (int k = 0; k < kInputAbstractButtons; ++k) {
        InputAbstractButton& b = pl.buttons[k];
        const bool on = slots & (1u << k);
        if (on) {
            if (!frames[k]) since[k] = now;
            if (frames[k] != 0xff) ++frames[k];
            const int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - since[k]).count();
            b.held_time = uint16_t(ms < 0xffff ? ms : 0xffff);
        } else {
            frames[k] = 0;
            b.held_time = 0;
        }
        b.down_frames = frames[k];
        b.analog = on ? 1.0f : 0.0f;
    }
}
}  // namespace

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
            float yaw = 0.0f, pitch = 0.0f;
            const bool mouse = render::mouse_look(yaw, pitch);
            if (in.any || mouse || !connected || pad_idle())
                update_from_bindings(in, mouse, yaw, pitch);
        } else if (!connected) {
            clear_inactive(p);
        }
    }
    game_function<D1_GAME_ABI void()>(0x000ad140)();
}
D1_ENHANCED(00926910, input_abstraction_update_enhanced);

}  // namespace d1::engine
