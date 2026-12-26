// Visibility list insertion at 00837380. Names are proposed.
#pragma once

#include "d1/image.h"
#include <cstddef>
#include <cstring>
#include <emmintrin.h>

namespace d1::engine::gfx::visibility {
struct List {
    int32_t capacity;
    int32_t unknown;
    uint8_t* items;
    int64_t count;
};
static_assert(sizeof(List) == 0x18 && offsetof(List, count) == 0x10);

using Append = D1_GAME_ABI void(uint8_t*, const uint8_t*, const uint8_t*, uint32_t, uint32_t, List*);

template<class T> inline T read(const uint8_t* src) {
    T result;
    std::memcpy(&result, src, sizeof result);
    return result;
}

inline void accumulate(uint8_t* counters, const uint8_t* increments, int begin) {
    for (int i = begin; i < 19; ++i) {
        uint16_t value = read<uint16_t>(counters + 2*i) + increments[i];
        std::memcpy(counters + 2*i, &value, sizeof value);
    }
}

// The original tests the sign of the difference. An unordered difference
// selects the supplied radius at 00837447 and 0083749e.
inline float radius_floor(float floor, float radius) {
    return floor - radius >= 0.f ? floor : radius;
}

using Store = D1_GAME_ABI void(uint8_t*, const uint32_t*, const uint8_t*, const uint8_t*, uint32_t, float);

// 0083eb90. Keep the order of reads and writes even for overlapping
// inputs. Both final qwords are read before either one is written.
template<class T> inline void copy_field(uint8_t* dst, const uint8_t* src) {
    const T v = read<T>(src);
    std::memcpy(dst, &v, sizeof v);
}

inline __m128i store_item(uint8_t* item, const uint32_t* id, const uint8_t* object,
                           const uint8_t* sphere, float distance) {
    copy_field<uint32_t>(item + 24, reinterpret_cast<const uint8_t*>(id));
    item[28] = object[4];
    copy_field<uint32_t>(item + 16, object);
    copy_field<__m128i>(item, sphere);
    std::memcpy(item + 20, &distance, 4);
    item[47] = object[23];
    copy_field<uint16_t>(item + 45, object + 21);
    const auto counts = read<__m128i>(object + 5);
    std::memcpy(item + 29, &counts, sizeof counts);
    return counts;
}

template<auto StoreAndAdd>
inline void append(uint8_t* state, const uint8_t* sphere, const uint8_t* view,
                   uint32_t flags, uint32_t id, List* list) {
    if (list->capacity == list->count || id == UINT32_MAX) return;
    const uint32_t stride = image_global<uint32_t>(0x026e6030);
    const auto* object = image_global<const uint8_t*>(0x026e6028) + (id & 0x1fff) * stride;
    const auto* camera = read<const uint8_t*>(view + 0x458);
    using Distance = D1_GAME_ABI float(const uint8_t*, const uint8_t*);
    const float distance = game_function<Distance>(0x00813000)(camera, sphere);
    const int type = read<int8_t>(object + 4);
    const uint32_t mask = read<uint32_t>(view + 0x444 + (type >> 5)*4);
    if ((mask >> (type & 31)) & 1) {
        const float radius = read<float>(sphere + 12);
        const float scale = read<float>(view + (type == 8 ? 0x448 : 0x44c));
        if (distance - read<float>(view + 0x450) > radius_floor(1.f, radius)*scale ||
            read<float>(camera + 0x4dc) > radius) return;
    } else if (type == 15) {
        const float radius = read<float>(sphere + 12);
        if (distance > radius_floor(.75f, radius)*read<float>(view + 0x454)) return;
    }
    const auto index = list->count++;
    uint8_t* item = list->items + index*0x30;
    StoreAndAdd(state + 0xf0, item, &id, object, sphere, flags & 0xff, distance);
}
}  // namespace d1::engine::gfx::visibility
