// Where the frame being built stands between two simulation ticks, for everything that is drawn between them: the view
// (P0131) and the world's objects (P0137) use the same place, or they would shake against each other. Kept by
// game_time_advance's enhanced override (P0130); replay tests define their own.
#pragma once
#include <cstdint>

namespace d1::engine {

// How far behind the newest tick the frame is shown, in ticks: the frame's time less one tick, so 0 when the next tick is just
// due and up to 1 right after a tick. What is drawn is always one tick behind the frame's time, whatever the number of
// frames to a tick or ticks to a frame, so its steps are as even as the frames are.
float ticks_behind();
// The simulation ticks run so far, this frame's included. Only differences are used, so it may wrap.
uint32_t ticks_run();

}  // namespace d1::engine
