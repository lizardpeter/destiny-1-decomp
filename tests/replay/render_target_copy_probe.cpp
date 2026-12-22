// The probe for verify_render_target_copy.py: the device layer's enhanced target binding and copies
// (enhanced/.../gfx/device_context.cpp, P0024, P0062, P0089, P0090) with their native calls logged.
#include <cstring>
#include <initializer_list>

#include "device_lists.h"
#include "engine/gfx/device_context.h"
#include "engine/gfx/render_target_records.h"

namespace {
uint64_t g_log[256];
uint32_t g_n;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_n < 256) g_log[g_n++] = x;
}
D1_GAME_ABI void viewport(void*, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float, float) { log({10, x, y, w, h}); }
}  // namespace

namespace d1 {
bool native_render_target_bound(uint32_t reference) { return reference % 3 == 1; }
void native_render_target_copy(uint64_t, uint32_t src, uint32_t dst) { log({1, src, dst}); }
void native_compute_copy(uint64_t, uint32_t src, int32_t sx, int32_t sy, int32_t w, int32_t h, uint32_t dst, int32_t dx, int32_t dy) {
    log({2, src, uint32_t(sx), uint32_t(sy), uint32_t(w), uint32_t(h), dst, uint32_t(dx), uint32_t(dy)});
}
void native_gpu_flush_targets(uint64_t, const void* const*, const uint32_t*, int, uint32_t depth) { log({3, depth}); }
void device_list_targets(uint64_t, const uint32_t* r, uint32_t depth) { log({4, r[0], r[1], r[2], r[3], depth}); }
void device_list_new_pass(uint64_t) {}
void native_ctx_shaders(uint64_t, const void*, const void*) {}
namespace engine::gfx {
D1_GAME_ABI void set_render_targets_enhanced(GfxDevice*, const RenderTargetSet*);
D1_GAME_ABI void copy_texture_enhanced(GfxDevice*, const void*, const RenderTargetRegs*);
D1_GAME_ABI void copy_depth_enhanced(GfxDevice*, const DepthTargetRegs*, const DepthTargetRegs*);
D1_GAME_ABI void resolve_depth_enhanced(GfxDevice*, const DepthTargetRegs*, const DepthTargetRegs*);
D1_GAME_ABI void compute_copy_enhanced(GfxDevice*, const void*, int32_t, int32_t, int32_t, int32_t, const void*, int32_t, int32_t);
D1_GAME_ABI bool decompress_target_enhanced(GfxDevice*, const RenderTargetRegs*, uint32_t);
}  // namespace engine::gfx
}  // namespace d1

using namespace d1::engine::gfx;
extern "C" {
uint32_t probe_log(uint64_t* out) {
    const uint32_t n = g_n;
    std::memcpy(out, g_log, n * 8), g_n = 0;
    return n;
}
uint64_t probe_viewport() { return uint64_t(&viewport); }
uint32_t probe_device_bytes() { return sizeof(GfxDevice); }
uint32_t probe_set_bytes() { return sizeof(RenderTargetSet); }
void targets(void* device, void* set, const uint32_t* in, void* context, uint32_t* out) {
    auto* d = static_cast<GfxDevice*>(device);
    auto* s = static_cast<RenderTargetSet*>(set);
    d->context = static_cast<GfxContext*>(context);
    for (int i = 0; i < 4; ++i) s->enabled[i] = in[i], s->target_flags[i] = in[4 + i];
    s->depth_enabled = in[8], s->depth_record = in[9], s->width = uint16_t(in[10]), s->height = uint16_t(in[11]);
    set_render_targets_enhanced(d, s);
    for (int i = 0; i < 4; ++i) out[i] = d->target_flags[i], out[4 + i] = std::memcmp(&d->targets[i], &s->targets[i], sizeof d->targets[i]) == 0;
    out[8] = std::memcmp(&d->depth, &s->depth, sizeof d->depth) == 0;
}
void copy(int which, void* device, const uint32_t* a, const uint32_t* b, const int32_t* r) {
    auto* d = static_cast<GfxDevice*>(device);
    if (which == 0) copy_texture_enhanced(d, a, reinterpret_cast<const RenderTargetRegs*>(b));
    if (which == 1) copy_depth_enhanced(d, reinterpret_cast<const DepthTargetRegs*>(a), reinterpret_cast<const DepthTargetRegs*>(b));
    if (which == 2) resolve_depth_enhanced(d, reinterpret_cast<const DepthTargetRegs*>(a), reinterpret_cast<const DepthTargetRegs*>(b));
    if (which == 3) compute_copy_enhanced(d, a, r[0], r[1], r[2], r[3], b, r[4], r[5]);
    if (which == 4) log({5, decompress_target_enhanced(d, reinterpret_cast<const RenderTargetRegs*>(a), 0)});
}
}
