// The engine's draws: what its setters bound, worked out where it changed, and the call.
#include "device.h"
#include "../../gfx/recompile.h"

namespace d1 {
static uint32_t fixed_render_state(uint8_t prim, const d1::NativeFixedState& f) { return ng::render_state(d1::to_render_state(prim, f)); }
static uint32_t fixed_stencil(const d1::NativeFixedState& f) { return d1::to_stencil_values(f); }

namespace nr {
int gnm_stage_index(uint32_t gnm_stage) { return gnm_stage == 1 ? 1 : gnm_stage == 2 ? 0 : -1; }

static uint32_t vertex_count(uint32_t prim, uint32_t n) {
    switch (prim) {
    case 0: return n;
    case 1: return n * 2;
    case 2: return n + 1;
    case 3: case 6: return n * 3;
    case 4: case 5: return n + 2;
    case 7: return n * 4;
    default: return 0;
    }
}

// The vertex streams the context's layout and bound buffers make (each element's buffer, offset, stride and
// formats). The layout a context binds is a native layout (vertex_layout_create, backend/vertex_layouts); one that
// is not has no native form: a BLOCKER (its streams are not drawn).
static const nb::VertexLayout* native_layout(uint64_t layout) {
    const nb::VertexLayout* l = nb::vertex_layout(layout);
    if (!l && layout) {
        static std::atomic<int> told{0};
        if (told++ < 8) log("nd: BLOCKER: vertex layout %#llx was not made by vertex_layout_create", (unsigned long long)layout);
    }
    return l;
}

// The streams of the layout's elements in `elements` from the buffers bound; those past its count, none. True: a
// stride or format changed (part of a pipeline's key).
static bool vertex_streams(const nb::ContextState& cx, ng::Bound& d, const nb::VertexLayout* l, uint32_t elements) {
    bool formats = false;
    const uint32_t count = l ? std::min(l->count, 16u) : 0;
    for (uint32_t m = elements; m; m &= m - 1) {
        const uint32_t i = __builtin_ctz(m);
        ng::VertexStream& v = d.vb[i];
        if (i < count) {  // the buffer the engine's set_vertex_stream bound to its stream, with the vertices it gave it
            const nb::VertexLayout::Attribute a = l->attribute[i];
            const uint32_t stride = a.stream < 4 ? l->stride[a.stream] & 0x3FFF : 0;
            const nb::ContextState::Stream& bound = cx.stream[a.stream];
            if (const auto* vb = static_cast<const engine::gfx::VertexBufferData*>(bound.buffer); stride && vb) {
                formats |= v.stride != stride || v.dfmt != a.dfmt || v.nfmt != a.nfmt;
                // (field by field, where they are read: a copy of the whole waits for the parts it is made of)
                v.buffer.object = uint64_t(vb), v.buffer.size = vb->bytes, v.buffer.ref = vb->native_buffer;
                v.offset = bound.offset + a.offset, v.stride = stride, v.records = bound.vertices, v.dfmt = a.dfmt, v.nfmt = a.nfmt;
                continue;
            }
        }
        formats |= v.stride || v.dfmt || v.nfmt;
        v = {};
    }
    return formats;
}

// What the engine's setters changed (nb::ContextState::changed), worked out into native form (ContextState::bound) by
// the draw that follows, and named to the context's list (ng::recording_bind), which binds it: the vertex streams the
// layout and the bound buffers make, the index buffer, the textures' views, the fixed-function state. Only the parts
// and slots changed.
static void settle(nb::ContextState& cx, ng::ListRecording* list) {
    ng::Bound& d = cx.bound;
    unsigned what = std::exchange(cx.due, 0u);
    const uint32_t streams = std::exchange(cx.due_streams, 0u), textures = std::exchange(cx.due_textures, 0u);
    uint32_t part = ~0u;  // (the elements bound, when the streams are among what changed)
    if (what & ng::kBindStreams) {  // (the elements the streams changed feed; a layout's change: every one)
        const nb::VertexLayout* l = native_layout(cx.layout);
        part = 0xFFFF;
        if (streams != ~0u) {
            part = 0;
            for (uint32_t i = 0; l && i < std::min(l->count, 16u); ++i) part |= (streams >> l->attribute[i].stream & 1) << i;
        }
        auto gate = ng::resource_gate().read();
        const bool formats = vertex_streams(cx, d, l, part);
        ng::resolve_material(d, ng::kMaterialVertices | (formats ? ng::kMaterialFormats : 0u), part);
    }
    if (what & ng::kBindIndex) {  // (the engine's handle names its native buffer)
        const auto* ib = reinterpret_cast<const engine::gfx::IndexBufferData*>(cx.index_object);
        d.index = {};
        if (ib) d.index = {{uint64_t(ib), uint64_t(ib->count) * (ib->wide ? 4 : 2), ib->native_buffer}, ib->count, ib->wide != 0};
        ng::resolve_material(d, ng::kMaterialIndex);
    }
    if (what & (ng::kBindShaders | ng::kBindTextures)) {  // (a shader's: every slot; its object may hold another program)
        const uint64_t vs = d.shader_res[0], ps = d.shader_res[1];
        ng::resolve_material(d, ng::kMaterialTextures, textures);
        what |= ng::kBindTextures;
        if (vs != d.shader_res[0] || ps != d.shader_res[1]) what |= ng::kBindShaders;
    }
    if (what & ng::kBindFixed) {
        d.state = fixed_render_state(d.prim, cx.fixed);
        d.stencil_ref = fixed_stencil(cx.fixed);
        const uint64_t rast = 0x15D2424 + uint64_t(cx.raster) * 0xC;
        d.poly_offset = eb<float>(rast) * 2.0f;
        d.poly_scale = eb<float>(rast + 4) * eb<float>(0x165FE78);
    }
    if (what & ng::kBindViewport) d.zk = eb<float>(0x165FEA0);  // (the depth range's scale)
    // (constants are named at their own call, by slot: bind_constants)
    if (what & ng::kBindStreams) ng::recording_bind(list, ng::kBindStreams, part);
    if (const unsigned rest = what & ~(ng::kBindStreams | ng::kBindConstants)) ng::recording_bind(list, rest);
}

// Before a draw: what its setters changed, and what changed under the state they left. A resource it names that
// changed its native object since (ng::material_generation), a render-target fill published since (nb::generation: the
// slots that read one whose image or view is another), or another primitive than the fixed state was worked out for has
// that part worked out again.
static void catch_up(nb::ContextState& cx, ng::ListRecording* list, uint8_t prim) {
    ng::Bound& d = cx.bound;
    if (const uint64_t gen = ng::material_generation(); gen != cx.gen) cx.gen = gen, cx.changed(ng::kBindAll & ~ng::kBindConstants);
    if (const uint64_t dgen = nb::generation(); dgen != cx.desc_gen) {
        cx.desc_gen = dgen;
        uint32_t slots = 0;
        for (int s = 0; s < 2; ++s)
            for (uint32_t m = d.tex_mask[s]; m; m &= m - 1) {
                const uint32_t i = __builtin_ctz(m), ref = d.tex_ref[s][i];
                if (ref == nb::kNoFill) continue;
                const uint32_t view = nb::view(ref & 0xFF, ref >> 8);
                const uintptr_t image = nb::image_of(ref);
                if (view == d.tex_rtv[s][i] && image == d.tex_target[s][i] && uint16_t(nb::sampled(ref & 0xFF, ref >> 8 & 0xFFF)) == d.tex_view[s][i]) continue;
                d.tex_rtv[s][i] = view, d.tex_target[s][i] = image, slots |= 1u << (s * 16 + i);
            }
        if (slots) cx.changed(ng::kBindTextures, slots);
    }
    if (prim != d.prim) d.prim = prim, cx.changed(ng::kBindFixed);
    if (cx.due) settle(cx, list);
}

// The primitive an engine primitive is (its own table).
static uint8_t primitive(uint32_t engine_prim) { return uint8_t(eb<uint32_t>(0x15D13C0 + uint64_t(engine_prim) * 4)); }

}  // namespace nr

// The engine's draws: each the state its context has bound and what the call says, recorded here into the context's
// list. (With a primitive of its own for a draw the engine makes without its primitive table.)
// (call: by reference, a copy of it waits for the fields just written; caller: the engine's call site)
void draw(uint64_t dev, uint8_t prim, const ng::DrawCall& call) {
    nb::ContextState& cx = nb::context(dev);
    ng::ListRecording* const list = cx.draws_on ? nd_recording(cx, dev) : nullptr;
    if (!list) return;
    nr::catch_up(cx, list, prim);
    ng::recording_draw(list, cx.bound, call);
}
static uint64_t call_site(uint64_t caller) { return caller ? caller - nr::g_base : 0; }

static void draw_indexed(uint64_t dev, uint32_t prim, int32_t first, uint32_t count, uint32_t instances, uint64_t caller) {
    draw(dev, nr::primitive(prim), {.count = count, .instances = instances, .first = uint32_t(first), .indexed = true, .caller = call_site(caller)});
}

void native_draw_indexed_matrices(uint64_t device, uint32_t prim, int32_t first, uint32_t count, uint32_t slot, const void* const* matrix, uint32_t n,
                                  uint64_t caller) {
    DrawCallTimer t;
    constexpr uint32_t kBytes = 64;
    const auto give = [&](uint32_t from, uint32_t to) {
        uint8_t* out = reinterpret_cast<uint8_t*>(native_alloc_constants(device, 2, slot, (to - from) * kBytes));
        for (uint32_t i = from; i < to; ++i, out += kBytes) std::memcpy(out, matrix[i], kBytes);
    };
    if (n > 1 && slot == gcn::kMatrixSlot) {
        bool together = true;
        give(0, n);
        draw(device, nr::primitive(prim), {.count = count, .first = uint32_t(first), .indexed = true, .caller = call_site(caller), .matrices = n, .together = &together});
        if (together) return;
    }
    for (uint32_t i = 0; i < n; ++i) give(i, i + 1), draw_indexed(device, prim, first, count, 1, caller);
}

static void draw_vertices(uint64_t dev, uint8_t prim, uint32_t count, uint32_t instances, uint64_t caller) {
    draw(dev, prim, {.count = count, .instances = instances, .caller = call_site(caller)});
}

// draw_quads draws through the engine's shared index list, which gfx_device_init fills with the
// identity (entry i is i): index first + k names vertex first + k. That is a draw of vertices
// [first, first + count), so it is recorded as one, with no index buffer. The list ends at entry
// 0xFFFF, the primitive-restart index draw_quads sets: a draw reaching it is not drawable as the
// console draws it and is a BLOCKER (none measured).
static void draw_quads(uint64_t dev, uint32_t prim, uint32_t first, int32_t prims, uint64_t caller) {
    const uint32_t count = nr::vertex_count(prim, uint32_t(prims));
    if (uint64_t(first) + count > 0xFFFF) {
        static std::atomic<uint32_t> n{0};
        if (n++ < 8)
            log("nd: BLOCKER: draw_quads from %u, %u vertices, reaches the end of the engine's index list (caller %#llx)",
                first, count, (unsigned long long)caller);
        return;
    }
    draw(dev, nr::primitive(prim), {.count = count, .first = first, .caller = call_site(caller)});
}

// draw_inline: the call's own vertices, as the bound layout reads them, in place of the bound streams.
static void draw_inline(uint64_t dev, uint32_t prim, int32_t prims, const void* data, int32_t stride, uint64_t caller) {
    nb::ContextState& cx = nb::context(dev);
    const nb::VertexLayout* l = nr::native_layout(cx.layout);
    ng::ListRecording* const list = nd_recording(cx, dev);
    if (!l || !data || !list) return;
    nr::catch_up(cx, list, nr::primitive(prim));  // (before the streams are replaced)
    ng::Bound& d = cx.bound;
    const uint32_t count = nr::vertex_count(prim, uint32_t(prims));
    for (uint32_t i = 0; i < 16; ++i) {
        d.vb[i] = {};
        if (i < l->count) d.vb[i] = {{}, l->attribute[i].offset, uint32_t(stride) & 0x3FFF, count, l->attribute[i].dfmt, l->attribute[i].nfmt};
    }
    ng::resolve_material(d, ng::kMaterialVertices | ng::kMaterialFormats);
    ng::recording_draw(list, d, {.count = count, .inline_data = static_cast<const uint8_t*>(data), .inline_bytes = count * uint32_t(stride),
                                 .caller = call_site(caller)});
    cx.changed(ng::kBindStreams);  // (the context's own streams again)
}

void native_draw(uint64_t device, uint32_t prim, uint32_t count, uint32_t instances, uint64_t caller) {
    DrawCallTimer t;
    draw_vertices(device, nr::primitive(prim), count, instances, caller);
}

void native_draw_indexed(uint64_t device, uint32_t prim, int32_t first, uint32_t count, uint32_t instances, uint64_t caller) {
    DrawCallTimer t;
    draw_indexed(device, prim, first, count, instances, caller);
}

void native_draw_fullscreen(uint64_t device, uint64_t caller) {
    DrawCallTimer t;
    draw_vertices(device, 0x11, 3, 1, caller);  // (a rect list, with the built-in shaders it bound)
}

void native_draw_quads(uint64_t device, uint32_t prim, uint32_t first, int32_t prims, uint64_t caller) {
    DrawCallTimer t;
    draw_quads(device, prim, first, prims, caller);
}

void native_draw_inline(uint64_t device, uint32_t prim, int32_t prims, const void* data, int32_t stride, uint64_t caller) {
    DrawCallTimer t;
    draw_inline(device, prim, prims, data, stride, caller);
}

void native_clear(uint64_t device, uint32_t mask, const NativeClearValues& v) {
    if (ng::ListRecording* l = mask & 0xFC ? nd_recording(nb::context(device), device) : nullptr) ng::recording_clear(l, nb::context(device).bound, mask, v);
}

// The engine bound a vertex buffer to a stream (set_vertex_stream, 007dec20) or an index buffer
// (set_index_buffer, 007dee30): the object its handle names, as the engine's setter resolved it.
void native_vertex_stream(uint64_t device, uint32_t stream, uint32_t handle, const void* buffer, uint32_t offset, uint32_t vertices) {
    auto& cx = nb::context(device);
    auto& st = cx.stream[stream];
    if (st.buffer == buffer && st.handle == handle && st.offset == offset && st.vertices == vertices) return;
    st = {buffer, handle, offset, vertices};
    cx.changed(ng::kBindStreams, 1u << stream);
}

void native_index_buffer(uint64_t device, uint32_t handle, const void* buffer) {
    native_ctx_index(device, handle, buffer);
}

}  // namespace d1
