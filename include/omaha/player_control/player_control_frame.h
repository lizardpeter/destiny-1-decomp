// Player control's part of a frame (00929ef0), once per frame in the game stage (0074bb00), before the tick.
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

// 00929ef0. elapsed: real seconds; seconds: the game's; ticks: how many the frame runs.
D1_GAME_ABI void player_control_frame(float elapsed, float seconds, int32_t ticks);
// The same; update takes the place of 0091ee90, which does the work with the two times it is given.
void player_control_frame_with(float elapsed, float seconds, int32_t ticks, void (*update)(float* elapsed, float* seconds));
// 00591b80: the length of a tick in seconds.
D1_GAME_ABI float tick_length();

}  // namespace d1::omaha
