// Byte ring and sequence window, inferred from 00078ce0..00079310.
#include <bit>
#include <cstddef>
#include "d1/image.h"

namespace d1::engine {
namespace {
struct ByteRing {
    uint32_t unknown_00;
    int32_t capacity;
    uintptr_t displacement;
    int32_t head;
    int32_t used;

    uintptr_t data() const {
        return displacement ? reinterpret_cast<uintptr_t>(&displacement) + displacement : 0;
    }
};
static_assert(offsetof(ByteRing, capacity) == 4 && offsetof(ByteRing, displacement) == 8);
static_assert(offsetof(ByteRing, head) == 0x10 && offsetof(ByteRing, used) == 0x14);

struct SequenceWindow {
    uint8_t enabled;
    uint8_t pad[3];
    int32_t capacity;
    int32_t latest;
    int32_t consumed;
    int32_t slots;
    int32_t first;
    int32_t count;
};
static_assert(offsetof(SequenceWindow, capacity) == 4 && offsetof(SequenceWindow, latest) == 8);
static_assert(offsetof(SequenceWindow, consumed) == 0xc && offsetof(SequenceWindow, slots) == 0x10);
static_assert(offsetof(SequenceWindow, first) == 0x14 && offsetof(SequenceWindow, count) == 0x18);

int32_t add(int32_t a, int32_t b) { return std::bit_cast<int32_t>(uint32_t(a) + uint32_t(b)); }
int32_t sub(int32_t a, int32_t b) { return std::bit_cast<int32_t>(uint32_t(a) - uint32_t(b)); }

void copy_bytes(uintptr_t to, uintptr_t from, int32_t bytes) {
    game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(
        reinterpret_cast<void*>(to), reinterpret_cast<const void*>(from), uint64_t(bytes));
}

void read_at(const ByteRing* ring, int32_t index, int32_t bytes, void* out) {
    if (!out) return;
    const auto dst = reinterpret_cast<uintptr_t>(out);
    const int32_t tail = sub(ring->capacity, index);
    const int32_t first = tail < bytes ? tail : bytes;
    if (first > 0) copy_bytes(dst, ring->data() + index, first);
    const int32_t rest = sub(bytes, first);
    if (rest > 0) copy_bytes(dst + first, ring->data(), rest);
}

D1_GAME_ABI void byte_ring_init(ByteRing* ring, int32_t capacity, void* data) {
    ring->capacity = capacity;
    ring->displacement = data ? reinterpret_cast<uintptr_t>(data) - reinterpret_cast<uintptr_t>(&ring->displacement) : 0;
    ring->head = ring->used = 0;
}
D1_FAITHFUL(00078ce0, byte_ring_init);

D1_GAME_ABI void byte_ring_detach(ByteRing* ring) {
    ring->capacity = 0;
    ring->displacement = 0;
}
D1_FAITHFUL(00078d20, byte_ring_detach);

D1_GAME_ABI bool byte_ring_empty(const ByteRing* ring) { return !ring->used; }
D1_FAITHFUL(00078d70, byte_ring_empty);

D1_GAME_ABI bool byte_ring_fits(const ByteRing* ring, int32_t bytes) {
    return add(ring->used, bytes) <= ring->capacity;
}
D1_FAITHFUL(00078d80, byte_ring_fits);

D1_GAME_ABI int32_t byte_ring_append(ByteRing* ring, int32_t bytes, const void* data) {
    if (add(ring->used, bytes) > ring->capacity) return -1;
    const int32_t index = add(ring->head, ring->used) % ring->capacity;
    if (bytes > 0) {
        const auto src = reinterpret_cast<uintptr_t>(data);
        const int32_t tail = sub(ring->capacity, index);
        const int32_t first = tail < bytes ? tail : bytes;
        if (first > 0) copy_bytes(ring->data() + index, src, first);
        const int32_t rest = sub(bytes, first);
        if (rest > 0) copy_bytes(ring->data(), src + first, rest);
    }
    ring->used = add(ring->used, bytes);
    return index;
}
D1_FAITHFUL(00078db0, byte_ring_append);

D1_GAME_ABI void byte_ring_read(const ByteRing* ring, int32_t index, int32_t bytes, void* out) {
    read_at(ring, index, bytes, out);
}
D1_FAITHFUL(00078e80, byte_ring_read);

D1_GAME_ABI int32_t byte_ring_pop(ByteRing* ring, int32_t bytes, void* out) {
    const int32_t old = ring->head;
    read_at(ring, old, bytes, out);
    ring->head = add(ring->head, bytes) % ring->capacity;
    ring->used = sub(ring->used, bytes);  // B0324: assumes caller checked availability.
    return old;
}
D1_FAITHFUL(00078f20, byte_ring_pop);

D1_GAME_ABI int32_t sequence_window_size(const SequenceWindow* w) { return sub(w->latest, w->consumed); }
D1_FAITHFUL(00079230, sequence_window_size);

D1_GAME_ABI bool sequence_window_full(const SequenceWindow* w) { return sub(w->latest, w->consumed) >= w->capacity; }
D1_FAITHFUL(00079240, sequence_window_full);

D1_GAME_ABI bool sequence_window_empty(const SequenceWindow* w) { return w->latest == w->consumed; }
D1_FAITHFUL(00079250, sequence_window_empty);

D1_GAME_ABI int32_t sequence_window_next(const SequenceWindow* w) { return add(w->consumed, 1); }
D1_FAITHFUL(00079270, sequence_window_next);

D1_GAME_ABI int32_t sequence_window_index(const SequenceWindow* w, int32_t sequence) {
    if (sequence <= w->consumed || sequence > w->latest) return -1;
    const int32_t offset = sub(sub(sequence, 1), w->consumed);
    return add(offset, w->count ? w->first : -1) % w->capacity;
}
D1_FAITHFUL(00079290, sequence_window_index);

D1_GAME_ABI void sequence_window_reset(SequenceWindow* w, uint8_t enabled, int32_t sequence) {
    w->latest = w->consumed = sequence;
    w->first = w->count = 0;
    w->enabled = enabled;
}
D1_FAITHFUL(000792c0, sequence_window_reset);

D1_GAME_ABI int32_t sequence_window_consume(SequenceWindow* w, int32_t sequence) {
    const int32_t n = sub(sequence, w->consumed);
    if (n <= 0) return n;
    int32_t result = n;
    if (n <= w->count) {
        const int32_t advanced = add(w->first, n);
        result = advanced / w->slots;  // quotient left in EAX by idiv
        w->first = advanced % w->slots;
        w->count -= n;
    }
    w->consumed = sequence;
    return result;
}
D1_FAITHFUL(000792e0, sequence_window_consume);

D1_GAME_ABI void sequence_window_extend(SequenceWindow* w, int32_t sequence) {
    if (sequence <= w->latest) return;
    w->count = add(w->count, sub(sequence, w->latest));
    w->latest = sequence;
}
D1_FAITHFUL(00079310, sequence_window_extend);
}  // namespace
}  // namespace d1::engine
