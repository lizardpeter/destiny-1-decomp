// What the jobs that draw a frame's views are given: a block for each view and stage (00811ab0 fills one and starts its
// jobs), and one for each job, in three frames' turns. Names made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

constexpr int32_t kViewStages = 20, kViewJobs = 20, kViewJobFrames = 3;
constexpr uint64_t kViewStageBytes = 0x106d0, kViewJobBytes = 0x950;

constexpr uint64_t kViewJobsWanted = 0x026efc80;  // whether views are drawn by jobs, from the next frame on
constexpr uint64_t kViewJobsOn = 0x018de9e4;      // and in this one
constexpr uint64_t kViewStageBlocks = 0x026efc88, kViewJobBlocks = 0x026efc90;
constexpr uint64_t kViewJobTurn = 0x026efca4;     // whose turn of the three it is
constexpr uint64_t kViewJobNext = 0x026efca8;     // the next free job's block
constexpr uint64_t kViewStageNext = 0x026efcac;   // and stage's: so many are filled this frame

// Which stages of a view are drawn by jobs of their own: three words for each stage in order, the second one's how (0: no,
// the job that builds the frame draws them; 1: with everything else).
constexpr uint64_t kViewStageRules = 0x018de8f0;
constexpr uint64_t kColourStage = 0, kDepthStage = 12;  // the scene's surfaces, and their depths before them

// 00811860: all of them empty for the next frame.
D1_GAME_ABI void view_jobs_frame_begin();

}  // namespace d1::engine::gfx
