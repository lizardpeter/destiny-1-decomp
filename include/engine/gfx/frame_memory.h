// The memory the frames' packets and visibility results are written in: two rings with a buffer of zeroes on either side
// that nobody may write, so that a stray write near them stops the game where it happens. The server's configuration can
// lift that (001db470). Names made up (records/names.tsv).
#pragma once
#include <cstdint>
#include <initializer_list>

#include "d1/image.h"

namespace d1::engine::gfx {

constexpr uint64_t kGuardBytes = 0xa00000;
constexpr uint64_t kGuardUnit = 0x10000;  // what is protected starts and ends at whole units
constexpr uint64_t kGuardBefore = 0x026e3d80, kGuardAfter = 0x026e3d88;  // where the two are
constexpr uint64_t kPacketRing = 0x026e3da0, kPacketRingBytes = 0x026e4030;
constexpr uint64_t kVisibilityRing = 0x026e4040, kVisibilityRingBytes = 0x026e42d0;
constexpr uint64_t kFrameJobs = 0x026e42d8;  // [6]

// 007ebc40: the guards, the two rings (for so many frames each) and the frame's jobs. *kind 2: the big packet ring.
D1_GAME_ABI uint8_t frame_memory_init(uint32_t visibility_frames, uint32_t packet_frames, const int32_t* kind);
D1_GAME_ABI void frame_guards_lift();  // 007eced0: the guards can be written again

// The part of a guard that is protected.
struct GuardRange {
    uint64_t start, bytes;  // (0 bytes: none)
};
inline GuardRange guard_range(uint64_t guard) {
    const uint64_t start = (guard + kGuardUnit - 1) & ~(kGuardUnit - 1);
    const int64_t skipped = int64_t(start - guard);
    if (skipped >= int64_t(kGuardBytes)) return {start, 0};
    return {start, (kGuardBytes - uint64_t(skipped)) & ~(kGuardUnit - 1)};
}

}  // namespace d1::engine::gfx
