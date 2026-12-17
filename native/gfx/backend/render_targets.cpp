// The native backend's render targets (render_targets.h).
#include "render_targets.h"

#include <atomic>
#include <memory>

namespace d1::nb {
namespace {
std::atomic<uint64_t> g_record0{0};
std::atomic<uint32_t> g_fill[kRecords];
std::atomic<uint32_t> g_format[kRecords];
std::atomic<uint32_t> g_device_colour[kDevices][4], g_device_depth[kDevices];
std::atomic<uint64_t> g_generation{0};
const std::unique_ptr<std::atomic<uintptr_t>[]> g_image = std::make_unique<std::atomic<uintptr_t>[]>(uint64_t(kRecords) * kFills);
}  // namespace

void place_records(uint64_t record0) { g_record0.store(record0, std::memory_order_release); }
uint64_t records() { return g_record0.load(std::memory_order_acquire); }

uint32_t begin_fill(uint32_t id) {
    if (id >= kRecords) return 0;
    const uint32_t f = (g_fill[id].load(std::memory_order_relaxed) + 1) & (kFills - 1);
    g_image[uint64_t(id) * kFills + f].store(0, std::memory_order_relaxed);
    g_fill[id].store(f, std::memory_order_release);
    return f;
}
uint32_t fill_for(uint32_t id, uintptr_t img, bool target_fill) {
    const uint32_t cur = current_fill(id);
    return !target_fill && (image(id, cur) & ~uintptr_t(3)) == (img & ~uintptr_t(3)) ? cur : begin_fill(id);
}
uint32_t current_fill(uint32_t id) { return id < kRecords ? g_fill[id].load(std::memory_order_acquire) : 0; }
void set_image(uint32_t id, uint32_t fill, uintptr_t image) {
    if (id >= kRecords) return;
    g_image[uint64_t(id) * kFills + (fill & (kFills - 1))].store(image, std::memory_order_release);
    g_generation.fetch_add(1, std::memory_order_release);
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
uint32_t block_fill_ref(const void* colour_block) {
    const uint64_t r0 = records(), p = reinterpret_cast<uint64_t>(colour_block);
    if (!r0 || p < r0 + kColourBlock || p >= r0 + kRecords * kRecordBytes || (p - r0 - kColourBlock) % kRecordBytes) return kNoFill;
    return fill_ref(uint32_t((p - r0 - kColourBlock) / kRecordBytes));
}
uintptr_t image_of(uint32_t ref) { return ref == kNoFill ? 0 : image(ref & 0xFF, ref >> 8); }

void set_format(uint32_t id, uint32_t code) { if (id < kRecords) g_format[id].store(code, std::memory_order_relaxed); }
uint32_t format(uint32_t id) { return id < kRecords ? g_format[id].load(std::memory_order_relaxed) : 0; }

}  // namespace d1::nb
