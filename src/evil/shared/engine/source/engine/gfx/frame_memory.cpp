// The frames' packet and visibility memory (include/engine/gfx/frame_memory.h). Verified by
// tests/replay/verify_frame_memory.py. The file path is a proposal (docs/source-tree.md).
#include "engine/gfx/frame_memory.h"

namespace d1::engine::gfx {
namespace {
void protect(uint64_t guard, int32_t protection) {
    const GuardRange r = guard_range(guard);
    if (r.bytes) game_function<D1_GAME_ABI int32_t(uint64_t, uint64_t, int32_t)>(0x012abb20)(r.start, r.bytes, protection);  // sceKernelMprotect
}
uint64_t guard_make(uint64_t slot) {
    const uint64_t guard = game_function<D1_GAME_ABI uint64_t(uint64_t, uint32_t)>(0x000b48f0)(kGuardBytes, 0xe);
    image_global<uint64_t>(slot) = guard;
    game_function<D1_GAME_ABI void*(uint64_t, int32_t, uint64_t)>(0x012aa980)(guard, 0, kGuardBytes);  // memset
    return guard;
}
}  // namespace

D1_GAME_ABI uint8_t frame_memory_init(uint32_t visibility_frames, uint32_t packet_frames, const int32_t* kind) {
    uint64_t packet_bytes = 0x500000;
    if (*kind == 2) {
        game_function<D1_GAME_ABI void()>(0x00835cc0)();
        packet_bytes = 0x6900000;
    }
    protect(guard_make(kGuardBefore), 1);  // the CPU reads
    auto ring = game_function<D1_GAME_ABI void(void*, uint32_t, uint64_t, uint32_t, uint32_t, const char*)>(0x00075940);
    image_global<uint64_t>(kPacketRingBytes) = packet_bytes;
    ring(&image_global<uint8_t>(kPacketRing), packet_frames, packet_bytes, 2, 0xe, &image_global<const char>(0x016603a0));
    image_global<uint64_t>(kVisibilityRingBytes) = 0x5bb800;
    ring(&image_global<uint8_t>(kVisibilityRing), visibility_frames, 0x5bb800, 1, 0xe, &image_global<const char>(0x016603b9));
    protect(guard_make(kGuardAfter), 1);
    static constexpr struct { uint32_t body, name; } kJobs[] = {{0x007ebe70, 0x016603cb}, {0x007d59f0, 0x01660401}, {0x007ebed0, 0x01660428},
                                                                {0x007ebf70, 0x0166045b}, {0x007ebfc0, 0x01660475}, {0x007ec150, 0x016604ae}};
    for (int i = 0; i < 6; ++i)
        (&image_global<int32_t>(kFrameJobs))[i] = game_function<D1_GAME_ABI int32_t(void*, const char*, uint32_t)>(0x000f97b0)(
            &image_global<uint8_t>(kJobs[i].body), &image_global<const char>(kJobs[i].name), 0);
    return 1;
}
D1_FAITHFUL(007ebc40, frame_memory_init);

D1_GAME_ABI void frame_guards_lift() {
    for (const uint64_t slot : {kGuardBefore, kGuardAfter})
        if (const uint64_t guard = image_global<uint64_t>(slot)) protect(guard, 0x33);  // the CPU and the GPU read and write
}
D1_FAITHFUL(007eced0, frame_guards_lift);

}  // namespace d1::engine::gfx
