// c_fragment_ring_buffer in the out-of-space diagnostic at 00075f40.
// Proposed field and function names. See tests/replay/verify_fragment_ring.py.
#include "d1/image.h"

#include <atomic>
#include <cstddef>

namespace d1::engine::fragment_ring {
namespace {
struct Frame {
    uint64_t unknown00;
    uint32_t start, end, room;
    uint8_t unknown14[12];
    uint32_t wrap_at, skipped;
    uint64_t unknown28;
};
static_assert(sizeof(Frame) == 0x30 && offsetof(Frame, wrap_at) == 0x20);

struct Window { uint32_t generation, start, end; };

struct View {
    uint8_t* data;
    uint32_t size, state, generation_limit, unknown14;
    Frame* frames;
    uint32_t current, policy;
    Window windows[2];
};
static_assert(sizeof(View) == 0x40 && offsetof(View, windows) == 0x28);

struct Ring {
    // Low to high: 31-bit write position, publishing flag, window selection, 31-bit read position.
    uint64_t cursor, unknown08;
    View view;
    const char* name;
    uint32_t frame_count;
    uint32_t history[128];
    uint32_t peak, average, unknown264;
    uint64_t owner;
    uint32_t unknown270, capacity, flag278, unknown27c, samples;
    uint16_t flag284;
    uint8_t unknown286[10];
};
static_assert(sizeof(Ring) == 0x290 && offsetof(Ring, view) == 0x10);
static_assert(offsetof(Ring, peak) == 0x25c && offsetof(Ring, owner) == 0x268);
static_assert(offsetof(Ring, samples) == 0x280);

struct Allocation { uint8_t* data; uint32_t size, used; };
struct Report {
    uint8_t* data;
    uint32_t start, end, skipped, size, room, used, wrap_at, average, peak, reserved;
};
static_assert(sizeof(Report) == 0x30 && sizeof(Allocation) == 0x10);

constexpr uint32_t kPosition = 0x7fffffff;
constexpr uint64_t kPublishing = 1ull << 31;
constexpr uint64_t kWindow = 1ull << 32;
uint32_t window(uint64_t cursor) { return (cursor >> 32) & 1; }
uint64_t align128(uint64_t n) { return (n + 127) & ~127ull; }

void zero(void* p, uint64_t n) {
    game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(p, 0, n);
}

void initialise(Ring* r, uint64_t bytes, uint32_t count, uint32_t id, const char* name) {
    zero(r, sizeof(*r));
    auto& v = r->view;
    r->name = name;
    r->frame_count = count;
    v.policy = 0;
    v.generation_limit = 0x10000;
    const auto stride = align128(bytes);
    const auto total = count * (stride + sizeof(Frame)) + 128;
    auto* storage = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(total, id);
    zero(storage, total);
    v.frames = static_cast<Frame*>(storage);
    v.data = reinterpret_cast<uint8_t*>(align128(reinterpret_cast<uintptr_t>(storage) + count * sizeof(Frame)));
    v.size = static_cast<uint32_t>(count * stride);
    r->capacity = v.size;
    v.state = 1;
    r->owner = image_global<uint64_t>(0x015b6068);
    r->flag284 = 0;
}

void report_full(const Ring& r, const View& v, uint32_t bytes, uint32_t end, uint32_t limit) {
    const auto* msg = &image_global<char>(0x0160fc10);
    const auto used = end - v.frames[v.current].start;
    const auto budget = v.size / r.frame_count;
    using Handler = D1_GAME_ABI void(int, const char*, ...);
    if (auto* handler = image_global<Handler*>(0x01a231f0)) {
        handler(0, msg, r.name, bytes, budget, used, limit - end, r.peak);
    } else {
        game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(msg, r.name, bytes, budget, used, limit - end, r.peak);
        __builtin_trap();  // The original deliberately faults on a write to address 1.
    }
}

void wait_for_space() {
    auto* ticks = game_function<D1_GAME_ABI int64_t()>(0x00068e80);
    const auto start = static_cast<uint64_t>(ticks());
    const auto interval = game_function<D1_GAME_ABI int64_t()>(0x00068ea0)() >> 4;
    const auto deadline = static_cast<int64_t>(start + interval);
    while (ticks() < deadline) {}
}
}  // namespace

D1_GAME_ABI void fragment_ring_init(Ring* r, uint64_t bytes, uint32_t count, uint32_t id, const char* name) {
    initialise(r, bytes, count, id, name);
}
D1_FAITHFUL(00075870, fragment_ring_init);

D1_GAME_ABI void fragment_ring_init_ex(Ring* r, uint32_t, uint64_t bytes, uint32_t count,
                                       uint32_t id, const char* name) {
    initialise(r, bytes, count, id, name);
}
D1_FAITHFUL(00075940, fragment_ring_init_ex);

D1_GAME_ABI void fragment_ring_clear(Ring* r) { zero(r, sizeof(*r)); }
D1_FAITHFUL(00075a10, fragment_ring_clear);

D1_GAME_ABI void fragment_ring_publish(Ring* r, uint64_t* sample) {
    auto& v = r->view;
    std::atomic_ref cursor(r->cursor);
    auto old = *sample;
    uint32_t offset = 0;
    // Rebase once, even if the caller's sample turns out to be stale.
    if ((old & kPosition) > v.size * 6u) {
        offset = v.size * 4u;
        for (uint32_t i = 0; i < r->frame_count; ++i) {
            v.frames[i].start -= offset;
            v.frames[i].end -= offset;
        }
    }
    uint64_t pending;
    do {
        const uint32_t low = uint32_t(old) - offset;
        const uint32_t high = uint32_t(old >> 33) - offset;
        pending = low | kPublishing | (old & kWindow) | (uint64_t(high) << 33);
    } while (!cursor.compare_exchange_strong(old, pending));

    auto& next = v.windows[window(old) ^ 1];
    const auto generation = std::atomic_ref(v.windows[window(old)].generation).load(std::memory_order_relaxed) + 1;
    std::atomic_ref next_generation(next.generation);
    next_generation.store(generation, std::memory_order_relaxed);
    next_generation.store(generation == v.generation_limit ? 0 : generation, std::memory_order_relaxed);
    next.start = pending & kPosition;
    next.end = pending >> 33;
    std::atomic_thread_fence(std::memory_order_seq_cst);

    uint64_t result;
    do {
        result = (pending & ~kPublishing) ^ kWindow;
    } while (!cursor.compare_exchange_strong(pending, result));
    *sample = result;
}
D1_FAITHFUL(00075a40, fragment_ring_publish);

D1_GAME_ABI void fragment_ring_advance(Ring* r) {
    std::atomic_ref cursor(r->cursor);
    auto sample = cursor.load(std::memory_order_relaxed);
    game_function<decltype(fragment_ring_publish)>(0x00075a40)(r, &sample);
    auto& v = r->view;
    v.frames[v.current].end = v.windows[window(sample)].start;
    v.current = (v.current + 1) % r->frame_count;
    const auto& frame = v.frames[v.current];
    const auto high = uint64_t(frame.end) << 33;
    while (!cursor.compare_exchange_strong(sample, (sample & 0x1ffffffffull) | high)) {}

    const auto used = (frame.end - frame.start + v.size) % v.size;
    if (used > r->peak) r->peak = used;
    r->history[r->samples & 127] = used;
    uint64_t sum = 0;
    uint32_t count = 0;
    for (uint32_t n : r->history) {
        sum += n;
        if (n) ++count;
    }
    if (count) r->average = static_cast<uint32_t>(sum / count);
    ++r->samples;
}
D1_FAITHFUL(00075b90, fragment_ring_advance);

D1_GAME_ABI void fragment_ring_begin(Ring* r) {
    auto& v = r->view;
    const auto& w = v.windows[window(std::atomic_ref(r->cursor).load(std::memory_order_relaxed))];
    auto& frame = v.frames[v.current];
    frame.start = w.start;
    frame.end = w.end + v.size;
    frame.room = frame.end - frame.start;
    frame.wrap_at = frame.skipped = 0;
    r->flag278 = 1;
    r->owner = game_function<D1_GAME_ABI uint64_t()>(0x000f7c30)();
    v.state = 2;
}
D1_FAITHFUL(00075cd0, fragment_ring_begin);

D1_GAME_ABI void fragment_ring_end(Ring* r) {
    r->view.state = 1;
    r->owner = image_global<uint64_t>(0x015b6068);
    game_function<decltype(fragment_ring_advance)>(0x00075b90)(r);
}
D1_FAITHFUL(00075d90, fragment_ring_end);

D1_GAME_ABI bool fragment_ring_reserve(Ring* r, uint64_t bytes, View* v,
                                        uint32_t* offset, uint32_t* generation) {
    std::atomic_ref cursor(r->cursor);
    auto old = cursor.load(std::memory_order_relaxed);
    for (;;) {
        const uint32_t start = old & kPosition;
        uint32_t end = (old + bytes) & kPosition;
        uint32_t skipped = 0;
        // B0319: an exact fit at the boundary also skips the tail.
        if (start % v->size > end % v->size) {
            skipped = v->size - start % v->size;
            end = (end + skipped) & kPosition;
        }
        const uint32_t limit = v->size + uint32_t(old >> 33);
        if (static_cast<int32_t>(end) > static_cast<int32_t>(limit)) {
            if (v->policy == 2) {
                *offset = 0;
                return false;
            }
            if (v->policy == 0) report_full(*r, *v, static_cast<uint32_t>(bytes), end, limit);
            wait_for_space();
            old = cursor.load(std::memory_order_relaxed);
            continue;
        }
        if (!cursor.compare_exchange_strong(old, (old & ~uint64_t(kPosition)) | end)) continue;
        if (generation) {
            const auto id = std::atomic_ref(v->windows[window(old)].generation).load(std::memory_order_relaxed)
                          + uint32_t((old & kPublishing) != 0);
            *generation = id == v->generation_limit ? 0 : id;
        }
        if (skipped) {
            auto& frame = v->frames[static_cast<int32_t>(v->current)];
            frame.wrap_at = start + skipped;
            frame.skipped = skipped;
            frame.unknown28 = 0;
        }
        *offset = start + skipped;
        return true;
    }
}
D1_FAITHFUL(00075dd0, fragment_ring_reserve);

D1_GAME_ABI Allocation* fragment_ring_alloc(Allocation* out, Ring* r, uint64_t bytes, uint32_t,
                                             uint32_t, uint32_t, uint32_t* generation) {
    const auto size = (static_cast<uint32_t>(bytes) + 15) & ~15u;
    uint32_t offset;
    if (game_function<decltype(fragment_ring_reserve)>(0x00075dd0)(r, size, &r->view, &offset, generation)) {
        *out = {r->view.data + offset % r->view.size, size, 0};
    } else {
        *out = {};
    }
    return out;
}
D1_FAITHFUL(00076040, fragment_ring_alloc);

D1_GAME_ABI uint32_t fragment_ring_report(Ring* r, Report* out) {
    *out = {};
    auto& v = r->view;
    const auto& f = v.frames[(v.current + r->frame_count - 1) % r->frame_count];
    out->start = f.start;
    out->end = f.end;
    out->skipped = f.skipped;
    out->wrap_at = f.wrap_at;
    out->data = v.data;
    out->size = v.size;
    out->room = f.room;
    out->average = r->average;
    out->peak = r->peak;
    const auto extent = f.end + v.size - f.start;
    out->used = extent % v.size;
    return extent / v.size;  // Preserve the quotient left in EAX.
}
D1_FAITHFUL(000760e0, fragment_ring_report);

}  // namespace d1::engine::fragment_ring
