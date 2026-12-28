// The probe for verify_render_object_release.py: the ring of released render objects (008046a0, 00803cc0) against the
// original, and its enhanced overrides (P0226). The game's own list functions run; feature renderers are recorders.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "engine/frame/tick_stage.h"
#include "engine/gfx/render_object_release.h"

namespace d1::engine {
D1_GAME_ABI void free_released_render_objects_enhanced();
D1_GAME_ABI void advance_released_render_objects_enhanced();
}
using namespace d1;
using namespace d1::engine;

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }

std::string g_log;
std::vector<int32_t> g_freed;
D1_GAME_ABI void record_free(int32_t feature, int32_t* object) {
    char s[40];
    std::snprintf(s, sizeof s, "%d:%d\n", feature, *object);
    g_log += s;
    g_freed.push_back(*object);
}
struct Renderer { uint8_t unknown[0x80]; void* free_render_object; };
Renderer g_renderer{{}, reinterpret_cast<void*>(&record_free)};

constexpr uint64_t kRing = 0x026e6160;
constexpr size_t kList = 0x2040, kRingBytes = 3 * kList;
struct Entry { Entry* next; int32_t object, feature; };
using Push = D1_GAME_ABI void(void*, void*);
using Pop = D1_GAME_ABI void*(void*);
uint8_t* list(int i) { return &image_global<uint8_t>(kRing) + size_t(i) * kList; }
int32_t& index() { return image_global<int32_t>(0x026ec220); }

void empty_ring() {
    std::memset(list(0), 0, kRingBytes);
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 0x200; ++k) game_function<Push>(0x000f2160)(list(i) + 0x2010, list(i) + k * 0x10);
}
bool release(int32_t object, int32_t feature) {  // the end of 008044e0
    auto* const e = static_cast<Entry*>(game_function<Pop>(0x000f2220)(list(index()) + 0x2010));
    if (!e) return false;
    *e = {nullptr, object, feature};
    game_function<Push>(0x000f2160)(list(index()) + 0x2000, e);
    return true;
}
std::string g_report;
}  // namespace

extern "C" const char* probe_report() { return g_report.c_str(); }

// Random releases, frees and moves of the ring: the same calls and the same memory.
extern "C" uint64_t probe_run(uint64_t free_original, uint64_t advance_original, uint64_t cases, uint64_t* freed) {
    image_global<uint8_t>(0x026ec2e8) = 23;
    for (int i = 0; i < 23; ++i) (&image_global<void*>(0x026ec230))[i] = i % 7 == 3 ? nullptr : &g_renderer;
    std::vector<uint8_t> memory[2];
    for (uint64_t c = 0; c < cases; ++c) {
        std::string log[2];
        for (int side = 0; side < 2; ++side) {
            g_seed = (c + 1) * 0x9e3779b97f4a7c15ull, g_log.clear();
            empty_ring();
            index() = int32_t(next() % 3);
            for (int step = 0; step < 24; ++step) {
                image_global<uint8_t>(0x026ec224) = next() % 8 == 0;
                const uint64_t what = next() % 4;
                if (what < 2)
                    for (uint64_t n = next() % (next() % 16 == 0 ? 600 : 6); n; --n)
                        release(next() % 6 ? int32_t(next() % 100000) : -1, int32_t(next() % 27) - 2);
                else if (what == 2)
                    side ? free_released_render_objects() : reinterpret_cast<D1_GAME_ABI void (*)()>(free_original)();
                else
                    side ? advance_released_render_objects() : reinterpret_cast<D1_GAME_ABI void (*)()>(advance_original)();
            }
            log[side] = g_log + std::to_string(index());
            memory[side].assign(list(0), list(0) + kRingBytes);
        }
        *freed += g_freed.size(), g_freed.clear();
        if (log[0] != log[1] || memory[0] != memory[1]) {
            g_report = "--- original\n" + log[0] + "\n--- ours\n" + log[1];
            return c + 1;
        }
    }
    return 0;
}

// Frames of 1 to 12 ticks, each tick as the stages run it: free, release, move on. What a frame gives up is freed at the
// start of the next one, never within it. enhanced = 0 runs the faithful ones, which must fail that.
extern "C" uint64_t probe_frames(int enhanced, uint64_t frames) {
    image_global<uint8_t>(0x026ec224) = 0;
    empty_ring();
    g_seed = 77, g_freed.clear();
    FrameTime& time = image_global<FrameTime>(0x026c6fd8);
    image_global<int32_t>(0x026c7048) = 0;
    std::vector<int32_t> given_up, last;
    int32_t object = 0;
    uint64_t wrong = 0;
    for (uint64_t f = 0; f < frames; ++f) {
        const uint64_t ticks = 1 + next() % 12;
        given_up.clear();
        for (uint64_t t = 0; t < ticks; ++t) {
            time.first_pass = t == 0, time.last_pass = t + 1 == ticks;
            g_freed.clear();
            enhanced ? free_released_render_objects_enhanced() : free_released_render_objects();
            wrong += g_freed != (t == 0 ? last : std::vector<int32_t>());
            for (uint64_t n = next() % 5; n; --n) release(++object, 0), given_up.push_back(object);
            enhanced ? advance_released_render_objects_enhanced() : advance_released_render_objects();
        }
        last = given_up;
    }
    return wrong;
}
