// The cameras' update, once a frame in the camera stage (0074d110). Names made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

// *026afa20: three bytes; +1 follows whether an effect (named by 026afa40) was started here.
struct CameraStageState {
    uint8_t updated;    // +0 set before the cameras run
    uint8_t started;    // +1
    uint8_t keep;       // +2 leave the effect alone
};

// The stage's work with cameras `seconds` further.
void cameras_advance(float seconds);
// 004cca40: the directors and the observers' blends (008e3290, 008efab0). The stage passes the frame's length.
D1_GAME_ABI void cameras_update(float frame_seconds);

}  // namespace d1::omaha
