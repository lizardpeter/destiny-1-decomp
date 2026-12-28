// P0220: of the blocks for a frame's views only those the last frame filled are emptied. The faithful function cleared the
// room for all twenty, 1.3 MiB, at the start of every frame, while everything that draws waits (Earth patrol fills 15).
// Blocks are taken in order (00811ab0 is alone in that) and nothing else is
// written there, so the others are still empty.
// P0222: the scene's depths are drawn by jobs, as its colours are: the same call beside it (00807df0),
// with the same state. The console drew them in one of the six jobs that make the picture one after another.
#include "engine/gfx/view_jobs.h"

#include <algorithm>
#include <cstring>

namespace d1::engine::gfx {

D1_GAME_ABI void view_jobs_frame_begin_enhanced() {
    image_global<uint32_t>(kViewStageRules + kDepthStage * 12 + 4) = 1;
    const int32_t filled = std::clamp(image_global<int32_t>(kViewStageNext), 0, kViewStages);
    std::memset(image_global<uint8_t*>(kViewStageBlocks), 0, uint64_t(filled) * kViewStageBytes);
    const int32_t turn = (image_global<int32_t>(kViewJobTurn) + 1) % kViewJobFrames, first = turn * kViewJobs;
    uint8_t* const jobs = image_global<uint8_t*>(kViewJobBlocks) + uint64_t(first) * kViewJobBytes;
    std::memset(jobs, 0, kViewJobs * kViewJobBytes);
    for (int32_t i = 0; i < kViewJobs; ++i) game_function<D1_GAME_ABI void(void*)>(0x0006ac60)(jobs + uint64_t(i) * kViewJobBytes + 8);
    image_global<int32_t>(kViewJobTurn) = turn;
    image_global<int32_t>(kViewJobNext) = first;
    image_global<int32_t>(kViewStageNext) = 0;
    if (const uint8_t on = image_global<uint8_t>(kViewJobsWanted); on != image_global<uint8_t>(kViewJobsOn)) {
        image_global<uint8_t>(kViewJobsOn) = on;
        game_function<D1_GAME_ABI void*(void*)>(0x007e3a00)(image_global<void*>(0x026e2be8));
    }
}
D1_ENHANCED(00811860, view_jobs_frame_begin_enhanced);

}  // namespace d1::engine::gfx
