// The 0x78-byte data array (signature 0x64407440) and its generation-tagged indices.
// Proposed names and path. See tests/replay/verify_data_array.py.
#include <cstddef>
#include <cstring>

#include "d1/image.h"

namespace d1::engine::containers {
namespace {
struct Allocator {
    struct Methods {
        using Allocate = D1_GAME_ABI void*(Allocator*, uint64_t);
        using Release = D1_GAME_ABI void(Allocator*, void*);
        Allocate* allocate;
        Release* release;
    };
    Methods* methods;
};

struct Array {
    uint8_t *bitmap, *data;
    uint64_t stride;
    int32_t extent;
    uint32_t unknown1c;
    char name[32];
    uint32_t signature;
    int32_t capacity;
    uint8_t alignment_bits, active;
    uint16_t flags;
    uint32_t unknown4c;
    Allocator* allocator;
    int32_t hint, count, peak;
    uint16_t generation, alternate;
    uint64_t data_offset, bitmap_offset;

    uint8_t* slot(int32_t i) const { return data + stride * uint64_t(i); }
    uint32_t word(int32_t i) const {
        uint32_t v;
        std::memcpy(&v, bitmap + (i >> 5) * 4, sizeof(v));
        return v;
    }
    bool occupied(int32_t i) const { return (word(i) >> (i & 31)) & 1; }
    void mark(int32_t i, bool set) {
        const uint32_t mask = 1u << (i & 31);
        const uint32_t v = set ? word(i) | mask : word(i) & ~mask;
        std::memcpy(bitmap + (i >> 5) * 4, &v, sizeof(v));
    }
};
static_assert(sizeof(Array) == 0x78 && offsetof(Array, extent) == 0x18 && offsetof(Array, name) == 0x20);
static_assert(offsetof(Array, capacity) == 0x44 && offsetof(Array, flags) == 0x4a);
static_assert(offsetof(Array, allocator) == 0x50 && offsetof(Array, hint) == 0x58);
static_assert(offsetof(Array, generation) == 0x64 && offsetof(Array, bitmap_offset) == 0x70);

struct Iterator { Array* array; uint32_t handle; int32_t index; };
static_assert(sizeof(Iterator) == 0x10 && offsetof(Iterator, index) == 12);

uint64_t bitmap_bytes(int32_t n) { return uint64_t(int32_t(uint32_t(n) + 31) >> 5) * 4; }

uint64_t required(int32_t count, uint64_t stride, uint32_t bits) {
    const uint32_t pad = (1u << (bits & 31)) - 1;
    return sizeof(Array) + pad + stride * uint64_t(count) + bitmap_bytes(count);
}

void* fill(void* p, int32_t byte, uint64_t bytes) {
    return game_function<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980)(p, byte, bytes);
}

uint8_t* initialise(Array* a, const char* name, int32_t count, uint64_t stride, uint32_t bits) {
    *a = {};
    game_function<D1_GAME_ABI char*(char*, const char*, uint64_t)>(0x00065030)(a->name, name, sizeof(a->name));
    a->capacity = count;
    a->stride = stride;
    a->alignment_bits = uint8_t(bits);
    a->signature = 0x64407440;
    a->active = 0;
    const uint64_t mask = uint32_t((1ull << (bits & 63)) - 1);
    const auto address = (uintptr_t(a) + sizeof(Array) + mask) & ~mask;
    a->bitmap = reinterpret_cast<uint8_t*>(address + uint64_t(count) * stride);
    a->bitmap_offset = uintptr_t(a->bitmap) - uintptr_t(a);
    a->data = reinterpret_cast<uint8_t*>(address);
    a->data_offset = address - uintptr_t(a);
    a->flags &= ~3u;
    return static_cast<uint8_t*>(fill(a->bitmap, 0, bitmap_bytes(count)));
}

uint16_t generation(const uint8_t* slot) {
    uint16_t v;
    std::memcpy(&v, slot, sizeof(v));
    return v;
}
void stamp(uint8_t* slot, uint16_t gen) { std::memcpy(slot, &gen, sizeof(gen)); }
uint32_t handle(const uint8_t* slot, int32_t index) {
    return uint32_t(generation(slot)) << 16 | uint32_t(index);
}

void clear_slot(uint8_t* slot, int32_t byte, uint64_t size) {
    if (size || (uintptr_t(slot) & 3)) fill(slot, byte, size);
}

uint32_t activate(Array* a, int32_t index, bool automatic) {
    auto* slot = a->slot(index);
    a->mark(index, true);
    a->count = int32_t(uint32_t(a->count) + 1);
    if (automatic) {
        if (a->count > a->peak) a->peak = a->count;
        a->hint = index + 1;
    }
    if (index >= a->extent) a->extent = index + 1;
    clear_slot(slot, 0, a->stride);
    const uint16_t gen = a->generation == 0xffff ? 0x8000 : a->generation;
    stamp(slot, gen);
    a->generation = uint16_t(gen + 1);
    return handle(slot, index);
}
}  // namespace

D1_GAME_ABI Array* data_array_create(const char* name, int32_t count, uint64_t stride, uint32_t bits, Allocator* alloc) {
    auto* a = static_cast<Array*>(alloc->methods->allocate(alloc, required(count, stride, bits)));
    if (a) {
        initialise(a, name, count, stride, bits);
        a->allocator = alloc;
        a->flags |= 4;
    }
    return a;
}
D1_FAITHFUL(00074240, data_array_create);

D1_GAME_ABI uint64_t data_array_required_bytes(int32_t count, uint64_t stride, uint32_t bits) {
    return required(count, stride, bits);
}
D1_FAITHFUL(000743d0, data_array_required_bytes);

D1_GAME_ABI uint8_t* data_array_init(Array* a, const char* name, int32_t count, uint64_t stride, uint32_t bits) {
    return initialise(a, name, count, stride, bits);
}
D1_FAITHFUL(00074400, data_array_init);

D1_GAME_ABI void data_array_destroy(Array* a) {
    auto* alloc = a->allocator;
    *a = {};
    if (alloc) alloc->methods->release(alloc, a);
}
D1_FAITHFUL(00074560, data_array_destroy);

D1_GAME_ABI void data_array_reset(Array* a) {
    a->extent = a->count = a->hint = 0;
    a->generation = generation(reinterpret_cast<const uint8_t*>(a->name)) | 0x8000;
    a->alternate = a->generation ^ 0x7fff;
    if (a->flags & 8) {
        const auto size = uint64_t(a->capacity) * a->stride;
        if (size <= 32 && !(uintptr_t(a->data) & 3) && !(size & 3)) {
            if (size) std::memset(a->data, 0xba, size);
        } else {
            fill(a->data, 0xba, size);
        }
    }
    for (int32_t i = 0; i < a->capacity; ++i) stamp(a->slot(i), 0);
    fill(a->bitmap, 0, bitmap_bytes(a->capacity));
}
D1_FAITHFUL(00074650, data_array_reset);

D1_GAME_ABI void data_array_enable(Array* a) {
    a->active = 1;
    game_function<decltype(data_array_reset)>(0x00074650)(a);
}
D1_FAITHFUL(00074640, data_array_enable);

D1_GAME_ABI void data_array_disable(Array* a) { a->active = 0; }
D1_FAITHFUL(00074740, data_array_disable);

D1_GAME_ABI void data_array_free(Array* a, uint32_t id) {
    // B0352: release takes only the low word, without the generation check of lookup.
    const int32_t index = uint16_t(id);
    auto* slot = a->slot(index);
    if (a->flags & 8) clear_slot(slot, 0xba, a->stride);
    a->mark(index, false);
    stamp(slot, 0);
    if (index < a->hint) a->hint = index;
    if (index + 1 == a->extent) {
        a->extent = index;
        while (a->extent > 0 && !generation(a->slot(a->extent - 1))) --a->extent;
    }
    a->count = int32_t(uint32_t(a->count) - 1);
}
D1_FAITHFUL(00074760, data_array_free);

D1_GAME_ABI uint32_t data_array_alloc(Array* a) {
    for (int32_t i = a->hint; i < a->extent; ++i) {
        if (!a->occupied(i)) return activate(a, i, true);
    }
    if (a->extent >= a->capacity || a->extent == -1) return UINT32_MAX;
    return activate(a, a->extent, true);
}
D1_FAITHFUL(00074820, data_array_alloc);

D1_GAME_ABI uint32_t data_array_alloc_at(Array* a, int32_t index) {
    if (index < 0 || index >= a->capacity || generation(a->slot(index))) return UINT32_MAX;
    // B0353: this path updates neither the free hint nor the recorded peak.
    return activate(a, index, false);
}
D1_FAITHFUL(00074930, data_array_alloc_at);

D1_GAME_ABI uint8_t* data_array_lookup(const Array* a, uint32_t id) {
    const int32_t index = uint16_t(id);
    if (id == UINT32_MAX || index >= a->extent) return nullptr;
    auto* slot = a->slot(index);
    const auto gen = generation(slot);
    return gen && gen == (id >> 16) ? slot : nullptr;
}
D1_FAITHFUL(00074a00, data_array_lookup);

D1_GAME_ABI uint8_t* data_array_at(const Array* a, int32_t index) {
    if (index < 0 || index >= a->extent) return nullptr;
    auto* slot = a->slot(index);
    return generation(slot) ? slot : nullptr;
}
D1_FAITHFUL(00074a30, data_array_at);

D1_GAME_ABI uint32_t data_array_handle(const Array* a, int32_t index) {
    return index == -1 ? UINT32_MAX : handle(a->slot(index), index);
}
D1_FAITHFUL(00074a60, data_array_handle);

D1_GAME_ABI void data_array_iter_begin(Iterator* it, Array* a) { *it = {a, UINT32_MAX, -1}; }
D1_FAITHFUL(00074a80, data_array_iter_begin);

D1_GAME_ABI uint8_t* data_array_iter_next(Iterator* it) {
    const auto* a = it->array;
    if (it->index >= -1) {
        for (int32_t i = it->index + 1; i < a->extent; ++i) {
            if (!a->occupied(i)) continue;
            it->index = i;
            auto* slot = a->slot(i);
            it->handle = handle(slot, i);
            return slot;
        }
    }
    it->index = a->capacity;
    it->handle = UINT32_MAX;
    return nullptr;
}
D1_FAITHFUL(00074a90, data_array_iter_next);

D1_GAME_ABI int32_t data_array_count(const Array* a) { return a->count; }
D1_FAITHFUL(00074b50, data_array_count);

D1_GAME_ABI int32_t data_array_extent(const Array* a) { return a->extent; }
D1_FAITHFUL(00074b60, data_array_extent);

D1_GAME_ABI Array* data_array_rebase(Array* a) {
    if (a) {
        a->data = a->data_offset ? reinterpret_cast<uint8_t*>(uintptr_t(a) + a->data_offset) : nullptr;
        a->bitmap = a->bitmap_offset ? reinterpret_cast<uint8_t*>(uintptr_t(a) + a->bitmap_offset) : nullptr;
    }
    return a;
}
D1_FAITHFUL(00074b70, data_array_rebase);

}  // namespace d1::engine::containers
