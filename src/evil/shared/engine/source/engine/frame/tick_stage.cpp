// tick_begin_stage (0074bb00) and tick_end_stage (0074ce50), include/engine/frame/tick_stage.h. Verified by
// tests/replay/verify_tick_stage.py.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/frame/tick_stage.h"

#include <initializer_list>

#include "engine/frame/frame_time.h"

namespace d1::engine {
namespace {

template <class R = void, class... A>
R call(uint64_t va, A... a) {
    return game_function<D1_GAME_ABI R(A...)>(va)(a...);
}
bool rendering() { return call<bool>(0x007e9a10); }

// The stand-in for the simulation's work of the tick: its state's address and flags.
constexpr uint64_t kTick = 0x026c70e0, kTickInput = 0x026c8df0;
uint32_t& tick_flags() { return image_global<uint32_t>(kTick + 4); }

void run_tick_end(float effect_seconds, bool menu_objects) {
    call(0x00917990);
    call(0x00326f80, 0);
    call(0x00331aa0);
    call(0x00326f80, 0);
    for (const uint64_t va : {0x002e36f0, 0x0022a1a0, 0x002140f0, 0x00215750, 0x00907ed0, 0x00916ae0, 0x002141b0,
                              0x00294300, 0x002fc4c0, 0x00331ab0, 0x0032a6f0, 0x0032ead0, 0x003279d0, 0x008e3350,
                              0x005a4670, 0x00542860})
        call(va);
    call(0x00917670, &image_global<uint8_t>(kTick));
    call(0x00907220);
    if (rendering()) {
        call(0x007ce920, effect_seconds);
        call(0x0085dde0);
        call(0x007d8c30, effect_seconds);
        call(0x00873f50, effect_seconds);
        call(0x005d6e30);
    }
    call(0x00232bb0);
    call(0x00326f80, 0);
    for (const uint64_t va : {0x008fe9a0, 0x008ef5a0, 0x006404c0}) call(va);
    if (menu_objects) call(0x00acd6e0);  // the 3D objects in menus: who asked to be drawn is, the rest are taken out
    if (rendering()) call(0x008819c0, effect_seconds);  // particles
}

// The "game_tick" event's id, made once (a function's static, with the game's own guard).
int32_t game_tick_event() {
    int32_t& event = image_global<int32_t>(0x026c8e18);
    uint64_t& guard = image_global<uint64_t>(0x026c8e20);
    if (!uint8_t(__atomic_load_n(&guard, __ATOMIC_ACQUIRE)) && call<int32_t>(0x012aa7d0, &guard)) {
        event = call<int32_t>(0x00241890, &image_global<const char>(0x01649e73));
        call(0x012aa7e0, &guard);
    }
    return event;
}


// A tick, once it has its input.
void simulate() {
    uint64_t section;
    call(0x00327c40, &section, 1, 0);
    call(0x00b9fd60, &image_global<uint8_t>(kTick));
    call(0x00326f80, 0);
    call(0x00327e50, &section);
    call(0x00b9fdd0, &image_global<uint8_t>(kTick));
    call(0x00b9fe40, &image_global<uint8_t>(kTick));
}
bool has_input() { return tick_flags() & 0x10; }

// A world that stands still (paused, at no speed, or stopped) still takes what waits in its two queues.
void still_world() {
    if (!call<bool>(0x00591b30)) {
        const float speed = call<float>(0x00591b60);
        if (speed != 0.0f && !call<bool>(0x00592080)) return;  // (not a number: on)
    }
    void* const one = call<void*>(0x003006b0, 1);
    void* const zero = call<void*>(0x003006b0, 0);
    if (call<int32_t>(0x002ff6c0, one) <= 0 && call<int32_t>(0x002ff6c0, zero) <= 0) return;
    call(0x00232b30, call<int32_t>(0x000fc4e0), 1);
    call(0x00b9fc40, 0, &image_global<uint8_t>(kTick), &image_global<uint8_t>(kTickInput));
    tick_flags() |= 0x10;
    call(0x00232b50);
    call(0x00b9fca0, &image_global<uint8_t>(kTick), &image_global<uint8_t>(kTickInput));
    simulate();
}

// A world that follows another's (00906f70) runs the ticks it is behind.
void catch_up() {
    int32_t ticks = 0;
    const uint8_t* const world = call<const uint8_t*>(0x00b9f380);
    call(0x00bb67d0, world, &ticks);
    const auto at = [&](int o) { return *reinterpret_cast<const int32_t*>(world + o); };
    if (at(8) == 1 && at(0x44) != 0) return;
    while (ticks > 0) {
        call(0x00ba0060, &image_global<uint8_t>(kTick), &image_global<uint8_t>(kTickInput));
        if (!has_input() || !call<bool>(0x00ba00e0, &image_global<uint8_t>(kTick))) return;
        --ticks;
        call(0x00ba00c0, &image_global<uint8_t>(kTick));
        call(0x00b9fca0, &image_global<uint8_t>(kTick), &image_global<uint8_t>(kTickInput));
        simulate();
    }
}

}  // namespace

void tick_begin_stage_with(void (*further_pass)()) {
    call(0x00510e40);
    ++*timeslice();
    FrameTime& time = (&image_global<FrameTime>(0x026c6fd8))[int64_t(image_global<int32_t>(0x026c7048))];
    *reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(&time) + 0x20) = call<uint64_t>(0x00068e80);  // sceKernelReadTsc
    uint64_t scope;
    call(0x00592650, &scope);
    call(0x00242de0, 1, 2);
    if (rendering()) call(0x008823d0);
    if (time.first_pass) {
        uint64_t section;
        call(0x00327c40, &section, 0, 0);
        call(0x00929a00);
        call(0x000ad120);
        call(0x009298c0);  // the input, and what goes by it
        call(0x000ad140);
        call(0x00ae8710);
        call(0x00ae3a40);
        call(0x00327e50, &section);
    }
    call(0x00b9f450);  // the world's controller
    if (time.first_pass) {
        if (call<bool>(0x00b9ff20)) {
            call(0x000ad120);
            call(0x00929ef0, time.elapsed, time.step, time.ticks);  // player_control_frame
            call(0x000ad140);
        }
        call(0x0093ca20);
    } else if (further_pass) {
        further_pass();
    }
    const bool follows = call<bool>(0x00906f70);
    if (call<bool>(0x00b9ff20)) follows ? catch_up() : still_world();
    call(0x00242ea0, 1);
    call(0x00592690, &scope);
    if (!time.has_tick || !call<bool>(0x00b9ff20) || call<int32_t>(0x00b9f400) <= 0) return;
    if (!call<bool>(0x00906f70)) time.ticked = 1;
    else time.ticked = has_input() ? 0 : call<uint8_t>(0x00ba00e0, &image_global<uint8_t>(kTick));
}

D1_GAME_ABI void tick_begin_stage() { tick_begin_stage_with(nullptr); }
D1_FAITHFUL(0074bb00, tick_begin_stage);

void tick_end_stage_with(float effect_seconds, bool menu_objects) {
    uint64_t scope;  // (8 bytes each: what the calls below fill and take back)
    call(0x00592650, &scope);
    call(0x00242de0, 1, 2);
    call(0x00aca7d0);
    void* const& network = image_global<void*>(0x0265b510);
    call(0x002b15c0, network, 1, 1);
    if (call<bool>(0x002b1950, network)) {
        call(0x00ae8eb0, &image_global<const char>(0x01649e51));  // "network deferred context overflow"
        call(0x002b1970, network);
    }
    call(0x00953cb0);
    const FrameTime& time = frame_time_now();
    if (time.ticked && !(time.step == 0.0f)) {
        uint64_t section;
        call(0x00327c40, &section, 0xf, 0);
        if (tick_flags() & 2) run_tick_end(effect_seconds, menu_objects);
        call(0x00b9fdd0, &image_global<uint8_t>(kTick));
        call(0x00241a20, game_tick_event(), 0, 1);
        call(0x00327e50, &section);
    } else if (!call<bool>(0x00906e00)) {
        call(0x00542890);
        call(0x00acd710);
    }
    call(0x007ca8b0, time.step);  // (does nothing)
    if (call<bool>(0x00906f70) && time.ticked && (tick_flags() & 1) &&
        image_global<int32_t>(0x018dcab8) != image_global<int32_t>(0x026c8390))
        call(0x00bb65c0, call<void*>(0x00b9f080), 1);
    call(0x00b9fe40, &image_global<uint8_t>(kTick));
    if (!call<bool>(0x00b9ff20)) call(0x00ae8370);
    call(0x005e51c0);
    call(0x00242ea0, 1);
    call(0x00592690, &scope);
}

D1_GAME_ABI void tick_end_stage() { tick_end_stage_with(frame_time_now().step, true); }
D1_FAITHFUL(0074ce50, tick_end_stage);

}  // namespace d1::engine
