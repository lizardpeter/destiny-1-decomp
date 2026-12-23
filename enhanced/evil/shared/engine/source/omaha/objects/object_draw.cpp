// P0137: the world is drawn between its last two ticks. Objects and their animation move once per simulation tick, 30 times a
// second, however many frames are drawn; here what drawing copies of an object each frame is its place, and its
// bones', between the last two ticks, at the same time as the view (engine/frame/between_ticks.h). Nothing the
// simulation reads changes: only the copies do.
//
// Not between ticks: the first time an object is seen, after a tick it was not drawn at, after a jump no movement explains
// (a teleport), and while every frame has a tick. Something seen in first person is placed on the view, which moves
// every frame by itself: only its bones are done.
//
// Also: no crash when a frame's memory is full; the object isn't drawn in that frame (B0272).
#include "omaha/objects/object_draw.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#include "engine/frame/between_ticks.h"

namespace d1::omaha {
namespace {

constexpr float kFurthest = 8.0f;  // units in a tick (240 a second): further is a teleport

// A place at the last two ticks: an even tick's and an odd one's.
struct Track {
    Transform at[2];
    uint32_t tick[2];

    void forget() { tick[0] = 1, tick[1] = 0; }  // (an even tick kept as odd: never asked for)
    void keep(uint32_t now, const Transform& t) { at[now & 1] = t, tick[now & 1] = now; }
    const Transform* before(uint32_t now) const { return tick[~now & 1] == now - 1 ? &at[~now & 1] : nullptr; }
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
    std::array<Track, 256> bone;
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
    const Transform* const before = r.track.before(now);
    if (const float behind = engine::ticks_behind(); before && behind > 0.0f && near(place, *before))
        go_back(&place, *before, behind);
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
        for (Track& b : s->bone) b.forget();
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
    const Transform* const before = s.root.before(now);
    if (!before) return;
    if (!near(*out, *before)) {
        s.jumped = now, s.has_jumped = true;
        return;
    }
    if (const float behind = engine::ticks_behind(); behind > 0.0f) go_back(out, *before, behind);
}
D1_ENHANCED(00354ef0, component_root_enhanced);

D1_GAME_ABI bool component_bones_enhanced(const ComponentRef* component, const BoneRange* range, uint8_t which,
                                          Transform* out) {
    const bool any = component_bones(component, range, which, out);
    if (!any || !t_record || out != t_record->bone + range->first) return any;
    Skinned& s = *t_skinned;
    if (range->first + range->count > std::min(t_record->bones, int32_t(s.bone.size()))) return any;
    const uint32_t now = engine::ticks_run();
    const float behind = s.has_jumped && s.jumped == now ? 0.0f : engine::ticks_behind();
    for (int i = 0; i < range->count; ++i) {
        Track& bone = s.bone[size_t(range->first + i)];
        bone.keep(now, out[i]);
        const Transform* const before = bone.before(now);
        if (before && behind > 0.0f && near(out[i], *before)) go_back(&out[i], *before, behind);
    }
    return any;
}
D1_ENHANCED(00354d60, component_bones_enhanced);

}  // namespace d1::omaha
