#include "context.h"
#include "device_lists.h"
#include "../native_buffer_binding.h"
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace d1::dx12 {
namespace {
thread_local Context* recording = nullptr;
struct Format {
    UINT bytes;
    DXGI_FORMAT unorm, snorm, u, i, f;
};
constexpr auto X = DXGI_FORMAT_UNKNOWN;
constexpr Format formats[] = {
    {},
    {1, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_SNORM, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8_SINT, X},
    {2, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_SNORM, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R16_SINT, DXGI_FORMAT_R16_FLOAT},
    {2, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R8G8_UINT, DXGI_FORMAT_R8G8_SINT, X},
    {4, X, X, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_SINT, DXGI_FORMAT_R32_FLOAT},
    {4, DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_UINT, DXGI_FORMAT_R16G16_SINT, DXGI_FORMAT_R16G16_FLOAT},
    {}, {}, {},
    {4, DXGI_FORMAT_R10G10B10A2_UNORM, X, DXGI_FORMAT_R10G10B10A2_UINT, X, X},
    {4, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R8G8B8A8_SINT, X},
    {8, X, X, DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R32G32_FLOAT},
    {8, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R16G16B16A16_UINT,
        DXGI_FORMAT_R16G16B16A16_SINT, DXGI_FORMAT_R16G16B16A16_FLOAT},
    {12, X, X, DXGI_FORMAT_R32G32B32_UINT, DXGI_FORMAT_R32G32B32_SINT, DXGI_FORMAT_R32G32B32_FLOAT},
    {16, X, X, DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32B32A32_SINT, DXGI_FORMAT_R32G32B32A32_FLOAT}
};
}
Material::Material(Device& device, const VertexProgram& v, const Layout& l, D3D12_SHADER_BYTECODE pixel,
                   const NativeFixedState& state)
    : vertex(&v), layout(&l), pso(device.pipeline(v.code, pixel, {l.inputs.data(), l.count}, state)),
      stencil_ref(state.stencil_ref) {}

void Geometry::publish(Device& device, uint32_t& ref, uint64_t owner, const void* data, uint64_t bytes, bool index) {
    if (!owner || bytes > UINT_MAX) throw std::invalid_argument("bad geometry");
    auto next = device.geometry(data, UINT(bytes), index);
    if (ref && ref < entries.size() && entries[ref].owner == owner) {
        device.retire(std::move(entries[ref].buffer));
    } else if (!free.empty()) {
        ref = free.back();
        free.pop_back();
    } else {
        ref = uint32_t(entries.size());
        entries.emplace_back();
    }
    entries[ref] = {std::move(next), owner, index};
}
const Buffer& Geometry::get(uint32_t ref, uint64_t owner, bool index) const {
    if (!ref || ref >= entries.size() || !owner || entries[ref].owner != owner || entries[ref].index != index)
        throw std::invalid_argument("stale DX12 geometry handle");
    return entries[ref].buffer;
}
void Geometry::release(Device& device, uint32_t ref, uint64_t owner) {
    if (!ref || ref >= entries.size() || !owner || entries[ref].owner != owner) return;
    device.retire(std::move(entries[ref].buffer));
    entries[ref] = {};
    free.push_back(ref);
}

Context::Context(Device& d, Geometry& g, gfx::GfxDevice& engine) : device(d), geometry(g), owner(uint64_t(&engine)), mesh{} {
    if (recording) throw std::logic_error("nested DX12 recording");
    recording = this;
}
Context::~Context() { recording = nullptr; }
Context& Context::active() {
    if (!recording) throw std::logic_error("geometry operation outside DX12 recording");
    return *recording;
}
void Context::set_layout(const Layout* l) {
    if (layout == l) return;
    layout = l;
    bound = mesh.stream_count = 0;
    mesh.streams = {};
}
Context& Context::current(uint64_t owner) {
    if (!recording || recording->owner != owner) throw std::logic_error("wrong DX12 recording context");
    return *recording;
}
void Context::stream(UINT slot, const Buffer& vb, UINT offset, UINT vertices) {
    if (!layout || slot >= 4 || !layout->stride[slot] || !vb.resource ||
        uint64_t(vertices) * layout->stride[slot] + offset > vb.bytes)
        throw std::invalid_argument("invalid DX12 stream range");
    mesh.streams[slot] = {vb.resource->GetGPUVirtualAddress() + offset, vertices * layout->stride[slot], layout->stride[slot]};
    mesh.stream_count = std::max(mesh.stream_count, slot + 1);
    bound |= 1u << slot;
}
void Context::indices(const Buffer& ib, bool wide) {
    if (!ib.resource || ib.bytes % (wide ? 4 : 2)) throw std::invalid_argument("invalid DX12 index buffer");
    mesh.indices = {ib.resource->GetGPUVirtualAddress(), ib.bytes, wide ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
}
void* Context::allocate(UINT stage, UINT slot, UINT bytes) {
    if (slot >= 16 || (stage != 1 && stage != 2)) throw std::invalid_argument("bad DX12 constant slot");
    const UINT index = slot + (stage == 1 ? 16 : 0);
    void* p = device.allocate_constant(bytes, constants[index]);
    used |= 1u << index;
    dirty = true;
    return p;
}
void Context::draw(UINT primitive, UINT first, UINT count, UINT instances, bool indexed) {
    if (!enabled || !count || !instances) return;
    if (!layout || !vs || !ps || ps->vertex != vs || ps->layout != layout || (layout->streams & ~bound))
        throw std::logic_error("incomplete DX12 draw bindings");
    if (primitive != 3) throw std::invalid_argument("DX12 needs triangle-list geometry");
    const uint64_t end = uint64_t(first) + count;
    if (indexed) {
        if (end * (mesh.indices.Format == DXGI_FORMAT_R32_UINT ? 4 : 2) > mesh.indices.SizeInBytes)
            throw std::out_of_range("DX12 index range");
    } else {
        for (UINT i = 0; i < mesh.stream_count; ++i)
            if ((layout->streams & (1u << i)) && end * mesh.streams[i].StrideInBytes > mesh.streams[i].SizeInBytes)
                throw std::out_of_range("DX12 vertex range");
    }
    if (dirty) {
        device.constants(constants, used);
        dirty = false;
    }
    device.stencil_ref(ps->stencil_ref);
    device.draw(ps->pso.Get(), mesh, count, instances, first, indexed);
}
}

namespace d1 {
using dx12::Context;
void* native_vertex_layout_create(const void* elements, int32_t count, const uint32_t* strides) {
    if (count < 0 || count > 32 || !strides || (count && !elements)) throw std::invalid_argument("bad DX12 layout");
    auto layout = std::make_unique<dx12::Layout>();
    layout->count = UINT(count);
    std::memcpy(layout->stride, strides, sizeof layout->stride);
    if (count) std::memcpy(layout->elements, elements, count * sizeof layout->elements[0]);
    for (int i = 0; i < count; ++i) {
        auto& e = layout->elements[i];
        const auto fmt = ng::vertex_format(e.format);
        const auto& f = dx12::formats[fmt.dfmt];
        const DXGI_FORMAT types[] = {f.unorm, f.snorm, dx12::X, dx12::X, f.u, f.i, dx12::X, f.f};
        const UINT stream = e.stream & 31;
        if (stream >= 4 || types[fmt.nfmt] == dx12::X || e.offset + f.bytes > strides[stream] || strides[stream] > 2048)
            throw std::invalid_argument("unsupported DX12 vertex element");
        layout->inputs[i] = {"TEXCOORD", UINT(i), types[fmt.nfmt], stream, e.offset};
        layout->streams |= 1u << stream;
    }
    return static_cast<engine::gfx::VertexLayout*>(layout.release());
}
void native_vertex_layout_destroy(void* p) {
    delete static_cast<dx12::Layout*>(static_cast<engine::gfx::VertexLayout*>(p));
}
void native_ctx_layout(uint64_t dev, const void* p) {
    Context::current(dev).set_layout(static_cast<const dx12::Layout*>(static_cast<const engine::gfx::VertexLayout*>(p)));
}
void native_ctx_shaders(uint64_t dev, const void* vs, const void* ps) {
    auto& c = Context::current(dev);
    c.vs = static_cast<const dx12::VertexProgram*>(static_cast<const engine::gfx::VsWrapper*>(vs));
    c.ps = static_cast<const dx12::Material*>(ps);
}
void native_buffer_bound(void* object, uint32_t, bool index, bool) {
    auto& c = Context::active();
    if (!object) throw std::invalid_argument("null geometry");
    if (index) {
        auto& ib = *static_cast<engine::gfx::IndexBufferData*>(object);
        c.geometry.publish(c.device, ib.native_buffer, uint64_t(object), reinterpret_cast<void*>(ib.address),
                           uint64_t(ib.count) * (ib.wide ? 4 : 2), true);
    } else {
        auto& vb = *static_cast<engine::gfx::VertexBufferData*>(object);
        c.geometry.publish(c.device, vb.native_buffer, uint64_t(object), reinterpret_cast<void*>(vb.address), vb.bytes, false);
    }
}
void native_buffer_free(uint32_t ref, uint64_t object) {
    auto& c = Context::active();
    c.geometry.release(c.device, ref, object);
}
void native_vertex_stream(uint64_t dev, uint32_t slot, uint32_t, const void* object, uint32_t offset, uint32_t vertices) {
    auto& c = Context::current(dev);
    if (!object) throw std::invalid_argument("null vertex stream");
    const auto& vb = *static_cast<const engine::gfx::VertexBufferData*>(object);
    c.stream(slot, c.geometry.get(vb.native_buffer, uint64_t(object), false), offset, vertices);
}
void native_index_buffer(uint64_t dev, uint32_t, const void* object) {
    auto& c = Context::current(dev);
    if (!object) return c.clear_indices();
    const auto& ib = *static_cast<const engine::gfx::IndexBufferData*>(object);
    c.indices(c.geometry.get(ib.native_buffer, uint64_t(object), true), ib.wide != 0);
}
void native_ctx_draws_on(uint64_t dev, uint8_t on) { Context::current(dev).enabled = on != 0; }
void native_ctx_viewport(uint64_t dev, const uint32_t* xywh, float zmin, float zmax) {
    Context::current(dev).device.viewport(xywh, zmin, zmax);
}
uint64_t native_alloc_constants(uint64_t dev, uint32_t stage, uint32_t slot, uint32_t bytes) {
    return uint64_t(Context::current(dev).allocate(stage, slot, bytes));
}
void native_draw(uint64_t dev, uint32_t prim, uint32_t n, uint32_t instances, uint64_t) {
    Context::current(dev).draw(prim, 0, n, instances, false);
}
void native_draw_indexed(uint64_t dev, uint32_t prim, int32_t first, uint32_t n, uint32_t instances, uint64_t) {
    if (first < 0) throw std::out_of_range("negative DX12 first index");
    Context::current(dev).draw(prim, UINT(first), n, instances, true);
}
}
