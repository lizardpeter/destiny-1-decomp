// Where the frame being built stands between two simulation ticks, for everything that is drawn between them: the view
// (P0131) and the world's objects (P0137) use the same place, or they would shake against each other. Kept by
// game_time_advance's enhanced override (P0130); replay tests define their own.
#pragma once
#include <algorithm>
#include <cstdint>

namespace d1::engine {

// How far behind the newest tick the frame is shown, in ticks: 0 at the tick itself, up to 1 (the tick before). 0 as long
// as every frame has a tick.
float ticks_behind();
// The simulation ticks run so far, this frame's included. Only differences are used, so it may wrap.
uint32_t ticks_run();

// The rule behind ticks_behind(). A frame shows the time one tick before its own: when it is a quarter of the way to
// the next tick, a quarter of the way from the last tick but one to the last. It fades in over 4 ticks once frames
// outnumber ticks, and out over 8 frames after 15 frames in a row with a tick; both only on a frame with a tick, so
// what is shown never steps back.
struct BetweenTicks {
    static constexpr int kEveryFrame = 15;
    int ticked = kEveryFrame;  // frames in a row that weren't between ticks
    float weight = 0.0f;
    float fraction = 1.0f;     // of a tick, carried over by the last frame

    void frame(uint32_t ticks, float carried) {
        if (!(carried >= 0.0f && carried <= 1.0f)) carried = 1.0f;
        if (ticks) {
            ticked = std::min(ticked + 1, kEveryFrame);
            weight = ticked == kEveryFrame ? std::max(weight - 0.125f, 0.0f) : std::min(weight + 0.25f, 1.0f);
        } else if (carried > fraction) {  // (it stands still while the game is paused)
            ticked = 0;
        }
        fraction = carried;
    }
    float behind() const { return weight * (1.0f - fraction); }
};

}  // namespace d1::engine
