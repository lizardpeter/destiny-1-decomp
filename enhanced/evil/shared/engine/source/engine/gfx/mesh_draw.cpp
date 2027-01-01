// Enhanced mesh_draw (00845f10), P0148, P0158, P0214. In Earth patrol a call looks at some 230 instances of parts and draws 22. The
// original goes through them one by one and looks a mesh's data up as it needs it, most of it in memory no cache holds.
// Here the flags are tested 32 at a time, what is left is listed, and what the next draws read is fetched while the ones
// before them are made. Draws in a row that differ only in their matrix are handed over together (P0236); the device calls are
// otherwise the original's, in its order.
#include "engine/gfx/mesh_draw.h"

#include <immintrin.h>

#include <algorithm>
#include <climits>
#include <cstring>

#include "device_lists.h"
#include "engine/gfx/device_context.h"
#include "engine/tag/tag_handle.h"

namespace d1::engine::gfx {

namespace {
template <class F>
F* fn(uint64_t address) { return game_function<F>(address); }
template <class T>
const T* tag(int32_t handle) { return reinterpret_cast<const T*>(tag_data(handle)); }
constexpr uint32_t kTransformBlock = 0x2e;
constexpr uint8_t kNoStencil = 0x10;
constexpr size_t kFlags = 2048;

void ahead(const void* p) { __builtin_prefetch(p); }
// Where the table keeps a tag's own place (tag_data reads it first).
const uint8_t* tag_element(int32_t handle) {
    const uint32_t hi = uint32_t(handle >> 13), pool = hi & ((hi >> 18) | 0x3ffu);
    const uint8_t* const record = *image_global<const uint8_t* const*>(0x01a238a0) + uint64_t(pool) * 0x40;
    return *reinterpret_cast<const uint8_t* const*>(record + 0x10) + uint32_t(handle & 0x1fff) * *reinterpret_cast<const uint32_t*>(record + 0x30);
}
// A bit for each flag byte that lets its instance be drawn: (flag & mask) up to 0xb.
__attribute__((target("avx2"))) bool usable(const uint8_t* flags, size_t count, uint32_t mask, uint64_t* bits) {
    // Saturation keeps the sign bit set for every rejected value, including 0xff.
    const __m256i m = _mm256_set1_epi8(char(mask)), bias = _mm256_set1_epi8(0x80 - 12);
    uint64_t any = 0;
    for (size_t i = 0; i < count; i += 64) {
        const __m256i a = _mm256_and_si256(_mm256_load_si256(reinterpret_cast<const __m256i*>(flags + i)), m);
        const __m256i b = _mm256_and_si256(_mm256_load_si256(reinterpret_cast<const __m256i*>(flags + i + 32)), m);
        const uint32_t low = uint32_t(_mm256_movemask_epi8(_mm256_adds_epu8(a, bias)));
        const uint32_t high = uint32_t(_mm256_movemask_epi8(_mm256_adds_epu8(b, bias)));
        bits[i / 64] = ~(uint64_t(high) << 32 | low);
        any |= bits[i / 64];
    }
    return any != 0;
}

struct Draw {
    const MeshPart* part;
    const MeshStream* stream;
    uint32_t instance;
    uint8_t stencil;
};
}  // namespace

D1_GAME_ABI uint64_t mesh_draw_enhanced(const Mesh* mesh, RenderContext* context, uint64_t, const uint8_t* flags, uint32_t pass,
                                        const void* state, const void* visible, const uint8_t* renderer, uint32_t object, uint8_t occlusion) {
    // B0360 / P0173. Both filters take the count from the mesh itself.
    // Reject invalid lengths before touching the context or allocating a transform block.
    const size_t flag_count = size_t(mesh->flag_count);
    if (flag_count > kFlags) return 0;
    const Mesh::Pass* made = mesh->pass;
    for (int i = 0; made->pass != int8_t(pass); ++made)
        if (++i > 4) return 0;
    const uint8_t* extra = nullptr;  // the object's own vertex stream, if it has one
    if (pass == 0 && mesh->extra) {
        extra = image_global<const uint8_t*>(0x02709938) + (object & 0x1fff) * image_global<uint32_t>(0x02709940);
        if (*reinterpret_cast<const int32_t*>(extra + 8) == -1) extra = nullptr;
    }
    GfxDevice* const device = context->device;
    uint8_t* const c = reinterpret_cast<uint8_t*>(context);
    const uint32_t stencil_was = device->stencil_preset, reference_was = device->stencil_ref;
    auto* const transform = fn<D1_GAME_ABI uint8_t*(RenderContext*, uint32_t, uint64_t)>(0x0082b940)(context, kTransformBlock, 0x40);
    uint32_t zero = 0;
    fn<D1_GAME_ABI void(RenderContext*, uint32_t*)>(0x0082b900)(context, &zero);
    const uint8_t* const transforms = tag<uint8_t>(mesh->transforms);
    const uint32_t plain_stencil = c[0x15d1] & 0x80 ? c[0x15d1] & 0x7fu : 2u;
    alignas(32) uint8_t of[kFlags + 64];
    std::memcpy(of, flags, flag_count);
    const uint32_t mask = pass == 0xc ? 0xdf : 0x9f;
    if (pass > 0xc || !(0x1041u >> pass & 1))
        fn<D1_GAME_ABI void(const Mesh*, const void*, const void*, uint32_t, uint8_t*)>(0x00844d00)(mesh, state, visible, 0xffffff7f, of);
    if (occlusion && (pass == 0 || pass == 0xc))
        if (const void* const occluders = *reinterpret_cast<const void* const*>(renderer + 0x1fba8))
            fn<D1_GAME_ABI void(const Mesh*, const void*, const void*, uint32_t, uint8_t*)>(0x00844e40)(mesh, state, occluders, mask, of);
    std::memset(of + flag_count, 0xff, 64);  // (past the last flag: nothing)
    uint64_t bits[kFlags / 64];
    const size_t words = (flag_count + 63) / 64;
    const bool any = usable(of, flag_count, mask, bits);

    // What an instance's matrix goes to the vertex shader through (0081fe10): the slot of the scope for one.
    const int32_t scope_tag = (&image_global<int32_t>(0x02707ef0))[9];
    const uint8_t* const scope = scope_tag != -1 ? tag<uint8_t>(scope_tag) : nullptr;
    const uint32_t transform_slot = scope ? *reinterpret_cast<const uint32_t*>(scope + 0x120) : 0;

    // An empty mask needs no part tags, but still has to restore the device and close the transform block.
    const int32_t tags = any ? int32_t(made->parts.count) : 0;
    const auto* const list = reinterpret_cast<const int32_t*>(made->parts.data());
    const auto set_stream = fn<D1_GAME_ABI void(GfxDevice*, int32_t, uint32_t, uint32_t, uint32_t)>(0x007dec20);
    for (int32_t t = 0; t < tags; ++t) {
        const auto* const parts = tag<MeshParts>(list[t]);
        const auto* part = reinterpret_cast<const MeshPart*>(parts->parts.data());
        const auto* const end = part + std::max(int32_t(parts->parts.count), 0);
        const auto* const materials = reinterpret_cast<const MeshMaterial*>(reinterpret_cast<const uint8_t*>(&parts->materials.offset) + parts->materials.offset + 0x10);
        const auto* const streams = reinterpret_cast<const MeshStream*>(reinterpret_cast<const uint8_t*>(&parts->streams.offset) + parts->streams.offset + 0x10);
        const uint8_t* const stencils = &image_global<uint8_t>(0x01662980) + (pass == 0) * 0xaa;
        const MeshStream* bound = nullptr;
        uint32_t material_is = ~0u, layout_is = ~0u, prim = 3, instance = 0;
        uint8_t stencil_is = kNoStencil;
        bool ready = false, wanted = true;
#ifdef D1_DX12
        uint32_t patch_tag = 0;
#endif

        constexpr int kList = 64, kNext = 3;  // (how many draws ahead)
        const auto matrix_of = [&](const MeshPart* p, uint32_t i) { return transforms + int64_t(int32_t(p->transform + i)) * 0x40; };
        Draw draws[kList];
        while (part < end) {
            int n = 0;
            for (; part < end; ++part, instance = 0) {
                const uint32_t instances = std::max<uint32_t>(part->instances, 1);
                // A single instance (including a zero count) needs no bit scan to reject it.
                if (instances == 1 && (part->flags >= flag_count || (of[part->flags] & mask) > 0xb)) continue;
                while (instance < instances) {
                    const uint32_t at = part->flags + instance, word = at / 64;
                    if (word >= words) { instance = instances; break; }
                    const uint64_t rest = bits[word] >> (at % 64);
                    if (!rest) { instance += 64 - at % 64; continue; }
                    instance += uint32_t(__builtin_ctzll(rest));
                    if (instance >= instances) break;
                    if (n == kList) goto full;
                    const uint8_t stencil = stencils[(of[part->flags + instance] & mask) * 10 + streams[part->stream].kind];
                    if (stencil) {
                        const Draw& last = draws[n ? n - 1 : 0];
                        const MeshStream* const stream = streams + part->stream;
                        const uint8_t* const m = matrix_of(part, instance);
                        ahead(m), ahead(m + 0x30);
                        if (!n || last.stream != stream) ahead(tag_element(stream->indices)), ahead(tag_element(stream->vertices[0]));
                        draws[n++] = {part, stream, instance, stencil};
                    }
                    ++instance;
                }
            }
        full:
            for (int i = 0; i < n; ++i) {
                const Draw& now = draws[i];
                if (i + kNext < n)  // (its buffers' tags are here by now: the buffers themselves)
                    if (const Draw& s = draws[i + kNext]; s.stream != draws[i + kNext - 1].stream) ahead(tag_data(s.stream->indices) + 0x20), ahead(tag_data(s.stream->vertices[0]) + 0x20);
                const MeshPart* const part = now.part;
                const uint8_t* shaders = nullptr;  // (null too when the material is the last one's)
                if (part->material != material_is) {
                    const MeshMaterial& m = materials[part->material];
                    ready = false;
                    if (m.shaders != -1 && (shaders = tag<uint8_t>(m.shaders)) != nullptr) {
#ifdef D1_DX12
                        // The first instance can lack its extra stream. Cache
                        // the bound material even when that instance skips
                        // the visibility update at the draw site.
                        patch_tag = (shaders[8] & 0xfe) == 4 ? uint32_t(m.shaders) : 0;
#endif
                        if (part->layout == layout_is) {
                            ready = fn<D1_GAME_ABI uint8_t(RenderContext*, const uint8_t*)>(0x0082b8a0)(context, shaders) & 1;
                        } else {
                            const uint64_t layout = fn<D1_GAME_ABI uint64_t(int32_t)>(0x0082e420)(m.layout);
                            fn<D1_GAME_ABI void(GfxDevice*, uint64_t, uint32_t)>(0x007deb70)(device, layout, 0);
                            ready = fn<D1_GAME_ABI uint8_t(RenderContext*, const uint8_t*)>(0x0082b850)(context, shaders) & 1;
                            stencil_is = kNoStencil;
                            layout_is = part->layout;
                        }
                    }
                    material_is = part->material;
                }
                if (now.stream != bound) {
                    bound = now.stream;
                    fn<D1_GAME_ABI void(GfxDevice*, int32_t)>(0x007dee30)(device, bound->indices);
                    set_stream(device, bound->vertices[0], 0, 0, 0);
                    if (bound->vertices[1] != -1) set_stream(device, bound->vertices[1], 1, 0, 0);
                }
                if (now.stencil != stencil_is) {
                    const bool plain = now.stencil == kNoStencil;
                    fn<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007e0f70)(device, plain ? plain_stencil : 0xbu + (now.stencil >> 7));
                    fn<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t)>(0x007e10e0)(device, plain ? 0 : now.stencil & 3u, plain ? 0xa8 : 0xab);
                    stencil_is = now.stencil;
                }
                if (!ready) continue;
                const auto shown_as = [&] {
                    if (shaders) {
                        const bool hidden = (shaders[8] & 0xfe) == 4;
                        if (!hidden) wanted = true;
                        else if (!renderer[0x191f4]) wanted = false;
                        prim = hidden ? 0x12 : 3;
                    }
                };
                // The next draws that differ in nothing but their matrices: a mesh repeated is mostly a part for each.
                int together = 1;
                if (part->extra == INT32_MIN) shown_as();
                if (scope && part->extra == INT32_MIN && wanted && device->flag_26
#ifdef D1_DX12
                    && !patch_tag
#endif
                )
                    for (; i + together < n; ++together) {
                        const Draw& next = draws[i + together];
                        if (next.stream != now.stream || next.stencil != now.stencil || next.part->material != part->material || next.part->extra != INT32_MIN) break;
                    }
                if (together > 1) {
                    const void* matrices[kList];
                    for (int k = 0; k < together; ++k) matrices[k] = matrix_of(draws[i + k].part, draws[i + k].instance);
                    i += together - 1;
                    std::memcpy(transform, matrices[together - 1], 0x40);
#ifdef D1_DX12
                    prim = 3;
#endif
                    native_draw_indexed_matrices(uint64_t(device), prim, int32_t(bound->first), bound->count, transform_slot, matrices, uint32_t(together), 0);
                    continue;
                }
                const uint8_t* const matrix = matrix_of(part, now.instance);
                std::memcpy(transform, matrix, 0x40);
                if (scope) std::memcpy(reinterpret_cast<void*>(native_alloc_constants(uint64_t(device), 2, transform_slot, 0x40)), matrix, 0x40);
                if (part->extra != INT32_MIN) {
                    if (!extra) continue;
                    const auto* const e = reinterpret_cast<const int32_t*>(extra);
                    const int32_t begin = part->extra < 0 ? -part->extra : part->extra;
                    set_stream(device, e[2], 3, uint32_t(part->extra_stride) * now.instance + uint32_t(begin) + uint32_t(e[3]),
                               *reinterpret_cast<const uint32_t*>(tag_data(bound->vertices[0]) + 0x30));
                }
                shown_as();
#ifdef D1_DX12
                if (patch_tag) {
                    if (wanted && renderer[0x191f4] && device->flag_26)
                        native_draw_indexed_patch(uint64_t(device), patch_tag, bound->first, bound->count);
                    continue;
                }
                prim = 3;
#endif
                if (wanted)
                    fn<D1_GAME_ABI void(GfxDevice*, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x007e15d0)(
                        device, prim, 0, bound->first, bound->count, part->material_lod, part->unknown_0e, 0);
            }
        }
    }
    if (pass == 0xc) c[0x15d4] = 0;
    fn<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t)>(0x007de460)(device, stencil_was, reference_was);
    fn<D1_GAME_ABI void(RenderContext*)>(0x0082b930)(context);
    fn<D1_GAME_ABI void(RenderContext*, uint32_t, uint64_t)>(0x0082ba20)(context, kTransformBlock, 0x40);
    return 0;
}
D1_ENHANCED(00845f10, mesh_draw_enhanced);

}  // namespace d1::engine::gfx
