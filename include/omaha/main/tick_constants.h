// The constants the shipped code counts its 30 ticks a second with: "300 ticks" for ten seconds, "10 updates", "a fifth of
// the way every update" (docs/frame-scheduler.md, "Systems that assume 30 ticks a second"). They are one table
// (enhanced/evil/shared/engine/source/omaha/main/tick_constants.cpp): where each is, what it means, and so what it has to
// be at another tick rate. At 30 nothing of the simulation's is changed.
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>

#include "d1/image.h"

namespace d1::omaha {

// A number of ticks in an instruction.
enum class Use : uint8_t {
    kAmount,  // that many ticks: added to a tick, or a count set
    kBelow,   // elapsed < n (cmp; jl): n more ticks haven't passed
    kAtMost,  // elapsed <= n (cmp; jg)
};
struct TickCount {
    uint32_t block;     // where `bytes` are
    const char* bytes;  // the original's, in hexadecimal: whole instructions, position independent, nothing jumps into them
    uint8_t at;         // the instruction with the number; an 8-bit one that gets too small moves out with its block
    int32_t ticks;
    Use use;
    const char* what;
};

// A value multiplied (kKeep: what is left of it) or moved (kShare: how much of its way to a target) every tick.
enum class Factor : uint8_t { kKeep, kShare };
struct TickFactor {
    uint32_t va;  // a float no other code reads
    float value;
    Factor factor;
    const char* what;
};

// A call that turns seconds into ticks, or asks for a number of ticks, where the result has to stay in 1/30 s: it is kept
// in a byte.
enum class Convert : uint8_t { kSeconds, kHold, kElapsed };
struct TickCall {
    uint32_t site, target;
    Convert convert;
    const char* what;
};

// A count that goes down by one every update, and has to every 1/30 s.
struct Countdown {
    uint32_t block;
    const char* bytes;
    uint8_t before, counted;  // of `bytes`: how many always run, then how many only on a 1/30 s step; the rest always
    uint32_t skip_to;         // where to go on without a step; 0: after the `counted` ones
    bool frame;               // by the frame's time, not the simulation's: installed at any tick rate
    const char* what;
};

std::span<const TickCount> tick_counts();
std::span<const TickFactor> tick_factors();
std::span<const TickCall> tick_calls();
std::span<const Countdown> countdowns();

// `count` for `ticks` at `rate` ticks a second: the same answer for the elapsed time in whole 1/30 s.
int32_t scaled_ticks(int32_t ticks, Use use, int32_t rate);
float scaled_factor(float value, Factor factor, int32_t rate);

// Whether this tick, this frame, begins another 1/30 s: what the countdowns go by. Next to the module, so its code can
// read it; null until installed.
struct AuthoredSteps {
    uint8_t tick;
    uint8_t frame;
    int32_t rate;
    float frame_left;  // seconds of frames not counted yet
};
inline AuthoredSteps* authored_steps = nullptr;

// The 1/30 s steps in the ticks before `tick`.
inline int64_t authored_tick(int64_t tick, int32_t rate) { return tick * 30 / rate; }
// A drawn frame of `seconds`: at most one step, as every frame was one on the console.
inline void authored_frame(float seconds) {
    if (!authored_steps) return;
    constexpr float kStep = 1.0f / 30.0f;
    // (a frame of the console's that comes a little early is one)
    const float time = authored_steps->frame_left + seconds;
    authored_steps->frame = time >= kStep - 0.0005f;
    authored_steps->frame_left = authored_steps->frame ? std::clamp(time - kStep, 0.0f, kStep) : std::max(time, 0.0f);
}

// Puts the table into the code. near_alloc: executable memory within 2 GB of all of it, which isn't written afterwards;
// near_data: the same for what is. Null, or the first entry whose
// code isn't the original's (nothing is changed then).
const char* install_tick_constants(int32_t rate, uint8_t* (*near_alloc)(size_t), uint8_t* (*near_data)(size_t));

}  // namespace d1::omaha
