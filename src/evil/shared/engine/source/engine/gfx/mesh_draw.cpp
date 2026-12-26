// Drawing meshes (include/engine/gfx/mesh_draw.h). Verified by tests/replay/verify_mesh_draw.py. The names and the file's
// place are made up (records/names.tsv).
#include "engine/gfx/mesh_draw.h"

#include <climits>
#include <cstring>

#include "engine/tag/tag_handle.h"

namespace d1::engine::gfx {

namespace {
template <class F>
F* fn(uint64_t address) { return game_function<F>(address); }
template <class T>
const T* tag(int32_t handle) { return reinterpret_cast<const T*>(tag_data(handle)); }
constexpr uint32_t kTransformBlock = 0x2e;  // the machine's block for an instance's matrix
constexpr uint8_t kNoStencil = 0x10;        // (a stencil state that sets none; also: none set yet)
}  // namespace

D1_GAME_ABI uint64_t mesh_draw(const Mesh* mesh, RenderContext* context, uint64_t, const uint8_t* flags, uint32_t pass,
                               const void* state, const void* visible, const uint8_t* renderer, uint32_t object, uint8_t occlusion) {
    const Mesh::Pass* made = mesh->pass;
    for (int i = 0; made->pass != int8_t(pass); ++made)
        if (++i > 4) return 0;
    // the object's own vertex stream, if it has one
    const uint8_t* extra = nullptr;
    if (pass == 0 && mesh->extra) {
        extra = image_global<const uint8_t*>(0x02709938) + (object & 0x1fff) * image_global<uint32_t>(0x02709940);
        if (*reinterpret_cast<const int32_t*>(extra + 8) == -1) extra = nullptr;
    }
    GfxDevice* const device = context->device;
    const uint8_t* const d = reinterpret_cast<const uint8_t*>(device);
    uint8_t* const c = reinterpret_cast<uint8_t*>(context);
    const uint32_t stencil_was = *reinterpret_cast<const uint32_t*>(d + 0x25b8), reference_was = *reinterpret_cast<const uint32_t*>(d + 0x25e8);
    alignas(16) float* const transform = static_cast<float*>(fn<D1_GAME_ABI void*(RenderContext*, uint32_t, uint64_t)>(0x0082b940)(context, kTransformBlock, 0x40));
    uint32_t zero = 0;
    fn<D1_GAME_ABI void(RenderContext*, uint32_t*)>(0x0082b900)(context, &zero);
    const uint8_t* const transforms = tag<uint8_t>(mesh->transforms);
    const uint8_t stencil_set = c[0x15d1];
    const uint32_t plain_stencil = stencil_set & 0x80 ? stencil_set & 0x7fu : 2u;
    uint8_t of[2048];
    std::memcpy(of, flags, size_t(int64_t(mesh->flag_count)));
    const uint32_t mask = pass == 0xc ? 0xdf : 0x9f;
    if (pass > 0xc || !(0x1041u >> pass & 1))
        fn<D1_GAME_ABI void(const Mesh*, const void*, const void*, uint32_t, uint8_t*)>(0x00844d00)(mesh, state, visible, 0xffffff7f, of);
    if (occlusion && (pass == 0 || pass == 0xc))
        if (const void* const occluders = *reinterpret_cast<const void* const*>(renderer + 0x1fba8))
            fn<D1_GAME_ABI void(const Mesh*, const void*, const void*, uint32_t, uint8_t*)>(0x00844e40)(mesh, state, occluders, mask, of);

    const int32_t tags = int32_t(made->parts.count);
    const auto* const list = reinterpret_cast<const int32_t*>(made->parts.data());
    const auto set_stream = fn<D1_GAME_ABI void(GfxDevice*, int32_t, uint32_t, uint32_t, uint32_t)>(0x007dec20);
    for (int32_t t = 0; t < tags; ++t) {
        const auto* const parts = tag<MeshParts>(list[t]);
        const int32_t count = int32_t(parts->parts.count);
        const auto* part = reinterpret_cast<const MeshPart*>(parts->parts.data());
        const uint8_t* const materials = reinterpret_cast<const uint8_t*>(&parts->materials.offset);
        const uint8_t* const streams = reinterpret_cast<const uint8_t*>(&parts->streams.offset);
        const MeshStream* bound = nullptr;
        uint32_t material_is = ~0u, layout_is = ~0u, stream_is = ~0u, prim = 3, instance = 0;
        uint8_t stencil_is = kNoStencil;
        bool ready = false, wanted = true;
        for (int32_t i = 0; i < count;) {
            const uint32_t instances = part->instances;
            const uint32_t flag = of[int32_t(part->flags + instance)] & mask;
            const auto* const stream = reinterpret_cast<const MeshStream*>(streams + parts->streams.offset + 0x10) + part->stream;
            uint8_t stencil;
            if (flag <= 0xb && (stencil = (&image_global<uint8_t>(0x01662980))[(pass == 0) * 0xaa + flag * 10 + (streams + parts->streams.offset + 0x10 + part->stream * 0x18)[0xe]]) != 0) {
                const uint8_t* shaders = nullptr;  // (null too when the material is the last one's)
                if (part->material != material_is) {
                    const auto* const m = reinterpret_cast<const MeshMaterial*>(materials + parts->materials.offset + 0x10) + part->material;
                    ready = false;
                    if (m->shaders != -1 && (shaders = tag<uint8_t>(m->shaders)) != nullptr) {
                        if (part->layout == layout_is) {
                            ready = fn<D1_GAME_ABI uint8_t(RenderContext*, const uint8_t*)>(0x0082b8a0)(context, shaders) & 1;
                        } else {
                            const uint64_t layout = fn<D1_GAME_ABI uint64_t(int32_t)>(0x0082e420)(m->layout);
                            fn<D1_GAME_ABI void(GfxDevice*, uint64_t, uint32_t)>(0x007deb70)(device, layout, 0);
                            ready = fn<D1_GAME_ABI uint8_t(RenderContext*, const uint8_t*)>(0x0082b850)(context, shaders) & 1;
                            stencil_is = kNoStencil;
                            layout_is = part->layout;
                        }
                    }
                }
                material_is = part->material;
                if (part->stream != stream_is) {
                    fn<D1_GAME_ABI void(GfxDevice*, int32_t)>(0x007dee30)(device, stream->indices);
                    set_stream(device, stream->vertices[0], 0, 0, 0);
                    bound = stream;
                    if (stream->vertices[1] != -1) set_stream(device, stream->vertices[1], 1, 0, 0);
                    stream_is = part->stream;
                }
                if (stencil != stencil_is) {
                    const bool plain = stencil == kNoStencil;
                    fn<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007e0f70)(device, plain ? plain_stencil : 0xbu + (stencil >> 7));
                    fn<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t)>(0x007e10e0)(device, plain ? 0 : stencil & 3u, plain ? 0xa8 : 0xab);
                }
                stencil_is = stencil;
                if (ready) {
                    std::memcpy(transform, transforms + int64_t(int32_t(part->transform + instance)) * 0x40, 0x40);
                    if (void* const scope = fn<D1_GAME_ABI void*(int32_t)>(0x0082cb90)(9))
                        fn<D1_GAME_ABI void(RenderContext*, void*, GfxDevice*)>(0x0081fe10)(context, scope, context->device);
                    bool draws = true;
                    if (part->extra != INT32_MIN) {
                        draws = extra != nullptr;
                        if (extra) {
                            const auto* const e = reinterpret_cast<const int32_t*>(extra);
                            const int32_t begin = part->extra < 0 ? -part->extra : part->extra;
                            set_stream(device, e[2], 3, uint32_t(part->extra_stride) * instance + uint32_t(begin) + uint32_t(e[3]),
                                       *reinterpret_cast<const uint32_t*>(tag_data(bound->vertices[0]) + 0x30));
                        }
                    }
                    if (draws) {
                        if (shaders) {
                            const bool hidden = (shaders[8] & 0xfe) == 4;
                            if (!hidden) wanted = true;
                            else if (!renderer[0x191f4]) wanted = false;
                            prim = hidden ? 0x12 : 3;
                        }
                        if (wanted)
                            fn<D1_GAME_ABI void(GfxDevice*, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x007e15d0)(
                                device, prim, 0, bound->first, bound->count, part->material_lod, part->unknown_0e, 0);
                    }
                }
            }
            if (int32_t(instance + 1 - instances) < 0) ++instance;
            else instance = 0, ++part, ++i;
        }
    }
    if (pass == 0xc) c[0x15d4] = 0;
    fn<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t)>(0x007de460)(device, stencil_was, reference_was);
    fn<D1_GAME_ABI void(RenderContext*)>(0x0082b930)(context);
    fn<D1_GAME_ABI void(RenderContext*, uint32_t, uint64_t)>(0x0082ba20)(context, kTransformBlock, 0x40);
    return 0;
}
D1_FAITHFUL(00845f10, mesh_draw);

}  // namespace d1::engine::gfx
