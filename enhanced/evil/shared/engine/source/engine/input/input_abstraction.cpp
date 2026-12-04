// Enhanced input_abstraction_update (00926910), P0019: native keyboard and mouse.
//
// The faithful function drives player 0 from Bungie's fixed developer keys (engine key codes, read through the
// engine's keyboard device that nothing fills on the PS4), and only while the pad is idle. Here the keyboard
// and mouse are a device of their own: the bindings (bind_* in d1-native.cfg, read from native input by
// render::bound_input) set player 0's abstract buttons and move axes whenever any bound input is in use, and
// otherwise as the original when there is no pad or it is idle. Every other section is the faithful one
// (include/engine/input/input_abstraction_update.h). Mouse look stays the raw counts added at the end of
// player control (P0004); here the per-frame look deltas are zero, as in the original with no mouse.
#include <chrono>
#include <cstring>

#include "engine/input/input_abstraction_update.h"
#include "pc_frontend.h"

namespace d1 {
uint32_t hooks_injected_buttons();  // native/src/hooks.cpp: weapon keys pressing Triangle (pad bit 0x1000)
}

namespace d1::engine {

namespace {
using namespace input_abstraction;

// Player 0's abstract buttons and axes from the bindings. Like the original's keyboard section it sets the
// held time, down frames and analog value of all 21 buttons (not the frames before or the flags).
void update_from_bindings(const render::BoundInput& in) {
    InputAbstractionPlayer& pl = input_abstraction_player(0);
    pl.look_per_frame = 1;
    float* a = pl.axes;
    a[2] = 0.0f, a[4] = 0.0f;  // per-frame look (P0004 adds the mouse after player control)
    std::memset(pl.ramp_time, 0, sizeof(pl.ramp_time) + sizeof(pl.ramp_sign));
    a[3] = 0.0f, a[5] = 0.0f;
    a[6] = a[4], a[7] = a[5];
    a[0] = in.forward;  // +1 forward (the original's W minus S)
    a[1] = in.left;     // +1 left (A minus D)

    uint32_t slots = in.slots;
    if (hooks_injected_buttons() & 0x1000) slots |= 1u << 13;  // a weapon key's Triangle press (select_weapon)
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
            if (in.any || (hooks_injected_buttons() & 0x1000) || !connected || pad_idle()) update_from_bindings(in);
        } else if (!connected) {
            clear_inactive(p);
        }
    }
    game_function<D1_GAME_ABI void()>(0x000ad140)();
}
D1_ENHANCED(00926910, input_abstraction_update_enhanced);

}  // namespace d1::engine
