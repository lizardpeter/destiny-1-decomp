// Probe for tag_class_callbacks.cpp (tests/replay/verify_tag_class_callbacks.py): a recorder in place of the
// registration (000e7b00), and of the native sampler entry the enhanced function's callback calls.
#include <cstdint>

#include "engine/gfx/tag_class_callbacks.h"

namespace {
struct Call { uint64_t id, mask, flag, callback; } g_calls[16];
uint32_t g_n;
void* g_loaded;
D1_GAME_ABI void record(uint32_t id, const uint32_t* mask, uint32_t flag, uint64_t callback) {
    if (g_n < 16) g_calls[g_n++] = {id, *mask, flag, callback};
}
}  // namespace

namespace d1 {
void native_sampler_loaded(void* descriptor) { g_loaded = descriptor; }
void* guest_thread_pointer() { return nullptr; }
namespace engine::gfx { D1_GAME_ABI void graphics_tag_classes_register_enhanced(); }
}  // namespace d1

extern "C" {
uint64_t probe_hook() { return reinterpret_cast<uint64_t>(&record); }
uint32_t probe_take(uint64_t* out) {
    const uint32_t n = g_n;
    for (uint32_t i = 0; i < n; ++i) out[i * 4] = g_calls[i].id, out[i * 4 + 1] = g_calls[i].mask, out[i * 4 + 2] = g_calls[i].flag, out[i * 4 + 3] = g_calls[i].callback;
    g_n = 0;
    return n;
}
void recon() { d1::engine::gfx::graphics_tag_classes_register(); }
void recon_enhanced() { d1::engine::gfx::graphics_tag_classes_register_enhanced(); }
uint64_t probe_event(uint64_t callback, uint32_t event, uint32_t tag, uint8_t* data) {
    g_loaded = nullptr;
    reinterpret_cast<d1::engine::gfx::TagClassCallback*>(callback)(event, tag, data);
    return reinterpret_cast<uint64_t>(g_loaded);
}
}
