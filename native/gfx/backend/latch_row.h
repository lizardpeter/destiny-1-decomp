// What the engine side hands the GPU's late latch (camera_latch.h).
#pragma once
#include <cstdint>

namespace d1::nb {

struct LatchRow {
    float c[6][4];  // the constant for no turn, and its change with yaw, pitch, yaw^2, pitch^2 and yaw * pitch (radians)
    uint32_t to;    // set by CameraLatch::rows
    uint32_t pad[3];
};
struct LatchFrame {
    int32_t counts[2];      // the mouse's totals the camera was made from
    float turn[2];          // yaw, pitch of one count
    float low[2], high[2];  // how far the turn may go
};

}  // namespace d1::nb
