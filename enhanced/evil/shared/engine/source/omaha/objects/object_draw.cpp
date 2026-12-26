// P0137: the world is drawn between its last two ticks. Objects and their animation move once per simulation tick, 30 times a
// second, however many frames are drawn; here what drawing copies of an object each frame is its place, and its
// bones', between the last two ticks, at the same time as the view (engine/frame/between_ticks.h). Nothing the
// simulation reads changes: only the copies do.
//
// Not between ticks: the first time an object is seen, when it was not drawn for some ticks, and after a jump no movement
// explains (a teleport). Something seen in first person is placed on the view, which moves every frame by itself: only
// its bones are done.
//
// Also: no crash when a frame's memory is full; the object isn't drawn in that frame (B0272).
#include "omaha/objects/object_draw.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <immintrin.h>

#include "engine/frame/between_ticks.h"

namespace d1::omaha {
namespace {

constexpr float kFurthest = 8.0f;      // units between two frames' ticks: further is a teleport
constexpr uint32_t kLongestGap = 12;   // ticks: an object not drawn for longer starts anew

// A place at the last two ticks it was drawn at.
struct Track {
    Transform at[2];
    uint32_t tick[2];
    int newest = 0, count = 0;

    void forget() { count = 0; }
    void keep(uint32_t now, const Transform& t) {
        if (count && tick[newest] != now) newest ^= 1, count = 2;
        else if (!count) count = 1;
        at[newest] = t, tick[newest] = now;
    }
    // The one before, and by how much of the way back to it a frame `behind` ticks behind the newest is; none when it is long
    // ago. (They are more than a tick apart when a frame had several.)
    const Transform* before(uint32_t now, float behind, float* back) const {
        if (count < 2) return nullptr;
        const uint32_t apart = now - tick[newest ^ 1];
        if (apart == 0 || apart > kLongestGap) return nullptr;
        *back = behind / float(apart);
        return &at[newest ^ 1];
    }
};

bool near(const Transform& a, const Transform& b) {
    float square = 0;
    for (int i = 0; i < 3; ++i) square += (a.position[i] - b.position[i]) * (a.position[i] - b.position[i]);
    return square <= kFurthest * kFurthest;  // (false for what isn't a number)
}

// From `now` back towards `before`, by `behind` (0 to 1).
void go_back(Transform* now, const Transform& before, float behind) {
    float dot = 0, square = 0;
    for (int i = 0; i < 4; ++i) dot += now->rotation[i] * before.rotation[i];
    const float a = 1.0f - behind, b = dot < 0 ? -behind : behind;
    float rotation[4];
    for (int i = 0; i < 4; ++i)
        rotation[i] = a * now->rotation[i] + b * before.rotation[i], square += rotation[i] * rotation[i];
    if (square > 1e-6f) {
        const float unit = 1.0f / std::sqrt(square);
        for (int i = 0; i < 4; ++i) now->rotation[i] = rotation[i] * unit;
    }
    for (int i = 0; i < 3; ++i) now->position[i] -= (now->position[i] - before.position[i]) * behind;
    now->scale -= (now->scale - before.scale) * behind;
}

// P0156. Each row is one bone's quaternion followed by its position and scale.
// Turning the 8x8 block on its diagonal puts the same component of eight bones
// in one register. The same transpose brings the results back to the record.
#define BONES_AVX2 __attribute__((target("avx2")))
BONES_AVX2 inline void transpose(__m256 (&v)[8]) {
    __m256 pairs[8], groups[8];
#pragma GCC unroll 8
    for (int i = 0; i < 8; i += 2) {
        pairs[i] = _mm256_unpacklo_ps(v[i], v[i + 1]);
        pairs[i + 1] = _mm256_unpackhi_ps(v[i], v[i + 1]);
    }
#pragma GCC unroll 8
    for (int i = 0; i < 8; i += 4) {
        groups[i] = _mm256_shuffle_ps(pairs[i], pairs[i + 2], 0x44);
        groups[i + 1] = _mm256_shuffle_ps(pairs[i], pairs[i + 2], 0xee);
        groups[i + 2] = _mm256_shuffle_ps(pairs[i + 1], pairs[i + 3], 0x44);
        groups[i + 3] = _mm256_shuffle_ps(pairs[i + 1], pairs[i + 3], 0xee);
    }
#pragma GCC unroll 8
    for (int i = 0; i < 4; ++i) {
        v[i] = _mm256_permute2f128_ps(groups[i], groups[i + 4], 0x20);
        v[i + 4] = _mm256_permute2f128_ps(groups[i], groups[i + 4], 0x31);
    }
}

BONES_AVX2 void go_back_eight(Transform* out, const Transform* before, __m256 t) {
    __m256 a[8], b[8];
    std::memcpy(a, out, sizeof a);
    std::memcpy(b, before, sizeof b);
    transpose(a);
    transpose(b);
    const __m256 zero = _mm256_setzero_ps(), one = _mm256_set1_ps(1.0f);
    __m256 distance = zero, dot = zero, square = zero;
#pragma GCC unroll 8
    for (int i = 4; i < 7; ++i) {
        const __m256 d = _mm256_sub_ps(a[i], b[i]);
        distance = _mm256_add_ps(distance, _mm256_mul_ps(d, d));
    }
    const __m256 close = _mm256_and_ps(_mm256_cmp_ps(t, zero, _CMP_GT_OQ),
                                       _mm256_cmp_ps(distance, _mm256_set1_ps(kFurthest * kFurthest), _CMP_LE_OQ));
    if (!_mm256_movemask_ps(close)) return;
#pragma GCC unroll 8
    for (int i = 4; i < 8; ++i) {
        const __m256 d = _mm256_sub_ps(a[i], b[i]);
        a[i] = _mm256_blendv_ps(a[i], _mm256_sub_ps(a[i], _mm256_mul_ps(d, t)), close);
    }
    // Keep the order of additions in go_back, including the sign choice at dot == 0.
#pragma GCC unroll 8
    for (int i = 0; i < 4; ++i) dot = _mm256_add_ps(dot, _mm256_mul_ps(a[i], b[i]));
    const __m256 sign = _mm256_and_ps(_mm256_cmp_ps(dot, zero, _CMP_LT_OQ), _mm256_set1_ps(-0.0f));
    const __m256 left = _mm256_sub_ps(one, t), right = _mm256_xor_ps(sign, t);
#pragma GCC unroll 8
    for (int i = 0; i < 4; ++i) {
        b[i] = _mm256_add_ps(_mm256_mul_ps(left, a[i]), _mm256_mul_ps(right, b[i]));
        square = _mm256_add_ps(square, _mm256_mul_ps(b[i], b[i]));
    }
    const __m256 use = _mm256_and_ps(close, _mm256_cmp_ps(square, _mm256_set1_ps(1e-6f), _CMP_GT_OQ));
    const __m256 unit = _mm256_div_ps(one, _mm256_sqrt_ps(_mm256_blendv_ps(one, square, use)));
#pragma GCC unroll 8
    for (int i = 0; i < 4; ++i) a[i] = _mm256_blendv_ps(a[i], _mm256_mul_ps(b[i], unit), use);
    transpose(a);
    std::memcpy(out, a, sizeof a);
}

// Like Track, but with all the latest poses next to one another and all the
// previous poses next to one another. Multiple draws of the same tick must
// replace only the latest pose. Neither history ever receives a blended pose.
struct BoneTracks {
    Transform latest[256], prior[256];
    uint32_t tick[256] = {}, previous[256] = {};
    std::array<int32_t, 256> count = {};

    // A range can overlap a previous range or be drawn in pieces. Batch bones
    // that all advance or all stay on this tick. Their prior ticks can differ.
    BONES_AVX2 bool draw_batch(int i, Transform* out, uint32_t tick_now, float behind) {
        const __m256i now = _mm256_set1_epi32(int(tick_now));
        const __m256i have = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(count.data() + i));
        const __m256i when = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(tick + i));
        const __m256i two = _mm256_set1_epi32(2);
        const int same = _mm256_movemask_epi8(_mm256_cmpeq_epi32(now, when));
        const int empty = _mm256_movemask_epi8(_mm256_cmpeq_epi32(have, _mm256_setzero_si256()));
        bool blend = false;
        if (empty == -1) {
            const __m256i one = _mm256_set1_epi32(1);
            std::memcpy(tick + i, &now, sizeof now);
            std::memcpy(count.data() + i, &one, sizeof one);
        } else if (empty || (same && same != -1)) {
            return false;
        } else if (!same) {
            std::memcpy(prior + i, latest + i, 8 * sizeof(Transform));
            std::memcpy(previous + i, &when, sizeof when);
            std::memcpy(tick + i, &now, sizeof now);
            std::memcpy(count.data() + i, &two, sizeof two);
            blend = true;
        } else {
            const int ready = _mm256_movemask_epi8(_mm256_cmpeq_epi32(have, two));
            if (ready && ready != -1) return false;
            blend = ready == -1;
        }
        std::memcpy(latest + i, out, 8 * sizeof(Transform));
        if (blend && behind > 0) draw_eight(i, out, now, behind);
        return true;
    }

    BONES_AVX2 void draw_eight(int i, Transform* out, __m256i now, float behind) const {
        const __m256i old = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(previous + i));
        const __m256i apart = _mm256_sub_epi32(now, old);
        // Like Track::before, accept only unsigned differences in [1, kLongestGap].
        const __m256i valid = _mm256_and_si256(_mm256_cmpgt_epi32(apart, _mm256_setzero_si256()),
                                              _mm256_cmpgt_epi32(_mm256_set1_epi32(kLongestGap + 1), apart));
        if (!_mm256_movemask_epi8(valid)) return;
        const __m256 periods = _mm256_cvtepi32_ps(_mm256_max_epi32(apart, _mm256_set1_epi32(1)));
        const __m256 t = _mm256_div_ps(_mm256_set1_ps(behind), periods);
        go_back_eight(out, prior + i, _mm256_and_ps(_mm256_castsi256_ps(valid), t));
    }

    void draw(Transform* out, int first, int n, uint32_t now, float behind) {
        for (int i = first; i < first + n;) {
            if (first + n - i >= 8 && draw_batch(i, out, now, behind)) {
                i += 8, out += 8;
                continue;
            }
            if (count[i] && tick[i] != now) {
                prior[i] = latest[i], previous[i] = tick[i], count[i] = 2;
            } else if (!count[i]) count[i] = 1;
            latest[i] = *out, tick[i] = now;
            const uint32_t apart = now - previous[i];
            if (count[i] == 2 && apart && apart <= kLongestGap && behind > 0 && near(*out, prior[i])) {
                const float back = behind / float(apart);
                if (back > 0) go_back(out, prior[i], back);
            }
            ++i, ++out;
        }
    }
};
#undef BONES_AVX2

// ---- rigid objects, by their place in the object table. Several views and render objects may ask for one at once.
struct Rigid {
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    uint32_t object = ~0u;
    Track track;
};
Rigid g_rigid[0x2000];

// ---- skinned ones, by their place in the render object table: each copied once a frame, by one thread
struct Skinned {
    uint64_t object = ~0ull;
    uint32_t jumped = 0;  // the tick of its last teleport
    bool has_jumped = false;
    Track root;
    BoneTracks bone;
};
std::atomic<Skinned*> g_skinned[0x2000];  // (made when first seen, kept)

// The record this thread is filling. What the component's functions are asked for goes into it, or isn't for drawing.
thread_local SkinnedExtract* t_record;
thread_local Skinned* t_skinned;

}  // namespace

D1_GAME_ABI float* object_matrix_enhanced(float* out, uint32_t object) {
    Transform place;
    object_place(&place, object);
    Rigid& r = g_rigid[object & 0x1fff];
    while (r.busy.test_and_set(std::memory_order_acquire)) {}  // (a few loads and stores)
    const uint32_t now = engine::ticks_run();
    if (r.object != object) r.object = object, r.track.forget();
    r.track.keep(now, place);
    float back;
    const Transform* const before = r.track.before(now, engine::ticks_behind(), &back);
    if (before && back > 0.0f && near(place, *before)) go_back(&place, *before, back);
    r.busy.clear(std::memory_order_release);
    transform_matrix(out, place);
    return out;
}
D1_ENHANCED(002dde50, object_matrix_enhanced);

D1_GAME_ABI SkinnedExtract* skinned_extract_make_enhanced(const RenderObject* object, void* memory, uint8_t* frame,
                                                          bool more) {
    SkinnedExtract* const record = skinned_extract_make_with(object, memory, frame, more, true);
    t_record = record;
    if (!record) return nullptr;
    std::atomic<Skinned*>& slot = g_skinned[object->handle & 0x1fff];
    Skinned* s = slot.load(std::memory_order_acquire);
    const uint64_t which = uint64_t(object->object) << 32 | object->handle;
    if (!s) slot.store(s = new Skinned, std::memory_order_release);
    if (s->object != which) {
        s->object = which, s->has_jumped = false;
        s->root.forget();
        s->bone.count.fill(0);
    }
    t_skinned = s;
    return record;
}
D1_ENHANCED(00893df0, skinned_extract_make_enhanced);

D1_GAME_ABI void component_root_enhanced(const ComponentRef* component, uint8_t which, Transform* out) {
    component_root(component, which, out);
    if (!t_record || out != &t_record->root || (which & kInFirstPerson)) return;
    Skinned& s = *t_skinned;
    const uint32_t now = engine::ticks_run();
    s.root.keep(now, *out);
    float back;
    const Transform* const before = s.root.before(now, engine::ticks_behind(), &back);
    if (!before) return;
    if (!near(*out, *before)) {
        s.jumped = now, s.has_jumped = true;
        return;
    }
    if (back > 0.0f) go_back(out, *before, back);
}
D1_ENHANCED(00354ef0, component_root_enhanced);

D1_GAME_ABI bool component_bones_enhanced(const ComponentRef* component, const BoneRange* range, uint8_t which,
                                          Transform* out) {
    const bool any = component_bones(component, range, which, out);
    if (!any || !t_record || out != t_record->bone + range->first) return any;
    Skinned& s = *t_skinned;
    if (range->first + range->count > std::min(t_record->bones, int32_t(s.bone.count.size()))) return any;
    const uint32_t now = engine::ticks_run();
    const float behind = s.has_jumped && s.jumped == now ? 0.0f : engine::ticks_behind();
    s.bone.draw(out, range->first, range->count, now, behind);
    return any;
}
D1_ENHANCED(00354d60, component_bones_enhanced);

}  // namespace d1::omaha
