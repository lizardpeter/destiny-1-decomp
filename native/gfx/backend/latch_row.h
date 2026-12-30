// The late camera latch (P0147, docs/late-latch.md) as far as both renderers share it: what the engine side hands over, and
// how far the camera turns when a frame is handed to the GPU.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace d1::nb {

struct LatchRow {
    float c[6][4];  // the constant for no turn, and its change with yaw, pitch, yaw^2, pitch^2 and yaw * pitch (radians)
    uint32_t to;    // set by the renderer: its place
    uint32_t pad[3];
};
struct LatchFrame {
    int32_t counts[2];      // the mouse's totals the camera was made from
    float turn[2];          // yaw, pitch of one count
    float low[2], high[2];  // how far the turn may go
    int64_t made = 0;       // when the camera was made (latch_clock)
};
inline int64_t latch_clock() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// What the latch did, for the log and for how much room a camera gets. Written by the thread that hands frames over.
struct LatchUse {
    std::atomic<uint32_t> frames{0}, turned{0}, limited{0};
    std::atomic<float> degrees{0}, most{0};  // summed and the largest, of the turned ones
    std::atomic<float> wait{0.015f};         // from the camera to the handing over, seconds: the usual time
};
inline LatchUse& latch_use() {
    static LatchUse u;
    return u;
}
// The frame's turn (yaw, pitch) for the mouse's totals now; asked once a frame.
inline void latch_turn(const LatchFrame& f, int32_t x, int32_t y, float turn[2], int64_t now = latch_clock()) {
    const int32_t totals[2] = {x, y};
    bool cut = false;
    for (int i = 0; i < 2; ++i) {
        const float want = float(int32_t(uint32_t(totals[i]) - uint32_t(f.counts[i]))) * f.turn[i];
        turn[i] = std::clamp(want, f.low[i], f.high[i]), cut |= turn[i] != want;
    }
    LatchUse& u = latch_use();
    if (f.made) {
        const float took = std::clamp(float(now - f.made) * 1e-6f, 0.0f, 0.1f), usual = u.wait.load(std::memory_order_relaxed);
        u.wait.store(usual + (took - usual) * (took > usual ? 0.2f : 0.02f), std::memory_order_relaxed);  // (up at once, down slowly)
    }
    ++u.frames, u.limited += cut;
    if (const float d = std::hypot(turn[0], turn[1]) * 57.29578f; d > 0) {
        ++u.turned, u.degrees.store(u.degrees.load(std::memory_order_relaxed) + d, std::memory_order_relaxed);
        if (d > u.most.load(std::memory_order_relaxed)) u.most.store(d, std::memory_order_relaxed);
    }
}
// What it did since the last call, for the log: "" if nothing.
inline std::string latch_report() {
    LatchUse& u = latch_use();
    const uint32_t frames = u.frames.exchange(0), turned = u.turned.exchange(0), limited = u.limited.exchange(0);
    const float sum = u.degrees.exchange(0), most = u.most.exchange(0);
    if (!frames) return {};
    char line[256];
    std::snprintf(line, sizeof line, "late latch: %u of %u frames turned to the newest mouse, by %.2f degrees on average, %.2f at most; %u cut off; "
                  "a camera goes to the GPU %.1f ms after it is made", turned, frames, turned ? double(sum) / turned : 0.0, double(most), limited,
                  double(u.wait.load(std::memory_order_relaxed)) * 1000);
    return line;
}
inline void latch_value(const LatchRow& r, const float turn[2], float out[4]) {
    const float yaw = turn[0], pitch = turn[1];
    for (int k = 0; k < 4; ++k)
        out[k] = r.c[0][k] + yaw * (r.c[1][k] + yaw * r.c[3][k] + pitch * r.c[5][k]) + pitch * (r.c[2][k] + pitch * r.c[4][k]);
}

}  // namespace d1::nb
