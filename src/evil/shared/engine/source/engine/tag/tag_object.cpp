// tag_object_free (include/engine/tag/tag_object.h), as the original does it. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/tag/tag_object.h"

namespace d1::engine {
namespace {
// the container the table at 01ad5000 holds at index i (its entries at its own +0, each +0x10 bytes)
uint64_t container(uint16_t i) {
    const uint64_t table = kImageBase + 0x01ad5000;
    return table + *reinterpret_cast<const uint64_t*>(table) + uint64_t(i) * *reinterpret_cast<const uint64_t*>(table + 0x10);
}
}  // namespace

D1_GAME_ABI void tag_object_free(uint64_t object, uint32_t header) {
    int found = -1;
    for (uint32_t i = 1;; ++i) {
        const uint64_t c = image_global<uint64_t>(0x0254edd0 + uint64_t(i - 1) * 0x18);
        found = -1;
        if (c) {
            const uint64_t lo = *reinterpret_cast<const uint64_t*>(c + 0x30);
            if (lo <= object) found = lo + *reinterpret_cast<const uint32_t*>(c + 0x50) <= object ? -1 : int(i - 1);
        }
        if (i > 3 || found != -1) break;
    }
    if (found != -1) {
        game_function<D1_GAME_ABI void(uint64_t, uint64_t)>(0x000b0620)(
            container(image_global<uint16_t>(0x0254edd0 + uint64_t(found) * 0x18 + 8)), object);
        return;
    }
    const uint64_t heap = image_global<uint64_t>(0x0254edc0);
    const uint64_t block = game_function<D1_GAME_ABI uint64_t(uint64_t, uint64_t)>(0x000b1fd0)(heap, object);
    const uint64_t bytes = game_function<D1_GAME_ABI uint64_t(uint64_t, uint64_t)>(0x000b1b00)(heap, block);
    image_global<uint64_t>(0x025799e0 + uint64_t(header >> 16 & 0xFF) * 0x18 + 0x10) -= bytes;
    game_function<D1_GAME_ABI void(uint64_t, uint64_t)>(0x000b1950)(container(image_global<uint16_t>(0x0254edb8)), block);
}
D1_FAITHFUL(000cd9e0, tag_object_free);

}  // namespace d1::engine
