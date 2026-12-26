// Input startup, pad polling and update ownership. Proposed file and names (records/names.tsv).
#include <cstring>

#include "engine/input/gamepad.h"
#include "engine/input/input_globals.h"

namespace d1::engine {
namespace {
// The last eight bytes of InputGlobals::unknown_948 include the id allocated for "keyboard buffer".
struct InputTail {
    uint8_t unknown_948[0xd28 - 0x948];
    uint32_t keyboard_buffer;
    uint8_t unknown_d2c[4];
};
static_assert(sizeof(InputTail) == sizeof(InputGlobals::unknown_948));
static_assert(offsetof(InputGlobals, unknown_948) + offsetof(InputTail, keyboard_buffer) == 0xd28);
InputTail& input_tail() {
    return image_global<InputTail>(kInputGlobalsVa + offsetof(InputGlobals, unknown_948));
}

// The first fourteen bytes are filled by the caller. The final two are padding.
struct BufferDescription {
    const char* name;
    uint32_t field_08;
    uint8_t field_0c, field_0d;
};
static_assert(offsetof(BufferDescription, field_08) == 8 && offsetof(BufferDescription, field_0d) == 13);
static_assert(sizeof(BufferDescription) == 16);

uint64_t thread_id() { return game_function<D1_GAME_ABI uint64_t()>(0x000f7c30)(); }
}  // namespace

D1_GAME_ABI bool input_globals_init() {
    auto& g = input_globals();
    std::memset(&g, 0, sizeof(g));
    g.initialized = 1;
    const BufferDescription desc{&image_global<char>(0x016136ad), 0, 0, 0};
    input_tail().keyboard_buffer = game_function<D1_GAME_ABI uint32_t(const BufferDescription*)>(0x000f2bb0)(&desc);
    game_function<D1_GAME_ABI void()>(0x000f6550)();
    game_function<D1_GAME_ABI void()>(0x000ada40)();  // gamepad_open
    game_function<D1_GAME_ABI void(int32_t)>(0x000acf80)(1);  // first input_update
    return g.initialized != 0;
}
D1_FAITHFUL(000acef0, input_globals_init);

D1_GAME_ABI void input_globals_dispose() {
    if (input_globals().initialized) game_function<D1_GAME_ABI void()>(0x000adbd0)();  // gamepad_close
}
D1_FAITHFUL(000ad100, input_globals_dispose);

D1_GAME_ABI void input_keyboard_buffer_link(uint64_t handle) {
    game_function<D1_GAME_ABI void(uint64_t, uint32_t)>(0x000f4a60)(handle, input_tail().keyboard_buffer);
}
D1_FAITHFUL(000ad110, input_keyboard_buffer_link);

// Like input_update (B0003), one attempt and no wait. input_abstraction_update ignores the result.
D1_GAME_ABI uint32_t input_take_update() {
    const auto id = uint32_t(thread_id());
    uint32_t expected = 0;
    __atomic_compare_exchange_n(&input_globals().update_owner, &expected, id, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return expected;
}
D1_FAITHFUL(000ad120, input_take_update);

D1_GAME_ABI uint64_t input_release_update() {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    const auto id = thread_id();
    uint32_t expected = uint32_t(id);
    if (__atomic_compare_exchange_n(&input_globals().update_owner, &expected, 0u, false,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return id;
    return expected;
}
D1_FAITHFUL(000ad140, input_release_update);

D1_GAME_ABI bool input_update_owned() {
    const auto id = uint32_t(thread_id());
    return __atomic_load_n(&input_globals().update_owner, __ATOMIC_RELAXED) == id;
}
D1_FAITHFUL(000ad830, input_update_owned);

D1_GAME_ABI void input_clear_vibration() {
    static_assert(offsetof(InputPadBuffer, unknown_000) == 0);
    static_assert(offsetof(InputPadBuffer, unknown_310) == 0x310 && sizeof(GamepadMotors) == 16);
    auto& g = input_globals();
    for (int slot = 0; slot < 4; ++slot) {
        auto& b = g.buffers[g.buffer_index];
        if (b.unknown_000[slot]) std::memset(b.unknown_310 + slot * sizeof(GamepadMotors), 0, sizeof(GamepadMotors));
    }
    // Submit the updated motors with stop = false, including when all four slots were absent.
    auto& b = g.buffers[g.buffer_index];
    using Vibration = D1_GAME_ABI void(bool, int32_t, uint64_t, const GamepadMotors*);
    game_function<Vibration>(0x000ae260)(false, 4, reinterpret_cast<uint64_t>(&b),
                                         reinterpret_cast<const GamepadMotors*>(b.unknown_310));
}
D1_FAITHFUL(000ad4e0, input_clear_vibration);

D1_GAME_ABI void gamepad_poll_all(int32_t ms, int32_t count, uint8_t* connected, GamepadState* states) {
    using Poll = D1_GAME_ABI bool(uint32_t, int32_t, GamepadState*);
    for (int32_t i = 0; i < count; ++i) {
        connected[i] = game_function<Poll>(0x000ae0c0)(uint32_t(i), ms, &states[i]);
    }
}
D1_FAITHFUL(000ae1e0, gamepad_poll_all);

}  // namespace d1::engine
