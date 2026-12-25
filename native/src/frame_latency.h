#pragma once
// A frame's way from its start (just before the game reads the input for it) to the GPU finishing it: when to start
// the next one so that it doesn't wait in line (frame_pace.h), and how long it takes, logged every 15 seconds
// ("frame delay:"). frame_latency.cpp.
#include <cstdint>

#include "frame_stats.h"

namespace d1::frame_latency {
// The main loop starts a frame: held back here as the low latency mode says (gfx/backend/low_latency.h).
// True: it may have been.
bool start();
// The earliest start of the next frame, after the last one's start; both in the main loop's microseconds. The last
// one's start itself once every started frame is done, or when the built-in mode isn't the one in use.
int64_t next_start(int64_t last_start_us);
// The game has work of a frame ready for the GPU (the first call for a frame counts), and queues its flip.
void ready();
void handed_over();
uint64_t drawing();  // the number of the oldest started frame, whose lists the GPU gets now (0: none)
void submitted();  // the oldest started frame's flip went to the GPU
FrameSummary recent();  // the last seconds'
}  // namespace d1::frame_latency
