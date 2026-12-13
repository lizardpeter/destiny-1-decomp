// The probe for verify_file_async.py / verify_file_async_enhanced.py: the reconstruction of 00081cd0 (faithful
// and enhanced) and recorders for its two callees, the slot sweep (00081d20) and the slot fill (00082140), over
// a device in probe memory. The recorders model what the sweep and the fill do to the parts of the device the
// service loop reads (slot states and buffers, the ring's count, the pending count, the free read buffers),
// from the case's seed and their call counts, so both sides see the same answers as long as they make the same
// calls.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/io/file_async.h"

namespace {
uint64_t g_log[1 << 14];
uint32_t g_log_n;
uint64_t g_seed;
uint32_t g_count[4];
bool g_paused;  // the sweep stops before its first slot (dev+0x28 == 1 with a slot to issue)
alignas(64) d1::engine::FileAsyncDevice g_dev;
uint8_t g_buffers[4];  // what the read-buffer pointers point at

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < (1u << 14)) g_log[g_log_n++] = x;
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
uint64_t state_word() {  // (logged: what the service loop's next decision rests on)
    uint64_t w = uint64_t(g_dev.count) | uint64_t(g_dev.head) << 8 | uint64_t(uint32_t(g_dev.pending_count)) << 16;
    for (int i = 0; i < 4; ++i) w |= uint64_t(g_dev.slots[i].state & 7) << (40 + i * 3) | uint64_t(g_dev.slots[i].buffer != nullptr) << (52 + i);
    return w;
}
void** take_buffer() {
    for (void*& b : g_dev.read_buffers)
        if (b) return &b;
    return nullptr;
}
void put_buffer(void* p) {
    for (void*& b : g_dev.read_buffers)
        if (!b) { b = p; return; }
}

// 00081d20 as far as the service loop sees it: from the head, each slot in use advances. A slot to decompress
// (3) takes a free buffer if it has none (none free: it waits); one holding a buffer whose jobs are done gives
// the buffer back and finishes (5). Reading slots (2) may finish their read (-> 3). Finished slots at the head
// retire. A paused device stops before its first slot.
D1_GAME_ABI void r_sweep(d1::engine::FileAsyncDevice* d) {
    const uint32_t call = g_count[0]++;
    log({1, uint64_t(d == &g_dev), state_word()});
    if (g_paused) return;
    for (int i = 0; i < d->count; ++i) {
        d1::engine::FileAsyncSlot& s = d->slots[(d->head + i) % d->slot_capacity];
        const uint64_t r = mix(1, call, i);
        if (s.state == 2 && r % 3 == 0) s.state = 3;
        else if (s.state == 3 && !s.buffer) {
            if (void** b = take_buffer()) s.buffer = *b, *b = nullptr;
        } else if (s.state == 3 && s.buffer && r % 2 == 0) {
            put_buffer(s.buffer), s.buffer = nullptr, s.state = 5;
        }
    }
    while (d->count && d->slots[d->head].state == 5) {
        d->slots[d->head].state = 0;
        d->head = (d->head + 1) % d->slot_capacity;
        --d->count;
    }
}
// 00082140: pending requests into free slots (state 2: reading).
D1_GAME_ABI void r_fill(d1::engine::FileAsyncDevice* d) {
    const uint32_t call = g_count[1]++;
    log({2, uint64_t(d == &g_dev), state_word()});
    while (d->count < d->slot_capacity && d->pending_count > 0 && mix(2, call, d->count) % 5) {
        d->slots[(d->head + d->count) % d->slot_capacity].state = 2;
        ++d->count, --d->pending_count;
    }
}
}  // namespace

namespace d1::engine {
D1_GAME_ABI bool file_async_service_slots(FileAsyncDevice* d);
}

extern "C" {
uint64_t probe_hook(int i) { return i == 0 ? uint64_t(&r_sweep) : uint64_t(&r_fill); }
uint64_t probe_dev() { return uint64_t(&g_dev); }
uint64_t probe_dev_size() { return sizeof g_dev; }
uint64_t probe_buffer(int i) { return uint64_t(&g_buffers[i]); }
void probe_case(uint64_t seed, int paused) {
    g_seed = seed, g_log_n = 0, g_paused = paused != 0;
    std::memset(g_count, 0, sizeof g_count);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, uint64_t(g_log_n) * 8);
    return g_log_n;
}
uint8_t recon(uint64_t d) { return d1::engine::file_async_service_slots(reinterpret_cast<d1::engine::FileAsyncDevice*>(d)); }
}
