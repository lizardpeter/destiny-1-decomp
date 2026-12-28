// The probe for verify_view_jobs.py: engine/gfx/view_jobs.cpp and the enhanced override (P0220). The blocks and globals are
// compared whole after each run; the one callee with an effect outside them (007e3a00) is a stand-in that counts.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "engine/gfx/view_jobs.h"

using namespace d1;
using namespace d1::engine::gfx;

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t g_calls;
D1_GAME_ABI void* s_context(void* p) { return g_calls = g_calls * 31 + reinterpret_cast<uint64_t>(p), p; }
D1_GAME_ABI void* s_memset(void* p, int32_t v, uint64_t n) { return std::memset(p, v, n); }

constexpr uint64_t kStages = kViewStages * kViewStageBytes, kJobs = uint64_t(kViewJobs) * kViewJobFrames * kViewJobBytes, kRoom = 64;
std::vector<uint8_t> g_stages(kStages + 2 * kRoom), g_jobs(kJobs + 2 * kRoom);
struct State {
    std::vector<uint8_t> stages, jobs;
    uint8_t globals[0x30], on;
    uint64_t calls;
    bool operator==(const State& o) const { return stages == o.stages && jobs == o.jobs && !std::memcmp(globals, o.globals, sizeof globals) && on == o.on && calls == o.calls; }
};
void fill(std::vector<uint8_t>& v, uint64_t from, uint64_t bytes) {
    for (uint64_t i = from; i + 8 <= from + bytes; i += 8) { const uint64_t x = next(); std::memcpy(&v[i], &x, 8); }
}
State run(uint64_t seed, void (D1_GAME_ABI* f)()) {
    g_seed = seed * 0x9E3779B97F4A7C15ull, g_calls = 0;
    for (int i = 0; i < 8; ++i) next();
    const int32_t filled = int32_t(seed % 21);  // (as the game leaves them: in order from the first, the rest still empty)
    std::fill(g_stages.begin(), g_stages.end(), uint8_t(0));
    fill(g_stages, kRoom, uint64_t(filled) * kViewStageBytes);
    fill(g_stages, 0, kRoom), fill(g_stages, kRoom + kStages, kRoom);  // (outside: not theirs)
    fill(g_jobs, 0, g_jobs.size() & ~7ull);
    auto* const globals = &image_global<uint8_t>(kViewJobsWanted);
    std::memset(globals, 0, 0x30);
    image_global<uint8_t>(kViewJobsWanted) = next() & 1, image_global<uint8_t>(kViewJobsOn) = next() & 1;
    image_global<uint8_t*>(kViewStageBlocks) = g_stages.data() + kRoom, image_global<uint8_t*>(kViewJobBlocks) = g_jobs.data() + kRoom;
    image_global<int32_t>(kViewJobTurn) = int32_t(next() % 3), image_global<int32_t>(kViewJobNext) = int32_t(next() % 60);
    image_global<int32_t>(kViewStageNext) = filled;
    f();
    State s{g_stages, g_jobs, {}, image_global<uint8_t>(kViewJobsOn), g_calls};
    std::memcpy(s.globals, globals, sizeof s.globals);
    return s;
}
}  // namespace

namespace d1::engine::gfx { D1_GAME_ABI void view_jobs_frame_begin_enhanced(); }

extern "C" {
uint64_t probe_context() { return reinterpret_cast<uint64_t>(s_context); }
uint64_t probe_memset() { return reinterpret_cast<uint64_t>(s_memset); }
int probe_case(uint64_t original, uint64_t seed) {
    const State want = run(seed, reinterpret_cast<void (D1_GAME_ABI*)()>(original));
    return !(run(seed, view_jobs_frame_begin) == want) | !(run(seed, view_jobs_frame_begin_enhanced) == want) << 1;
}
}
