#include "engine/gfx/visibility_records.h"

namespace d1::engine::gfx::visibility {
namespace {
D1_GAME_ABI __attribute__((target("avx"))) uint32_t visibility_filter_records(
    uint32_t planes, uint32_t shift, uint32_t notify, const Records* records, const __m128* direction,
    uint32_t channels, const uint32_t* layers, const PackedRenderPlanes* view_planes, const void* occlusion,
    const uint8_t* view, uint8_t* state) {
    const unsigned mode = filter_mode(planes, shift, notify, occlusion);
    if (mode > 15) return 0;
    const auto count = records->count;
    uint32_t passed = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& r = records->data[i];
        if (!selected(r, uint8_t(channels), layers)) continue;
        const auto* b = &r.bounds;
        RenderBounds moved;
        // Cases 0..7 ignore all three secondary options.
        if (mode >= 8) {
            if (mode & 4) {
                moved = shifted(r, direction);
                b = &moved;
            }
            if (!game_function<decltype(packed_bounds_visible)>(0x00832ab0)(view_planes, b)) continue;
            if (occlusion && !occlusion_passes(occlusion, *b)) continue;
        }
        submit(r, *b, view, state, mode);
        ++passed;
    }
    return passed;
}
D1_FAITHFUL(0083d2c0, visibility_filter_records);

using Begin = D1_GAME_ABI void(uint64_t*, uint64_t*);
using End = D1_GAME_ABI void(uint64_t*);
using Live = D1_GAME_ABI bool(const uint8_t*);

D1_GAME_ABI void visibility_walk(const SceneRecords* scene, Job* job, const void*) {
    uint64_t whole[2], inner[2];
    game_function<Begin>(0x008326e0)(whole, job->flags & 2 ? job->timing : nullptr);
    const auto flags = job->flags;
    const bool live = scene->entry != -1 &&
        game_function<Live>(0x008387f0)(scene->entries + 36 * scene->entry);
    const bool notify = (job->flags & 1) && job->kind == 3;
    if (notify) game_function<Channel>(0x007c9830)(18);
    job->unknown508 = job->considered = job->passed = 0;
    if (job->flags & 2) job->considered = scene->spans[0].count + scene->spans[1].count;
    game_function<Begin>(0x008326e0)(inner, job->flags & 2 ? job->timing + 1 : nullptr);

    const bool test = !scene->skip_planes && !(flags & 4) && !(job->flags & 32);
    const auto* query = live ? job->occlusion : nullptr;
    const auto direction = _mm_and_ps(job->direction, image_global<__m128>(0x016639b0));
    const auto* p = job->planes.planes;
    PackedRenderPlanes packed{{{p[0], p[1], p[2], p[3]}, {p[4], p[5], p[5], p[5]}}};
    for (auto& g : packed.groups) _MM_TRANSPOSE4_PS(g.x, g.y, g.z, g.offset);

    // The third span still updates the lists and groups. Its return
    // value is deliberately absent from the job's passed total.
    const auto run = [&](unsigned i, bool planes, bool shift) {
        return game_function<Filter>(0x0083d2c0)(planes, shift, notify, &scene->spans[i], &direction,
            job->channels, &job->layers, &packed, query, reinterpret_cast<const uint8_t*>(job) + offsetof(Job, view),
            reinterpret_cast<uint8_t*>(job) + offsetof(Job, lists));
    };
    job->passed += run(0, test, false);
    job->passed += run(1, test, true);
    run(2, false, false);
    game_function<End>(0x008326f0)(inner);
    if (job->flags & 2) {
        uint32_t first = 0, second = 0;
        game_function<CountExtra>(0x0083be90)(scene, &job->planes, 1, &first, &second);
        job->extra = second;
    }
    game_function<End>(0x008326f0)(whole);
}
D1_FAITHFUL(0083ceb0, visibility_walk);
}  // namespace
}  // namespace d1::engine::gfx::visibility
