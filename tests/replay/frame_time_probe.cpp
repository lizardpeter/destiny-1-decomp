// The probe for verify_frame_time.py: frame_time_publish (00591d40) against the original, and its enhanced override
// (P0139). 00591710, 00b9ff20 and 00001490 answer what the case says.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "engine/frame/frame_time.h"
#include "engine/frame/game_time.h"

namespace d1::engine {
D1_GAME_ABI void frame_time_publish_enhanced(int32_t previous, int32_t next);
}
using namespace d1;
using namespace d1::engine;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed = 77;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }

struct Answers { bool stopped[2], active; float game, real; int32_t ticks, real_ticks; } g_a;
int g_stops, g_advances;
uint32_t g_elapsed;
ABI bool r1490() { return g_a.stopped[g_stops++ & 1]; }
ABI bool rb9ff20() { return g_a.active; }
ABI void r591710(float elapsed, float* game, int32_t* ticks, float* real, int32_t* real_ticks) {
    ++g_advances, std::memcpy(&g_elapsed, &elapsed, 4);
    *game = g_a.game, *ticks = g_a.ticks, *real = g_a.real, *real_ticks = g_a.real_ticks;
}
const void* const g_fn[] = {(void*)&r1490, (void*)&rb9ff20, (void*)&r591710};

// Two pools of frame infos: one whose data are the entries themselves (mask 0), one whose entries say how far back
// their data is (mask -1). An entry's +8 is that distance in the second, part of the data in the first.
struct State {
    FrameInfo direct[4];
    struct Entry { uint64_t unknown_00; int64_t back; uint8_t unknown_10[0x38]; } entry[4];
    FrameInfo data[4];
    FrameTime published[2];
    uint32_t index;
    GameTimeControl control;
    uint8_t slice;
} g_s;
uint8_t g_pools[4 * 0x40];
uint8_t* g_table = g_pools;
void install() {
    const auto pool = [](int p, const void* base, uint32_t stride, int32_t mask) {
        std::memcpy(g_pools + p * 0x40 + 0x10, &base, 8), std::memcpy(g_pools + p * 0x40 + 0x30, &stride, 4);
        std::memcpy(g_pools + p * 0x40 + 0x34, &mask, 4);
    };
    pool(1, g_s.direct, sizeof(FrameInfo), 0), pool(2, g_s.entry, sizeof(State::Entry), -1);
    image_global<uint8_t**>(0x01a238a0) = &g_table;
    image_global<GameTimeControl*>(0x026bc888) = &g_s.control;
    image_global<uint8_t*>(0x026c70d8) = &g_s.slice;
}
void load(const State& s) {
    g_s = s;
    std::memcpy(&image_global<FrameTime>(0x026c6fd8), s.published, sizeof s.published);
    image_global<uint32_t>(0x026c7048) = s.index;
    g_stops = g_advances = 0;
}
State take() {
    State s = g_s;
    std::memcpy(s.published, &image_global<FrameTime>(0x026c6fd8), sizeof s.published);
    s.index = image_global<uint32_t>(0x026c7048);
    return s;
}
char g_report[200];
}  // namespace

extern "C" {
uint64_t probe_fn(int i) { return uint64_t(g_fn[i]); }
const char* probe_report() { return g_report; }

uint64_t probe_run(uint64_t original, uint64_t cases, uint64_t* counts) {
    install();
    static State start;
    for (uint64_t c = 0; c < cases; ++c) {
        for (size_t i = 0; i < sizeof start; ++i) reinterpret_cast<uint8_t*>(&start)[i] = uint8_t(next());
        const bool back = below(2);
        const int32_t a = int32_t(below(4)), b = (a + 1 + int32_t(below(3))) % 4;
        for (int i = 0; i < 4; ++i) start.entry[i].back = reinterpret_cast<uint8_t*>(&g_s.entry[i]) - reinterpret_cast<uint8_t*>(&g_s.data[i]);
        FrameInfo* const info = back ? start.data : start.direct;
        const auto time = [] { return int64_t(below(1ull << 40)); };
        info[a] = {time(), time(), time(), int64_t(below(100000)), int64_t(below(100000)), 1, int64_t(below(100000)), 33333,
                   below(2) ? 0 : int32_t(below(4)), 5};
        const int64_t lengths[] = {int64_t(below(100000)), 0, -int64_t(below(1000)), 9999999, 10000000, 20000000};
        info[b] = {};
        info[b].start = info[a].start + lengths[below(3) ? 0 : below(6)];
        info[b].extra_step = below(4) ? 33333 : int64_t(below(60000));
        start.index = uint32_t(below(2));
        g_a = {{below(9) == 0, below(9) == 0}, below(8) != 0, float(below(200000)) * 1e-6f, float(below(200000)) * 1e-6f,
               int32_t(below(6)) - 1, int32_t(below(6))};
        const int32_t pool = (back ? 2 : 1) << 13;
        State after[3];
        int advances[3];
        uint32_t elapsed[3];
        for (int side = 0; side < 3; ++side) {
            load(start), g_elapsed = 0;
            (side == 0 ? reinterpret_cast<ABI void (*)(int32_t, int32_t)>(original)
                       : side == 1 ? &frame_time_publish : &frame_time_publish_enhanced)(pool | a, pool | b);
            after[side] = take(), advances[side] = g_advances, elapsed[side] = g_elapsed;
        }
        const bool first = info[a].passes_left == 0;
        ++counts[first ? 0 : 1];
        if (!first) ++after[2].slice;  // (the only thing the enhanced one does)
        for (int side = 1; side < 3; ++side)
            if (std::memcmp(&after[0], &after[side], sizeof after[0]) || advances[0] != advances[side] || elapsed[0] != elapsed[side])
                return std::snprintf(g_report, sizeof g_report, "%s", side == 1 ? "faithful" : "enhanced"), c + 1;
    }
    return 0;
}

// Frames of `passes` passes each, each pass started by publish and then counted by the game stage (0074bb00). What work done
// in the first pass sees of the counter: bit 0 an even one, bit 1 an odd one.
int probe_seen(uint64_t original, int passes, int enhanced) {
    install();
    static State s;
    s = {};
    load(s);
    g_a = {{false, false}, true, 0.0333f * float(passes), 0, passes, passes};
    int seen = 0;
    for (int i = 0; i < 40; ++i) {
        // (as 00593970: `previous` is one and the same datum, `next` a fresh one)
        FrameInfo& now = g_s.direct[1];
        now = {}, now.start = i * 50000, now.extra_step = 33333;
        (enhanced ? &frame_time_publish_enhanced : reinterpret_cast<ABI void (*)(int32_t, int32_t)>(original))(1 << 13, 1 << 13 | 1);
        ++g_s.slice;
        if (frame_time_now().first_pass) seen |= g_s.slice & 1 ? 2 : 1;
    }
    return seen;
}
}
