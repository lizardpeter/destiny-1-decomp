#pragma once
#include <cstdint>

namespace d1::voice {

// How many frames are missing before frame `now` when `next` is due, by their 11-bit numbers; -1: it comes too late.
// Numbers far back are a sender's that started over.
constexpr int frames_lost(uint32_t next, uint32_t now) {
    const int ahead = int((now - next + 0x400) & 0x7ff) - 0x400;
    return ahead >= 0 ? ahead : ahead >= -16 ? -1 : 0;
}

}  // namespace d1::voice
