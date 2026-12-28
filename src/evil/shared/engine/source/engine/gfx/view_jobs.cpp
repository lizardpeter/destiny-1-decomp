// engine/gfx/view_jobs.h
#include "engine/gfx/view_jobs.h"

namespace d1::engine::gfx {

D1_GAME_ABI void view_jobs_frame_begin() {
    auto clear = game_function<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980);  // memset
    const int32_t before = image_global<int32_t>(kViewJobTurn);
    const int32_t turn = before + 1 - (before + 1) / kViewJobFrames * kViewJobFrames;
    image_global<int32_t>(kViewJobTurn) = turn;
    clear(image_global<uint8_t*>(kViewStageBlocks), 0, kViewStages * kViewStageBytes);
    const int32_t first = turn * kViewJobs;
    for (int64_t i = first; i <= first + kViewJobs - 1; ++i) {
        uint8_t* const job = image_global<uint8_t*>(kViewJobBlocks) + i * int64_t(kViewJobBytes);
        clear(job, 0, kViewJobBytes);
        game_function<D1_GAME_ABI void(void*)>(0x0006ac60)(job + 8);
        const auto word = [&](uint32_t offset) -> int32_t& { return *reinterpret_cast<int32_t*>(job + offset); };
        __atomic_exchange_n(&word(0x20), 0, __ATOMIC_SEQ_CST);
        word(0x24) = word(0x2c) = 0, job[0x30] = 0;
        word(0x738) = word(0x838) = word(0x938) = 0;
        clear(job + 0x38, 0, 0x604);
    }
    image_global<int32_t>(kViewJobNext) = first;
    image_global<int32_t>(kViewStageNext) = 0;
    if (image_global<uint8_t>(kViewJobsWanted) != image_global<uint8_t>(kViewJobsOn)) {
        image_global<uint8_t>(kViewJobsOn) = image_global<uint8_t>(kViewJobsWanted);
        game_function<D1_GAME_ABI void*(void*)>(0x007e3a00)(image_global<void*>(0x026e2be8));
    }
}
D1_FAITHFUL(00811860, view_jobs_frame_begin);

}  // namespace d1::engine::gfx
