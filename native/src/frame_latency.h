#pragma once
// A frame's way from its start (just before the game reads the input for it) to the GPU finishing it: when to start
// the next one so that it doesn't wait in line (frame_line.h), and how long it takes, logged every 15 seconds
// ("frame delay:"). frame_latency.cpp.
#include <cstdint>

#include "frame_stats.h"

namespace d1::frame_latency {
// The main loop starts a frame: held back here as the low latency mode says (gfx/backend/low_latency.h).
// How far the world's time in this frame is from the moment this is called, in microseconds (WorldClock, frame_pace.h).
int64_t start();
// When the next frame may start, on the main loop's microseconds: now, or later, so that no frame waits in line
// (frame_line.h). stages_empty: the engine's stages are done with every frame started. May wait some milliseconds itself
// for another frame to get further.
int64_t next_start(int64_t now_us, bool (*stages_empty)());
// The game has work of a frame ready for the GPU (the first call for a frame counts), and queues its flip.
void ready();
void handed_over();
uint64_t drawing();  // the number of the oldest started frame, whose lists the GPU gets now (0: none)
void submitted();  // the oldest started frame's flip went to the GPU
FrameSummary recent();  // the last seconds'
}  // namespace d1::frame_latency
