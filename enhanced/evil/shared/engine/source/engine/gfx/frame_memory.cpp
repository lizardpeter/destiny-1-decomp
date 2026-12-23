// P0119: the guards around the frames' memory are protected by the PC's own page protection: they can be read, or read and
// written (the console's call also said what its GPU may do; nothing of the GPU's is there).
#include "engine/gfx/frame_memory.h"

#include "os.h"

namespace d1::engine::gfx {
namespace {
void protect(uint64_t guard, int access) {
    const GuardRange r = guard_range(guard);
    if (r.bytes) os::protect(reinterpret_cast<void*>(r.start), r.bytes, access);
}
void guard_make(uint64_t slot) {
    void* const guard = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(kGuardBytes, 0xe);
    image_global<void*>(slot) = guard;
    game_function<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980)(guard, 0, kGuardBytes);  // memset
    protect(reinterpret_cast<uint64_t>(guard), os::kRead);
}
}  // namespace

D1_GAME_ABI uint8_t frame_memory_init_enhanced(uint32_t visibility_frames, uint32_t packet_frames, const int32_t* kind) {
    uint64_t packet_bytes = 0x500000;
    if (*kind == 2) {
        game_function<D1_GAME_ABI void()>(0x00835cc0)();
        packet_bytes = 0x6900000;
    }
    guard_make(kGuardBefore);
    auto ring = game_function<D1_GAME_ABI void(void*, uint32_t, uint64_t, uint32_t, uint32_t, const char*)>(0x00075940);
    image_global<uint64_t>(kPacketRingBytes) = packet_bytes;
    ring(&image_global<uint8_t>(kPacketRing), packet_frames, packet_bytes, 2, 0xe, "frame packet ring buffer");
    image_global<uint64_t>(kVisibilityRingBytes) = 0x5bb800;
    ring(&image_global<uint8_t>(kVisibilityRing), visibility_frames, 0x5bb800, 1, 0xe, "visibility buffer");
    guard_make(kGuardAfter);
    static constexpr struct { uint32_t body; const char* name; } kJobs[] = {
        {0x007ebe70, "extract: fixup_camera_and_views_and_begin_extract job"}, {0x007d59f0, "prepare: render_prepare_begin_sync job"},
        {0x007ebed0, "prepare: render_prepare_finalize_frame_prepare job"}, {0x007ebf70, "ui_extract_and_update_job"},
        {0x007ebfc0, "render_globals_update_and_setup_cascade_shadow_views_job"}, {0x007ec150, "visibility_per_frame_update_job"}};
    for (int i = 0; i < 6; ++i)
        (&image_global<int32_t>(kFrameJobs))[i] = game_function<D1_GAME_ABI int32_t(void*, const char*, uint32_t)>(0x000f97b0)(
            &image_global<uint8_t>(kJobs[i].body), kJobs[i].name, 0);
    return 1;
}
D1_ENHANCED(007ebc40, frame_memory_init_enhanced);

D1_GAME_ABI void frame_guards_lift_enhanced() {
    for (const uint64_t slot : {kGuardBefore, kGuardAfter})
        if (const uint64_t guard = image_global<uint64_t>(slot)) protect(guard, os::kRead | os::kWrite);
}
D1_ENHANCED(007eced0, frame_guards_lift_enhanced);

}  // namespace d1::engine::gfx
