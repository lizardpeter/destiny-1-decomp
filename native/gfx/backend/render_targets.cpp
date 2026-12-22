// The native backend's render targets (render_targets.h).
#include "render_targets.h"

#include <algorithm>
#include <atomic>
#include <memory>

namespace d1::nb {
namespace {
std::atomic<uint32_t> g_fill[kRecords];
std::atomic<uint32_t> g_slice[kRecords];
std::atomic<uint32_t> g_device_colour[kDevices][4], g_device_depth[kDevices];
alignas(64) std::atomic<uint64_t> g_generation{0};  // (read by every draw: apart from what fills write)
alignas(64) char g_after_generation[64];
const std::unique_ptr<std::atomic<uintptr_t>[]> g_image = std::make_unique<std::atomic<uintptr_t>[]>(uint64_t(kRecords) * kFills);
const std::unique_ptr<std::atomic<uint32_t>[]> g_view = std::make_unique<std::atomic<uint32_t>[]>(uint64_t(kRecords) * kFills);
const std::unique_ptr<std::atomic<uint32_t>[]> g_sampled = std::make_unique<std::atomic<uint32_t>[]>(uint64_t(kRecords) * kFills);
}  // namespace

uint32_t begin_fill(uint32_t id) {
    if (id >= kRecords) return 0;
    // (never fill 0: a reference to it would be the plain record id, which an engine field uses for no target)
    const uint32_t f = std::max((g_fill[id].load(std::memory_order_relaxed) + 1) & (kFills - 1), 1u);
    g_image[uint64_t(id) * kFills + f].store(0, std::memory_order_relaxed);
    g_sampled[uint64_t(id) * kFills + f].store(0, std::memory_order_relaxed);
    g_fill[id].store(f, std::memory_order_release);
    g_slice[id].store(0, std::memory_order_relaxed);  // (a new fill renders every slice)
    return f;
}
uint32_t current_fill(uint32_t id) { return id < kRecords ? g_fill[id].load(std::memory_order_acquire) : 0; }
void set_image(uint32_t id, uint32_t fill, uintptr_t image) {
    if (id >= kRecords) return;
    g_sampled[uint64_t(id) * kFills + (fill & (kFills - 1))].store(0, std::memory_order_relaxed);  // (its view goes with it)
    g_image[uint64_t(id) * kFills + (fill & (kFills - 1))].store(image, std::memory_order_release);
    g_generation.fetch_add(1, std::memory_order_release);
}
void set_view(uint32_t id, uint32_t fill, uint32_t v) {
    if (id < kRecords) g_view[uint64_t(id) * kFills + (fill & (kFills - 1))].store(v, std::memory_order_release);
}
uint32_t view(uint32_t id, uint32_t fill) {
    return id < kRecords ? g_view[uint64_t(id) * kFills + (fill & (kFills - 1))].load(std::memory_order_acquire) : 0;
}
void set_sampled(uint32_t id, uint32_t fill, uint32_t v) {
    // (a slot bound before its fill had this view takes it at its context's next draw: generation)
    if (id < kRecords && g_sampled[uint64_t(id) * kFills + (fill & (kFills - 1))].exchange(v, std::memory_order_acq_rel) != v)
        g_generation.fetch_add(1, std::memory_order_release);
}
uint32_t sampled(uint32_t id, uint32_t fill) {
    return id < kRecords ? g_sampled[uint64_t(id) * kFills + (fill & (kFills - 1))].load(std::memory_order_acquire) : 0;
}
uint64_t generation() { return g_generation.load(std::memory_order_acquire); }

void set_device_targets(int device, const uint32_t* colour_fields, uint32_t depth_field) {
    if (device < 0 || device >= kDevices) return;
    for (int i = 0; i < 4; ++i) g_device_colour[device][i].store(fill_ref_of(colour_fields[i]), std::memory_order_relaxed);
    g_device_depth[device].store(fill_ref_of(depth_field), std::memory_order_relaxed);
}
uint32_t device_colour(int device, int slot) {  // (0: never set)
    const uint32_t v = device >= 0 && device < kDevices && slot >= 0 && slot < 4 ? g_device_colour[device][slot].load(std::memory_order_relaxed) : 0;
    return v ? v : kNoFill;
}
uint32_t device_depth(int device) {
    const uint32_t v = device >= 0 && device < kDevices ? g_device_depth[device].load(std::memory_order_relaxed) : 0;
    return v ? v : kNoFill;
}
uintptr_t image(uint32_t id, uint32_t fill) {
    return id < kRecords ? g_image[uint64_t(id) * kFills + (fill & (kFills - 1))].load(std::memory_order_acquire) : 0;
}

uint32_t fill_ref(uint32_t id) { return id && id < kRecords ? current_fill(id) << 8 | id : kNoFill; }
uintptr_t image_of(uint32_t ref) { return ref == kNoFill ? 0 : image(ref & 0xFF, ref >> 8); }

void set_slice(uint32_t id, uint32_t code) { if (id < kRecords) g_slice[id].store(code, std::memory_order_relaxed); }
uint32_t slice(uint32_t id) { return id < kRecords ? g_slice[id].load(std::memory_order_relaxed) : 0; }

}  // namespace d1::nb
