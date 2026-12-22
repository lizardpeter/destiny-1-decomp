// view_facing (00920240): the direction the camera looks along, from the player's facing at the end of this
// frame's control (player control globals +0x1d8 yaw, +0x1dc pitch: the snapshot 0091ee90 takes). The first-person
// camera (008e6980) and two others (008e9e30, 008f9f70) build the view from it, in the camera stage, after the frame's
// world ticks. On the PC (P0083) it adds the mouse motion that came in since the frame's input was read.
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

D1_GAME_ABI void view_facing(int32_t slot, float* direction);

}  // namespace d1::omaha
