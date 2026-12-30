// What the window asks its swapchain for (window_chain.h).
#pragma once
#include <atomic>
#include <cstdint>

namespace d1::nb {

enum class PresentMode : uint8_t { Fifo, Mailbox, Immediate };  // v-sync; the newest frame at a refresh; at once

// What the window asks for now: any thread sets it, the next frame's present takes it up.
struct WindowWish {
    std::atomic<PresentMode> mode{PresentMode::Immediate};
    std::atomic<uint64_t> monitor{0};  // exclusive fullscreen on this display (HMONITOR); 0: not exclusive
    // The window covers a display that is in HDR, where ordinary white has this many nits; 0: a window, or no HDR. Such a
    // chain is made in HDR10 (hdr10), so that the display stays in HDR (B0402).
    std::atomic<float> hdr_white{0};
    std::atomic<bool> hdr10{true};
};
WindowWish& window_wish();

}  // namespace d1::nb
