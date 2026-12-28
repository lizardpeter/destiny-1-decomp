// The release of render objects (008046a0, 00803cc0), include/engine/gfx/render_object_release.h. Verified by
// tests/replay/verify_render_object_release.py. The file path is a proposal (docs/source-tree.md); the names are made up
// (records/names.tsv).
#include "engine/gfx/render_object_release.h"

#include <cstddef>

namespace d1::engine {
namespace {

struct ReleasedObject {
    ReleasedObject* next;
    int32_t render_object;  // -1: none
    int32_t feature;        // which feature renderer's
};
static_assert(sizeof(ReleasedObject) == 0x10);

// The heads are lock-free: the game's own functions push (000f2160) and take the whole list (000f2280).
struct alignas(16) ListHead { uint8_t bytes[0x10]; };
struct ReleaseList {
    ReleasedObject entries[0x200];
    ListHead released;     // +0x2000
    ListHead unused;       // +0x2010
    uint8_t unknown_2020[0x20];
};
static_assert(sizeof(ReleaseList) == 0x2040);

ReleaseList& list_at(int32_t index) { return (&image_global<ReleaseList>(0x026e6160))[int64_t(index)]; }
int32_t& ring_index() { return image_global<int32_t>(0x026ec220); }

ReleasedObject* take_all(ListHead& head) { return game_function<D1_GAME_ABI ReleasedObject*(ListHead*)>(0x000f2280)(&head); }
void push(ListHead& head, ReleasedObject* entry) {
    game_function<D1_GAME_ABI void(ListHead*, ReleasedObject*)>(0x000f2160)(&head, entry);
}

struct FeatureRenderer {
    uint8_t unknown_00[0x80];
    D1_GAME_ABI void (*free_render_object)(int32_t feature, int32_t* render_object);  // +0x80
};
FeatureRenderer* feature_renderer(int32_t feature) {
    return game_function<D1_GAME_ABI FeatureRenderer*(int32_t)>(0x00805a60)(feature);
}

}  // namespace

D1_GAME_ABI void free_released_render_objects() {
    if (image_global<uint8_t>(0x026ec224)) return;
    ReleaseList& list = list_at((ring_index() + 2) % 3);
    // The list has the newest first: turned round, the oldest goes first.
    ReleasedObject* oldest = nullptr;
    for (ReleasedObject* entry = take_all(list.released); entry;) {
        ReleasedObject* const next = entry->next;
        entry->next = oldest;
        oldest = entry;
        entry = next;
    }
    while (oldest) {
        if (oldest->render_object != -1 && oldest->feature >= 0 && oldest->feature < image_global<uint8_t>(0x026ec2e8))
            if (FeatureRenderer* const renderer = feature_renderer(oldest->feature))
                renderer->free_render_object(oldest->feature, &oldest->render_object);
        ReleasedObject* const next = oldest->next;
        push(list.unused, oldest);
        oldest = next;
    }
}
D1_FAITHFUL(008046a0, free_released_render_objects);

D1_GAME_ABI void advance_released_render_objects() {
    ring_index() = (ring_index() + 1) % 3;
    ReleaseList& list = list_at(ring_index());
    for (ReleasedObject* entry = take_all(list.released); entry;) {
        ReleasedObject* const next = entry->next;
        push(list.unused, entry);
        entry = next;
    }
}
D1_FAITHFUL(00803cc0, advance_released_render_objects);

}  // namespace d1::engine
