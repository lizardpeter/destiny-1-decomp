// bench_object_draw.py. Warm animation data, four rendered frames to a tick.
// Measure both revisions in both orders with the same source poses and timing.
#include <chrono>
#include "object_draw_probe.cpp"

namespace d1::omaha {
extern decltype(component_bones_enhanced) component_bones_before;
extern decltype(skinned_extract_make_enhanced) skinned_extract_make_before;
}

extern "C" bool time_bones(unsigned n, unsigned split, unsigned pairs, unsigned calls, bool cold, uint64_t* samples) {
    const ComponentRef component = make_component(false);
    const BoneRange head{0, 1, uint8_t(split ? split : n), 0}, tail{1, uint8_t(split + 1), uint8_t(n - split), 0};
    Transform result[2][256] = {}, poses[16][256];
    for (int t = 0; t < 16; ++t)
        for (unsigned i = 1; i <= n; ++i) poses[t][i] = bone_at(t, i);
    g_answer = 1, g_used[0] = 0, g_size[0] = 0x200;
    for (unsigned pair = 0; pair < pairs; ++pair) {
        RenderObject render{42, pair + n * 1000, {}, 1};
        for (unsigned order = 0; order < 2; ++order) {
            const unsigned old = order ^ (pair & 1);
            const auto make = old ? skinned_extract_make_before : skinned_extract_make_enhanced;
            const auto bones = old ? component_bones_before : component_bones_enhanced;
            const auto reset = [&] {
                g_allocations = 0, g_log.clear();
                SkinnedExtract* r = make(&render, g_memory, g_frame, false);
                if (!r) return false;
                r->bones = 256, r->bone = result[old];
                return true;
            };
            if (!reset()) return false;
            const auto step = [&](unsigned frame) {
                g_ticks = frame >> 2, g_behind = 1.0f - (frame & 3) * 0.25f;
                if (!(frame & 3)) std::memcpy(g_bones + 1, poses[g_ticks & 15] + 1, n * sizeof(Transform));
                bones(&component, &head, 0, result[old] + 1);
                if (split) bones(&component, &tail, 0, result[old] + tail.first);
            };
            using Clock = std::chrono::steady_clock;
            Clock::duration elapsed{};
            if (cold) {
                // A new object in the slot each time. Exclude record allocation,
                // count the call to the bone provider and a timer read.
                for (unsigned i = 0; i < calls; ++i) {
                    ++render.object;
                    if (!reset()) return false;
                    const auto start = Clock::now();
                    step(i);
                    elapsed += Clock::now() - start;
                }
            } else {
                for (unsigned i = 0; i < 8; ++i) step(i);
                const auto start = Clock::now();
                for (unsigned i = 0; i < calls; ++i) step(i + 8);
                elapsed = Clock::now() - start;
            }
            samples[old * pairs + pair] = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
        }
        if (std::memcmp(result[0], result[1], sizeof result[0])) return false;
    }
    return true;
}
